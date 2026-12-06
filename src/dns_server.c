#ifdef ESP_PLATFORM
/*
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include <sys/param.h>
#include <inttypes.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_check.h"
#include "esp_netif.h"

#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/netdb.h"
#include "dns_server.h"

#define DNS_PORT (53)
// largest query we take (plain DNS over UDP; EDNS0 extensions are dropped)
#define DNS_QUERY_MAX (512)
// what an answer adds to the query
#define DNS_ANSWER_SIZE (16)
#define DNS_HEADER_SIZE (12)
#define DNS_TYPE_A (1)
#define DNS_TYPE_ANY (255)
#define DNS_CLASS_IN (1)
#define DNS_CLASS_ANY (255)
#define DNS_RCODE_FORMERR (1)
#define DNS_RCODE_NOTIMP (4)
// seconds; short, so phones don't hold on to the portal's address afterwards
#define ANS_TTL_SEC (10)

static const char *TAG = "portal_dns";

// DNS server handle
struct dns_server_handle {
    bool started;
    TaskHandle_t task;
    int num_of_entries;
    dns_entry_pair_t entry[];
};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

// a reply that's just the header: an error code, no records
static int reply_header_only(uint8_t *buf, uint8_t rcode)
{
    buf[2] = (uint8_t)(0x80 | (buf[2] & 0x79));  // QR, keep opcode and RD
    buf[3] = rcode;
    put16(buf + 4, 0);   // QDCOUNT
    put16(buf + 6, 0);   // ANCOUNT
    put16(buf + 8, 0);   // NSCOUNT
    put16(buf + 10, 0);  // ARCOUNT
    return DNS_HEADER_SIZE;
}

// the address the configured rules give for a name, or IPADDR_ANY for none
static uint32_t lookup_rules(const char *name, dns_server_handle_t h)
{
    for (int i = 0; i < h->num_of_entries; ++i) {
        // check if the name either corresponds to the entry, or if we should answer to all queries ("*")
        if (strcmp(h->entry[i].name, "*") == 0 || strcasecmp(h->entry[i].name, name) == 0) {
            if (h->entry[i].if_key) {
                esp_netif_ip_info_t ip_info;
                esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey(h->entry[i].if_key), &ip_info);
                return ip_info.ip.addr;
            } else if (h->entry[i].ip.addr != IPADDR_ANY) {
                return h->entry[i].ip.addr;
            }
        }
    }
    return IPADDR_ANY;
}

/*
    Turns the query in buf[0..len) into its reply, in place. buf must hold
    len + DNS_ANSWER_SIZE bytes. Returns the reply length, or 0 to send nothing.

    A names the rules cover get an IPv4 address. Every other lookup type (AAAA,
    HTTPS, SVCB...) and every name the rules don't cover gets "no error, but no
    records", never "no such name": phones look up several types of the same
    name at once, and a "no such name" on one of them can make the whole name
    look unresolvable, so the phone's captive portal check never runs.
*/
static int build_dns_reply(uint8_t *buf, size_t len, size_t size, dns_server_handle_t h)
{
    if (len < DNS_HEADER_SIZE || len > size) {
        return 0;
    }
    if (buf[2] & 0x80) {
        return 0;  // a response, not a query: never answer those
    }
    if ((buf[2] & 0x78) != 0) {
        return reply_header_only(buf, DNS_RCODE_NOTIMP);  // not a standard query
    }
    if (get16(buf + 4) != 1) {
        return reply_header_only(buf, DNS_RCODE_FORMERR);  // exactly one question, please
    }
    // the name: length-prefixed labels, ending with a zero length.
    // Also collected as a dotted string to match against the rules.
    char name[256];
    size_t name_len = 0;
    size_t pos = DNS_HEADER_SIZE;
    for (;;) {
        if (pos >= len) {
            return reply_header_only(buf, DNS_RCODE_FORMERR);
        }
        const uint8_t label = buf[pos];
        if (label == 0) {
            ++pos;
            break;
        }
        if (label & 0xC0) {
            // a compression pointer, which a lone question never needs
            return reply_header_only(buf, DNS_RCODE_FORMERR);
        }
        if (pos + 1 + label > len || name_len + label + 1 > sizeof(name)) {
            return reply_header_only(buf, DNS_RCODE_FORMERR);
        }
        if (name_len > 0) {
            name[name_len++] = '.';
        }
        memcpy(name + name_len, buf + pos + 1, label);
        name_len += label;
        pos += label + 1;
    }
    name[name_len] = '\0';
    if (pos + 4 > len) {
        return reply_header_only(buf, DNS_RCODE_FORMERR);
    }
    const uint16_t qtype = get16(buf + pos);
    const uint16_t qclass = get16(buf + pos + 2);
    const size_t end = pos + 4;  // anything after the question (EDNS0) is dropped
    uint32_t ip = IPADDR_ANY;
    if ((qtype == DNS_TYPE_A || qtype == DNS_TYPE_ANY) &&
        (qclass == DNS_CLASS_IN || qclass == DNS_CLASS_ANY)) {
        ip = lookup_rules(name, h);
    }
    const bool answer = ip != IPADDR_ANY;
    if (answer && end + DNS_ANSWER_SIZE > size) {
        return 0;
    }
    ESP_LOGD(TAG, "type %u for %s -> %s", qtype, name, answer ? "address" : "no records");

    buf[2] = (uint8_t)(0x80 | 0x04 | (buf[2] & 0x01));  // QR, AA, keep RD
    buf[3] = 0x80;                                      // RA, no error
    put16(buf + 6, answer ? 1 : 0);                     // ANCOUNT
    put16(buf + 8, 0);                                  // NSCOUNT
    put16(buf + 10, 0);                                 // ARCOUNT
    if (!answer) {
        return (int)end;  // "no error, no records" (NODATA)
    }
    uint8_t *a = buf + end;
    put16(a, 0xC000 | DNS_HEADER_SIZE);  // the name: points at the question's
    put16(a + 2, DNS_TYPE_A);
    put16(a + 4, DNS_CLASS_IN);
    put16(a + 6, (uint16_t)(ANS_TTL_SEC >> 16));
    put16(a + 8, (uint16_t)ANS_TTL_SEC);
    put16(a + 10, 4);
    memcpy(a + 12, &ip, 4);  // already in network byte order
    return (int)(end + DNS_ANSWER_SIZE);
}

