#ifdef ESP_PLATFORM
#include "captive_portal.h"

#include <ctype.h>
#include <memory.h>
#include <string.h>
#include <sys/param.h>

//#include "common.h"
#include "dns_server.h"
#include "config.h" 
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "lwip/inet.h"
#include "nvs_flash.h"
#include "esp_random.h"

#define STRINGIFY(s) STRINGIFY1(s)
#define STRINGIFY1(s) #s
#ifndef CAPTIVE_PORTAL_SSID
#define CAPTIVE_PORTAL_SSID ClockPortal
#endif
#define CAPTIVE_PORTAL_SSID1 STRINGIFY(CAPTIVE_PORTAL_SSID)
#define MAX_STA_CONN 5
static const char* TAG = "portal";

typedef struct {
    httpd_handle_t hd;
    int fd;
    char path_and_query[513];
} httpd_async_resp_arg_t;
// max length of a query parameter name or (still url encoded) value
#define HTTPD_QUERY_FIELD_MAX 256
static void httpd_send_block(const char *data, size_t len, void *arg);
static void httpd_send_expr(const char* data, void *arg);
static void httpd_send_html(const char* text, void *arg);
static const char* httpd_crack_query(const char* url_part, char* name,
                                     char* value);
static char* httpd_url_decode(char* dst, size_t dstlen, const char* src);

#include "timezones.h"
#define HTTPD_CONTENT_IMPLEMENTATION
#include "httpd_content.h"

static bool wifi_intialized = false;
static httpd_handle_t httpd_handle = NULL;
static dns_server_handle_t dns_handle = NULL;
static esp_netif_t* wifi_ap = NULL;
static char* captive_portal_uri = NULL;
static char wifi_ssid[129];
static char wifi_pass[16];
// the de-duplicated list of SSIDs found during the scan, strongest first
#define WIFI_SSID_LIST_MAX 64
typedef struct {
    char ssid[33];
    int8_t rssi;
} wifi_ssid_entry_t;
static wifi_ssid_entry_t* wifi_ssid_list = NULL;
static size_t wifi_ssid_list_size = 0;
static int wifi_ssid_entry_cmp(const void* lhs, const void* rhs) {
    return ((const wifi_ssid_entry_t*)rhs)->rssi - ((const wifi_ssid_entry_t*)lhs)->rssi;
}
// Scans the surrounding WiFi networks. This does double duty:
// 1. It builds the list of visible SSIDs offered in the portal's network dropdown
// 2. It picks a portal SSID that doesn't collide with any nearby network
static void wifi_scan_networks_and_choose_portal_ssid(void)
{
    strcpy(wifi_ssid,CAPTIVE_PORTAL_SSID1);
    char target[129];
    strcpy(target,CAPTIVE_PORTAL_SSID1);
    bool wifi_inited = false;
    wifi_ap_record_t* ap_info = NULL;
    if(wifi_ssid_list!=NULL) {
        free(wifi_ssid_list);
        wifi_ssid_list = NULL;
    }
    wifi_ssid_list_size = 0;

    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
    if(sta_netif==NULL) {
        goto error;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if(ESP_OK!=esp_wifi_init(&cfg)) {
        return;
    }
    uint16_t ap_max = 0;
    uint16_t ap_count = 0;

    if(ESP_OK!=esp_wifi_set_mode(WIFI_MODE_STA)) {
        goto error;
    }
    if(ESP_OK!=esp_wifi_start()) {
        goto error;
    }
    wifi_inited = true;

    if(ESP_OK!=esp_wifi_scan_start(NULL, true)) {
        ESP_LOGE(TAG,"Error initiating scan");
        goto error;
    }

    if(ESP_OK!=esp_wifi_scan_get_ap_num(&ap_count)) {
        ESP_LOGE(TAG,"Error retreiving ap count");
        goto error;
    }
    ap_max = ap_count;
    if(ap_max>0) {
        ap_info = (wifi_ap_record_t*)malloc(sizeof(wifi_ap_record_t)*ap_max);
        if(ap_info==NULL) {
            ESP_LOGE(TAG,"Out of memory allocating scan records");
            esp_wifi_clear_ap_list();
            goto error;
        }
        wifi_ssid_list = (wifi_ssid_entry_t*)malloc(sizeof(wifi_ssid_entry_t)*MIN(ap_max,WIFI_SSID_LIST_MAX));
        if(wifi_ssid_list==NULL) {
            ESP_LOGE(TAG,"Out of memory allocating SSID list");
            esp_wifi_clear_ap_list();
            goto error;
        }
    }
    if(ap_max==0) {
        esp_wifi_clear_ap_list();
    } else if(ESP_OK!=esp_wifi_scan_get_ap_records(&ap_max, ap_info)) {
        ESP_LOGE(TAG,"Error scanning records");
        esp_wifi_clear_ap_list();
        goto error;
    }
    // build the de-duplicated list of visible SSIDs.
    // hidden networks report an empty SSID, so they're skipped
    // (the portal lets the user type those in)
    for(int i = 0;i<ap_max;++i) {
        const char* ap_ssid = (const char*)ap_info[i].ssid;
        if(!*ap_ssid) {
            continue;
        }
        bool found = false;
        for(size_t j = 0;j<wifi_ssid_list_size;++j) {
            if(0==strcmp(wifi_ssid_list[j].ssid,ap_ssid)) {
                found = true;
                // keep the strongest signal for mesh/multi-AP networks
                if(ap_info[i].rssi>wifi_ssid_list[j].rssi) {
                    wifi_ssid_list[j].rssi = ap_info[i].rssi;
                }
                break;
            }
        }
        if(!found && wifi_ssid_list_size<WIFI_SSID_LIST_MAX) {
            wifi_ssid_entry_t* e = &wifi_ssid_list[wifi_ssid_list_size++];
            strncpy(e->ssid,ap_ssid,sizeof(e->ssid)-1);
            e->ssid[sizeof(e->ssid)-1]='\0';
            e->rssi = ap_info[i].rssi;
        }
    }
    if(wifi_ssid_list_size>1) {
        qsort(wifi_ssid_list,wifi_ssid_list_size,sizeof(wifi_ssid_entry_t),wifi_ssid_entry_cmp);
    }
    // choose a portal SSID that doesn't collide with anything nearby
    int result = 1;
    bool done = false;
    while(!done) {
        done = true;
        for(int i = 0;i<ap_max;++i) {
            if(0==strcmp((char*)ap_info[i].ssid,target)) {
                strcpy(target,CAPTIVE_PORTAL_SSID1);
                itoa(++result,target+strlen(target),10);
                done = false;
            }
        }
    }
    esp_wifi_scan_stop();
    esp_wifi_disconnect();
    
    ESP_LOGI(TAG, "Total APs scanned = %u, actual AP number ap_info holds = %u, unique SSIDs = %u, result = %s", ap_count, ap_max,(unsigned)wifi_ssid_list_size,target);
    
    strcpy(wifi_ssid,target);
error:
    if(ap_info!=NULL) {
        free(ap_info);
    }
    if(wifi_inited) {
        esp_wifi_stop();
        esp_wifi_deinit();
        
    }
}
size_t captive_portal_get_ap_list_size() {
    return wifi_ssid_list_size;
}
const char* captive_portal_get_ap_list_ssid(size_t index) {
    if(wifi_ssid_list==NULL || index >= wifi_ssid_list_size) {
        return NULL;
    }
    return wifi_ssid_list[index].ssid;
}
static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                               int32_t event_id, void* event_data) {
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t* event = (wifi_event_ap_staconnected_t*)event_data;
        ESP_LOGI(TAG, "station " MACSTR " join, AID=%d",
                 MAC2STR(event->mac), event->aid);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t* event = (wifi_event_ap_stadisconnected_t*)event_data;
        ESP_LOGI(TAG, "station " MACSTR " leave, AID=%d, reason=%d",
                 MAC2STR(event->mac), event->aid, event->reason);
    }
}
static void wifi_deinit_softap(void) {
    if(!wifi_intialized) {
        return;
    }
    esp_wifi_stop();
    esp_event_handler_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,&wifi_event_handler);
    esp_wifi_deinit();
    wifi_intialized = false;
}
static bool wifi_init_softap(void) {
    if(wifi_intialized) {
        return true;
    }
    config_get_value("deviceid",0,wifi_pass,sizeof(wifi_pass)-1);
    bool wifi_init = false;
    bool event_handler_init = false;
    bool wifi_started = false;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (ESP_OK != esp_wifi_init(&cfg)) {
        return false;
    }
    wifi_init = true;
    if (ESP_OK != esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL)) {
        goto error;
    }
    event_handler_init=true;
    wifi_config_t wifi_config = {
        .ap = {
            .ssid_len = strlen(wifi_ssid),
            .max_connection = MAX_STA_CONN,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK},
    };
    strcpy((char*)wifi_config.ap.ssid,wifi_ssid);
    strcpy((char*)wifi_config.ap.password,wifi_pass);
    // if (strlen(ESP_WIFI_PASS) == 0) {
    //     wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    // }

    if(ESP_OK!=esp_wifi_set_mode(WIFI_MODE_AP)) {
        goto error;
    }
    if(ESP_OK!=esp_wifi_set_config(WIFI_IF_AP, &wifi_config)) {
        goto error;
    }
    if(ESP_OK!=esp_wifi_start()) {
        goto error;
    }
    wifi_started = true;
    esp_netif_ip_info_t ip_info;
    esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"), &ip_info);

    char ip_addr[16];
    inet_ntoa_r(ip_info.ip.addr, ip_addr, 16);
    ESP_LOGI(TAG, "Set up softAP with IP: %s", ip_addr);

    ESP_LOGI(TAG, "wifi_init_softap finished. SSID:'%s' password:'%s'",
             wifi_ssid, wifi_pass);
    wifi_intialized = true;
    return true;