/*
    Sets up a socket and listen for DNS queries,
    replies to all type A queries with the IP of the softAP
*/
void dns_server_task(void *pvParameters)
{
    // one server task, so static buffers: nothing on the heap or the stack per query
    static uint8_t buffer[DNS_QUERY_MAX + DNS_ANSWER_SIZE];
    char addr_str[128];
    int addr_family;
    int ip_protocol;
    dns_server_handle_t handle = pvParameters;

    while (handle->started) {

        struct sockaddr_in dest_addr;
        dest_addr.sin_addr.s_addr = htonl(INADDR_ANY);
        dest_addr.sin_family = AF_INET;
        dest_addr.sin_port = htons(DNS_PORT);
        addr_family = AF_INET;
        ip_protocol = IPPROTO_IP;
        inet_ntoa_r(dest_addr.sin_addr, addr_str, sizeof(addr_str) - 1);

        int sock = socket(addr_family, SOCK_DGRAM, ip_protocol);
        if (sock < 0) {
            ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
            break;
        }
        ESP_LOGI(TAG, "Socket created");

        int err = bind(sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr));
        if (err < 0) {
            ESP_LOGE(TAG, "Socket unable to bind: errno %d", errno);
        }
        ESP_LOGI(TAG, "Socket bound, port %d", DNS_PORT);

        while (handle->started) {
            struct sockaddr_in6 source_addr; // Large enough for both IPv4 or IPv6
            socklen_t socklen = sizeof(source_addr);
            // one byte more than we take, to notice an oversized packet
            int len = recvfrom(sock, buffer, DNS_QUERY_MAX + 1, 0, (struct sockaddr *)&source_addr, &socklen);

            // Error occurred during receiving
            if (len < 0) {
                ESP_LOGE(TAG, "recvfrom failed: errno %d", errno);
                close(sock);
                sock = -1;
                break;
            }
            if (len > DNS_QUERY_MAX) {
                continue;  // not plain DNS
            }
            int reply_len = build_dns_reply(buffer, (size_t)len, sizeof(buffer), handle);
            if (reply_len > 0) {
                int err = sendto(sock, buffer, reply_len, 0, (struct sockaddr *)&source_addr, socklen);
                if (err < 0) {
                    ESP_LOGE(TAG, "Error occurred during sending: errno %d", errno);
                    break;
                }
            }
        }

        if (sock != -1) {
            ESP_LOGE(TAG, "Shutting down socket");
            shutdown(sock, 0);
            close(sock);
        }
    }
    vTaskDelete(NULL);
}

dns_server_handle_t start_dns_server(dns_server_config_t *config)
{
    dns_server_handle_t handle = calloc(1, sizeof(struct dns_server_handle) + config->num_of_entries * sizeof(dns_entry_pair_t));
    ESP_RETURN_ON_FALSE(handle, NULL, TAG, "Failed to allocate dns server handle");

    handle->started = true;
    handle->num_of_entries = config->num_of_entries;
    memcpy(handle->entry, config->item, config->num_of_entries * sizeof(dns_entry_pair_t));

    xTaskCreate(dns_server_task, "dns_server", 4096, handle, 5, &handle->task);
    return handle;
}

void stop_dns_server(dns_server_handle_t handle)
{
    if (handle) {
        handle->started = false;
        vTaskDelete(handle->task);
        free(handle);
    }
}
#endif