error:
    if(wifi_started) {
        esp_wifi_stop();
    }
    if(event_handler_init) {
        esp_event_handler_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,&wifi_event_handler);
    }
    if(wifi_init) {
        esp_wifi_deinit();
    }
    return false;
}

// The access point's own address, as four comma-separated numbers. It's
// deliberately NOT a private address (192.168.x.x, 10.x.x.x, 172.16-31.x.x):
// Samsung phones (and other Androids with the same option turned on) skip their
// captive portal check when the check's hostname resolves to a private address,
// so the "Sign in to network" notification never appears. 4.3.2.1 is a public
// address, but the portal network has no internet, so the only side effect is
// that the real 4.3.2.1 can't be reached from a phone joined to the portal.
// Build with -DCAPTIVE_PORTAL_IP=192,168,4,1 to go back to the ESP-IDF default.
#ifndef CAPTIVE_PORTAL_IP
#define CAPTIVE_PORTAL_IP 4, 3, 2, 1
#endif
// Also hand out the portal's URL in DHCP option 114 (RFC 8910). Phones only act
// on it fully over HTTPS, so detection above is what makes the notification
// appear; define as 0 to leave the option out.
#ifndef CAPTIVE_PORTAL_DHCP_URI
#define CAPTIVE_PORTAL_DHCP_URI 1
#endif

static bool dhcp_set_captiveportal_url(void) {
    if(captive_portal_uri!=NULL) {
        free(captive_portal_uri);
        captive_portal_uri = NULL;
    }
    // get a handle to configure DHCP with
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (netif == NULL) {
        return false;
    }
    // the address can only change while the DHCP server is stopped
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_stop(netif));
    esp_netif_ip_info_t ip_info;
    memset(&ip_info, 0, sizeof(ip_info));
    esp_netif_set_ip4_addr(&ip_info.ip, CAPTIVE_PORTAL_IP);
    ip_info.gw = ip_info.ip;  // DHCP hands us out as the router (and, by default, the DNS server)
    esp_netif_set_ip4_addr(&ip_info.netmask, 255, 255, 255, 0);
    if (ESP_OK != esp_netif_set_ip_info(netif, &ip_info)) {
        ESP_LOGE(TAG, "Couldn't set the softAP address");
        esp_netif_dhcps_start(netif);
        return false;
    }

    char ip_addr[16];
    inet_ntoa_r(ip_info.ip.addr, ip_addr, 16);
    ESP_LOGI(TAG, "softAP address: %s", ip_addr);

    // turn the IP into a URI
    captive_portal_uri = (char*)malloc(32 * sizeof(char));
    if (captive_portal_uri == NULL) {
        esp_netif_dhcps_start(netif);
        return false;
    }
    strcpy(captive_portal_uri, "http://");
    strcat(captive_portal_uri, ip_addr);

#if CAPTIVE_PORTAL_DHCP_URI
    // set the DHCP option 114
    if (ESP_OK != esp_netif_dhcps_option(netif, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, captive_portal_uri, strlen(captive_portal_uri))) {
        free(captive_portal_uri);
        captive_portal_uri = NULL;
        esp_netif_dhcps_start(netif);
        return false;
    }
#endif
    if (ESP_OK != esp_netif_dhcps_start(netif)) {
        free(captive_portal_uri);
        captive_portal_uri = NULL;
        return false;
    }
    return true;
}

// how long the "saved" page gets to reach the phone (along with its
// stylesheet) before the device restarts
#ifndef CAPTIVE_PORTAL_RESTART_DELAY_MS
#define CAPTIVE_PORTAL_RESTART_DELAY_MS 2000
#endif
static volatile bool restart_pending = false;
static void restart_task(void* arg) {
    vTaskDelay(pdMS_TO_TICKS(CAPTIVE_PORTAL_RESTART_DELAY_MS));
    puts("Configuration saved. Restarting");
    esp_restart();
}
// sends the "saved" page, then restarts the device shortly after
static void httpd_send_saved_and_restart(void* resp_arg) {
    httpd_content_saved_clasp(resp_arg);  // frees resp_arg
    if (!restart_pending) {
        restart_pending = true;
        if (pdPASS != xTaskCreate(restart_task, "portal_restart", 2048, NULL, 5, NULL)) {
            puts("Configuration saved. Restarting");
            esp_restart();
        }
    }
}

// parse the query parameters and apply them to the settings.
// Returns true when the settings changed and the device needs to restart.
static bool parse_url_and_apply(const char* url) {
    const char* query = strchr(url, '?');
    // ssid typed in by hand (hidden networks, or anything not in the scan)
    char ssid[129];
    ssid[0]='\0';
    // ssid picked from the scanned network dropdown. Empty means "Other"
    char ssid_sel[129];
    ssid_sel[0]='\0';
    char pass[129];
    pass[0]='\0';
    char tz[32];
    tz[0]='\0';
    char name[HTTPD_QUERY_FIELD_MAX+1];
    char value[HTTPD_QUERY_FIELD_MAX+1];
    bool restart = false;
    bool set_creds = false;
    bool set_tz = false;
    bool set_military = false;
    bool set_dark = false;
    bool configured = false;
    if (query != NULL) {
        while (1) {
            query = httpd_crack_query(query, name, value);
            if (!query) {
                break;
            }
            if(0==strcmp("ssid",name)) {
                set_creds=true;
                httpd_url_decode(ssid,sizeof(ssid),value);
            }
            if(0==strcmp("ssidsel",name)) {
                set_creds=true;
                httpd_url_decode(ssid_sel,sizeof(ssid_sel),value);
            }
            if(0==strcmp("pass",name)) {
                set_creds = true;
                httpd_url_decode(pass,sizeof(pass),value);
            }
            if(0==strcmp("tz",name)) {
                set_tz=true;
                httpd_url_decode(tz,sizeof(tz),value);
            }
            if(0==strcmp("military",name)) {
                set_military=true;
            }
            if(0==strcmp("dark",name)) {
                set_dark=true;
            }
            if(0==strcmp("configure",name)) {
                configured=true;
            }
        }
    }
    // only apply settings when the form was actually submitted
    if(!configured) {
        return false;
    }
    if(set_creds) {
        // a network picked from the dropdown wins over the typed in one
        const char* final_ssid = ssid_sel[0]?ssid_sel:ssid;
        config_clear_values("wifi");
        config_add_value("wifi",final_ssid);
        config_add_value("wifi",pass);
        restart = true;
    }
    if(set_tz) {
        char* endp = NULL;
        long idx = strtol(tz,&endp,10);
        if(endp!=tz && idx>=0 && idx<(long)timezones_size) {
            char buf[32];
            snprintf(buf,sizeof(buf),"%ld",timezones[idx].offset);
            config_clear_values("tzoffset");
            config_add_value("tzoffset",buf);
            config_clear_values("timezone");
            config_add_value("timezone",timezones[idx].name);
            restart=true;
        }
    }
    bool old_military = config_get_value("military",0,NULL,0);
    config_clear_values("military");
    if(set_military) {
        config_add_value("military","1");
    }
    if(set_military!=old_military) {
        restart = true;
    }
    bool old_dark = config_get_value("dark",0,NULL,0);
    config_clear_values("dark");
    if(set_dark) {
        config_add_value("dark","1");
    }
    if(set_dark!=old_dark) {
        restart = true;
    }
    return restart;
}
static esp_err_t httpd_err_handler(httpd_req_t *req, httpd_err_code_t error) {
    ESP_LOGI(TAG,"Sending captive portal redirect");
    httpd_async_resp_arg_t* resp_arg = (httpd_async_resp_arg_t*)malloc(sizeof(httpd_async_resp_arg_t));
    if (resp_arg == NULL) {
        ESP_LOGE(TAG,"No memory for HTTP request!");
        return ESP_ERR_NO_MEM;
    }
    resp_arg->fd = httpd_req_to_sockfd(req);
    if (resp_arg->fd == -1) {
        free(resp_arg);
        return ESP_FAIL;
    }
    resp_arg->hd = httpd_handle;
    ESP_LOGE(TAG,"Queueing HTTP response");
    return httpd_queue_work(httpd_handle,httpd_content_index_clasp, resp_arg);
}
static esp_err_t httpd_handle_request(httpd_req_t* req) {
    httpd_work_fn_t handler = (httpd_work_fn_t)req->user_ctx;
    if (handler == NULL) {
        ESP_LOGE(TAG,"No HTTP handler!");
        return ESP_FAIL;
    }
    if (parse_url_and_apply(req->uri)) {
        // answer with the "saved" page instead, and restart after it's sent
        handler = httpd_send_saved_and_restart;
    }
    httpd_async_resp_arg_t* resp_arg = (httpd_async_resp_arg_t*)malloc(sizeof(httpd_async_resp_arg_t));
    if (resp_arg == NULL) {
        ESP_LOGE(TAG,"No memory for HTTP request!");
        return ESP_ERR_NO_MEM;
    }
    resp_arg->fd = httpd_req_to_sockfd(req);
    if (resp_arg->fd == -1) {
        free(resp_arg);
        return ESP_FAIL;
    }
    resp_arg->hd = httpd_handle;
    ESP_LOGE(TAG,"Queueing HTTP response");
    return httpd_queue_work(httpd_handle, handler, resp_arg);
}
static bool www_start(void) {
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = HTTPD_RESPONSE_HANDLER_COUNT;
    config.max_open_sockets = CONFIG_LWIP_MAX_SOCKETS-3;
    config.lru_purge_enable = true;
    // Start the httpd server
    ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
    if (httpd_start(&server, &config) == ESP_OK) {
        // Set URI handlers
        ESP_LOGI(TAG, "Registering Captive Portal URI handlers");
        if(ESP_OK!=httpd_register_err_handler(server,HTTPD_404_NOT_FOUND,httpd_err_handler)) {
            return httpd_stop(server);
            httpd_handle = NULL;
            return false;
        }
        for (int i = 0; i < HTTPD_RESPONSE_HANDLER_COUNT; ++i) {
            httpd_uri_t uri_config;
            const httpd_response_handler_t* resp = &httpd_response_handlers[i];
            memset(&uri_config, 0, sizeof(uri_config));
            uri_config.handler = httpd_handle_request;
            uri_config.method = HTTP_GET;
            uri_config.uri = resp->path_encoded;
            httpd_work_fn_t fn = resp->handler;
            uri_config.user_ctx = fn;
            if (ESP_OK != httpd_register_uri_handler(server, &uri_config)) {
                ESP_LOGI(TAG, "Failed to register handler");
                httpd_stop(server);
                httpd_handle = NULL;
                return false;
            }
        }
        
        httpd_handle = server;
        return true;
    }

    ESP_LOGI(TAG, "Error starting server!");
    return false;
}
void captive_portal_end(void) {
    if(dns_handle) {
        stop_dns_server(dns_handle);
        dns_handle = NULL;
    }
    if(httpd_handle!=NULL) {
        httpd_stop(httpd_handle);
        httpd_handle = NULL;
    }
    esp_netif_dhcpc_stop(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"));
    wifi_deinit_softap();
    esp_netif_destroy_default_wifi(wifi_ap);
    nvs_flash_deinit();
    esp_event_loop_delete_default();
    esp_netif_deinit();
    if(captive_portal_uri!=NULL) {
        free(captive_portal_uri);
        captive_portal_uri = NULL;
    }
}
static captive_portal_callback_t captive_portal_on_sta_connect_fn = NULL;
static void* captive_portal_on_sta_connect_state = NULL;
void captive_portal_on_sta_connect(captive_portal_callback_t callback, void* state) {
    captive_portal_on_sta_connect_fn = callback;
    captive_portal_on_sta_connect_state = state;
}
static captive_portal_callback_t captive_portal_on_sta_disconnect_fn = NULL;
static void* captive_portal_on_sta_disconnect_state = NULL;
void captive_portal_on_sta_disconnect(captive_portal_callback_t callback, void* state) {
    captive_portal_on_sta_disconnect_fn = callback;
    captive_portal_on_sta_disconnect_state = state;
}

static wifi_sta_list_t dhcp_sta_list;
void dhcp_monitor(void* arg) {
    bool connected = false;
    while(dns_handle!=NULL) {
        vTaskDelay(5);
        if(ESP_OK==esp_wifi_ap_get_sta_list(&dhcp_sta_list)) {
            if(dhcp_sta_list.num>0) {
                if(!connected) {
                    connected = true;
                    if(captive_portal_on_sta_connect_fn!=NULL) {
                        captive_portal_on_sta_connect_fn(captive_portal_on_sta_connect_state);
                    }
                }
            } else {
                if(connected) {
                    connected = false;
                    if(captive_portal_on_sta_disconnect_fn!=NULL) {
                        captive_portal_on_sta_disconnect_fn(captive_portal_on_sta_disconnect_state);
                    }
                }
            }
        }
    }
    vTaskDelete(NULL);
}
bool captive_portal_init(void) {
    if(dns_handle!=NULL) {
        return true;
    }
    bool loop_created = false;
    bool nvs_inited = false;
    
    bool init_ap = false;
    bool init_dhcp = false;
    bool www_started = false;
// Initialize NVS needed by Wi-Fi
    if (ESP_OK != nvs_flash_init()) {
        ESP_LOGE(TAG,"NVS flash init failed");
        goto error;
    }
    nvs_inited = true;
    // Initialize networking stack
    if (ESP_OK != esp_netif_init()) {
        ESP_LOGE(TAG,"Net IF init failed");
        return false;
    }
    
    // Create default event loop needed by the  main app
    if (ESP_OK != esp_event_loop_create_default()) {
        ESP_LOGE(TAG,"event loop creation failed");
        goto error;
    }
    loop_created = true;
    wifi_scan_networks_and_choose_portal_ssid();
    
    // Initialize Wi-Fi including netif with default config
    wifi_ap = esp_netif_create_default_wifi_ap();
    if (wifi_ap == NULL) {
        ESP_LOGE(TAG,"create default wifi ap failed");
        goto error;
    }
    // Initialise ESP32 in SoftAP mode
    if(!wifi_init_softap()) {
        ESP_LOGE(TAG,"wifi init softap failed");
        goto error;
    }
    init_ap=true;
    if(!dhcp_set_captiveportal_url()) {
        ESP_LOGE(TAG,"DHCP init failed");
        goto error;
    }
    init_dhcp = true;
    
    // Start the server for the first time
    if(!www_start()) {
        ESP_LOGE(TAG,"httpd  init failed");
        goto error;
    }
    www_started = true;
    // Start the DNS server that will redirect all queries to the softAP IP
    dns_server_config_t config = DNS_SERVER_CONFIG_SINGLE("*" /* all A queries */, "WIFI_AP_DEF" /* softAP netif ID */);
    dns_handle = start_dns_server(&config);
    if(dns_handle==NULL) {
        ESP_LOGE(TAG,"DNS init failed");
        goto error;
    }
    TaskHandle_t th;
    xTaskCreate(dhcp_monitor,"dhcp_monitor",4096,NULL,10,&th);
    if(th==NULL) {
        goto error;
    }
    return true;
error:
    if(dns_handle) {
        stop_dns_server(dns_handle);
        dns_handle = NULL;
    }
    if(www_started) {
        httpd_stop(httpd_handle);
        httpd_handle = NULL;
    }
    if(init_dhcp) {
        esp_netif_dhcpc_stop(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"));
    }
    if(init_ap) {
        wifi_deinit_softap();
    }
    if (wifi_ap != NULL) {
        esp_netif_destroy_default_wifi(wifi_ap);
    }
    if (nvs_inited) {
        nvs_flash_deinit();
    }
    if (loop_created) {
        esp_event_loop_delete_default();
    }

    esp_netif_deinit();
    if(captive_portal_uri!=NULL) {
        free(captive_portal_uri);
        captive_portal_uri = NULL;
    }
    return false;
}
static void httpd_send_block(const char* data, size_t len, void* arg) {
    if (!data || !len) {
        return;
    }
    httpd_async_resp_arg_t* resp_arg = (httpd_async_resp_arg_t*)arg;
    int fd = resp_arg->fd;
    httpd_handle_t hd = (httpd_handle_t)resp_arg->hd;
    httpd_socket_send(hd, fd, data, len, 0);
}
static void httpd_send_chunked(const char* buffer, size_t buffer_len,
                        void* arg) {
    char buf[64];
    if (buffer && buffer_len) {
        itoa(buffer_len, buf, 16);
        strcat(buf, "\r\n");
        httpd_send_block(buf, strlen(buf), arg);
        httpd_send_block(buffer, buffer_len, arg);
        httpd_send_block("\r\n", 2, arg);
        return;
    }
    httpd_send_block("0\r\n\r\n", 5, arg);
}
static void httpd_send_expr(const char* expr, void* arg) {
    if (!expr || !*expr) {
        return;
    }
    httpd_send_chunked(expr, strlen(expr), arg);
}
// sends text with HTML special characters escaped, so things like
// SSIDs can be safely placed in element content and attribute values
static void httpd_send_html(const char* text, void* arg) {
    if (!text || !*text) {
        return;
    }
    char buf[128];
    size_t len = 0;
    while (*text) {
        const char* rep = NULL;
        switch (*text) {
            case '&': rep = "&amp;"; break;
            case '<': rep = "&lt;"; break;
            case '>': rep = "&gt;"; break;
            case '"': rep = "&quot;"; break;
            case '\'': rep = "&#39;"; break;
            default: break;
        }
        size_t rlen = rep ? strlen(rep) : 1;
        if (len + rlen > sizeof(buf)) {
            httpd_send_chunked(buf, len, arg);
            len = 0;
        }
        if (rep) {
            memcpy(buf + len, rep, rlen);
        } else {
            buf[len] = *text;
        }
        len += rlen;
        ++text;
    }
    if (len) {
        httpd_send_chunked(buf, len, arg);
    }
}
static const char* httpd_crack_query(const char* url_part, char* name,
                                     char* value) {
    if (url_part == NULL || !*url_part) return NULL;
    const char start = *url_part;
    if (start == '&' || start == '?') {
        ++url_part;
    }
    size_t i = 0;
    char* name_cur = name;
    while (*url_part && *url_part != '=' && *url_part != '&') {
        if (i < HTTPD_QUERY_FIELD_MAX) {
            *name_cur++ = *url_part;
        }
        ++url_part;
        ++i;
    }
    *name_cur = '\0';
    if (!*url_part || *url_part == '&') {
        *value = '\0';
        return url_part;
    }
    ++url_part;
    i = 0;
    char* value_cur = value;
    while (*url_part && *url_part != '&') {
        if (i < HTTPD_QUERY_FIELD_MAX) {
            *value_cur++ = *url_part;
        }
        ++url_part;
        ++i;
    }
    *value_cur = '\0';
    return url_part;
}
static char* httpd_url_decode(char* dst, size_t dstlen, const char* src) {
    char a, b;
    if (!dstlen) {
        return dst;
    }
    --dstlen; // reserve room for the null terminator
    while (*src && dstlen) {
        if ((*src == '%') && ((a = src[1]) && (b = src[2])) &&
            (isxdigit(a) && isxdigit(b))) {
            if (a >= 'a') a -= 'a' - 'A';
            if (a >= 'A')
                a -= ('A' - 10);
            else
                a -= '0';
            if (b >= 'a') b -= 'a' - 'A';
            if (b >= 'A')
                b -= ('A' - 10);
            else
                b -= '0';
            *dst++ = 16 * a + b;
            dstlen--;
            src += 3;
        } else if (*src == '+') {
            *dst++ = ' ';
            dstlen--;
            src++;
        } else {
            *dst++ = *src++;
            dstlen--;
        }
    }
    *dst = '\0';
    return dst;
}
bool captive_portal_get_address(char* out_address,size_t out_address_length) {
    if(dns_handle==NULL) {
        return false;
    }
    strncpy(out_address,captive_portal_uri,out_address_length);
    return true;
}

bool captive_portal_get_credentials(char* out_ssid,size_t out_ssid_length, char* out_pass,size_t out_pass_length) {
    if(dns_handle==NULL) {
        return false;
    }
    strncpy(out_ssid,wifi_ssid,out_ssid_length);
    strncpy(out_pass,wifi_pass,out_pass_length);
    return true;
}
bool captive_portal_get_ap_address(char* out_address,size_t out_address_length) {
    if(dns_handle==NULL) {
        return false;
    }
    // https://www.wi-fi.org/system/files/WPA3%20Specification%20v3.5.pdf (page 37)
    //WIFI:T:WPA;S:<SSID>;P:<PASS>;;
    strcpy(out_address, "WIFI:T:WPA;S:");
    strcat(out_address, wifi_ssid);
    strcat(out_address, ";P:");
    strcat(out_address, wifi_pass);
    strcat(out_address, ";;");
    return true;
}
#endif