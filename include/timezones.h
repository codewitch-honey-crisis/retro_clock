#ifndef TIMEZONES_H
#define TIMEZONES_H
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

// Table of selectable timezones for the configuration portal.
// The display name is what gets stored in the "timezone" config key, so
// avoid renaming entries if you want existing devices to keep their selection
// (if no name matches, the portal falls back to the first entry with the stored offset).
// offset is in seconds from UTC, and is what gets stored in "tzoffset".
// Offsets are standard time (no DST) unless the name says otherwise,
// e.g. the "Daylight Time" entries and "(UTC+01:00) Edinburgh, London".
// Reviewed against tzdata 2026f. British Columbia, Yukon, Alberta,
// Northwest Territories and Manitoba no longer change clocks, so their
// offsets are year-round.
typedef struct {
    const char* name;
    long offset;
} timezone_entry_t;

static const timezone_entry_t timezones[] = {
    { "(UTC) Coordinated Universal Time", 0 },
    { "(UTC-12:00) International Date Line West", -43200 },
    { "(UTC-11:00) Coordinated Universal Time-11", -39600 },
    { "(UTC-10:00) Hawaii", -36000 },
    { "(UTC-09:00) Alaska", -32400 },
    { "(UTC-08:00) Baja California", -28800 },
    { "(UTC-08:00) Pacific Standard Time (US)", -28800 },
    { "(UTC-07:00) Pacific Daylight Time (US & Canada)", -25200 },
    { "(UTC-07:00) Arizona", -25200 },
    { "(UTC-07:00) La Paz, Mazatlan", -25200 },
    { "(UTC-07:00) Mountain Time (US & Canada)", -25200 },
    { "(UTC-07:00) British Columbia", -25200 },
    { "(UTC-07:00) Yukon", -25200 },
    { "(UTC-07:00) Nunavut West (Cambridge Bay)", -25200 },
    { "(UTC-06:00) Central America", -21600 },
    { "(UTC-06:00) Central Time (US & Canada)", -21600 },
    { "(UTC-06:00) Guadalajara, Mexico City, Monterrey", -21600 },
    { "(UTC-06:00) Saskatchewan", -21600 },
    { "(UTC-06:00) Alberta", -21600 },
    { "(UTC-06:00) Northwest Territories", -21600 },
    { "(UTC-06:00) Nunavut Central (Rankin Inlet)", -21600 },
    { "(UTC-05:00) Bogota, Lima, Quito", -18000 },
    { "(UTC-05:00) Eastern Time (US & Canada)", -18000 },
    { "(UTC-05:00) Indiana (East)", -18000 },
    { "(UTC-05:00) Manitoba, Northwestern Ontario", -18000 },
    { "(UTC-05:00) Ontario, Quebec", -18000 },
    { "(UTC-05:00) Nunavut East (Iqaluit)", -18000 },
    { "(UTC-04:00) Eastern Daylight Time (US & Canada)", -14400 },
    { "(UTC-04:00) Caracas", -14400 },
    { "(UTC-04:00) Atlantic Time (Canada)", -14400 },
    { "(UTC-04:00) Cuiaba", -14400 },
    { "(UTC-04:00) Georgetown, La Paz, Manaus, San Juan", -14400 },
    { "(UTC-04:00) Santiago", -14400 },
    { "(UTC-04:00) New Brunswick, Nova Scotia, Prince Edward Island", -14400 },
    { "(UTC-04:00) Labrador", -14400 },
    { "(UTC-03:30) Newfoundland", -12600 },
    { "(UTC-03:00) Asuncion", -10800 },
    { "(UTC-03:00) Brasilia", -10800 },
    { "(UTC-03:00) Buenos Aires", -10800 },
    { "(UTC-03:00) Cayenne, Fortaleza", -10800 },
    { "(UTC-03:00) Montevideo", -10800 },
    { "(UTC-03:00) Salvador", -10800 },
    { "(UTC-02:00) Greenland", -7200 },
    { "(UTC-02:00) Coordinated Universal Time-02", -7200 },
    { "(UTC-02:00) Mid-Atlantic - Old", -7200 },
    { "(UTC-01:00) Azores", -3600 },
    { "(UTC-01:00) Cape Verde Is.", -3600 },
    { "(UTC) Casablanca", 0 },
    { "(UTC) Edinburgh, London", 0 },
    { "(UTC) Dublin, Lisbon", 0 },
    { "(UTC) Monrovia, Reykjavik", 0 },
    { "(UTC+01:00) Edinburgh, London", 3600 },
    { "(UTC+01:00) Amsterdam, Berlin, Bern, Rome, Stockholm, Vienna", 3600 },
    { "(UTC+01:00) Belgrade, Bratislava, Budapest, Ljubljana, Prague", 3600 },
    { "(UTC+01:00) Brussels, Copenhagen, Madrid, Paris", 3600 },
    { "(UTC+01:00) Sarajevo, Skopje, Warsaw, Zagreb", 3600 },
    { "(UTC+01:00) West Central Africa", 3600 },
    { "(UTC+02:00) Windhoek", 7200 },
    { "(UTC+02:00) Athens, Bucharest", 7200 },
    { "(UTC+02:00) Beirut", 7200 },
    { "(UTC+02:00) Cairo", 7200 },
    { "(UTC+02:00) E. Europe", 7200 },
    { "(UTC+02:00) Harare, Pretoria", 7200 },
    { "(UTC+02:00) Helsinki, Kyiv, Riga, Sofia, Tallinn, Vilnius", 7200 },
    { "(UTC+02:00) Jerusalem", 7200 },
    { "(UTC+02:00) Tripoli", 7200 },
    { "(UTC+02:00) Kaliningrad", 7200 },
    { "(UTC+03:00) Damascus", 10800 },
    { "(UTC+03:00) Istanbul", 10800 },
    { "(UTC+03:00) Amman", 10800 },
    { "(UTC+03:00) Baghdad", 10800 },
    { "(UTC+03:00) Kuwait, Riyadh", 10800 },
    { "(UTC+03:00) Nairobi", 10800 },
    { "(UTC+03:00) Moscow, St. Petersburg, Volgograd, Minsk", 10800 },
    { "(UTC+03:30) Tehran", 12600 },
    { "(UTC+04:00) Samara, Ulyanovsk, Saratov", 14400 },
    { "(UTC+04:00) Abu Dhabi, Muscat", 14400 },
    { "(UTC+04:00) Baku", 14400 },
    { "(UTC+04:00) Port Louis", 14400 },
    { "(UTC+04:00) Tbilisi", 14400 },
    { "(UTC+04:00) Yerevan", 14400 },
    { "(UTC+04:30) Kabul", 16200 },
    { "(UTC+05:00) Ashgabat, Tashkent", 18000 },
    { "(UTC+05:00) Yekaterinburg", 18000 },
    { "(UTC+05:00) Islamabad, Karachi", 18000 },
    { "(UTC+05:00) Astana", 18000 },
    { "(UTC+05:30) Chennai, Kolkata, Mumbai, New Delhi", 19800 },
    { "(UTC+05:30) Sri Jayawardenepura", 19800 },
    { "(UTC+05:45) Kathmandu", 20700 },
    { "(UTC+06:00) Dhaka", 21600 },
    { "(UTC+06:30) Yangon (Rangoon)", 23400 },
    { "(UTC+07:00) Bangkok, Hanoi, Jakarta", 25200 },
    { "(UTC+07:00) Novosibirsk", 25200 },
    { "(UTC+08:00) Beijing, Chongqing, Hong Kong, Urumqi", 28800 },
    { "(UTC+08:00) Krasnoyarsk", 28800 },
    { "(UTC+08:00) Kuala Lumpur, Singapore", 28800 },
    { "(UTC+08:00) Perth", 28800 },
    { "(UTC+08:00) Taipei", 28800 },
    { "(UTC+08:00) Ulaanbaatar", 28800 },
    { "(UTC+08:00) Irkutsk", 28800 },
    { "(UTC+09:00) Osaka, Sapporo, Tokyo", 32400 },
    { "(UTC+09:00) Seoul", 32400 },
    { "(UTC+09:00) Yakutsk", 32400 },
    { "(UTC+09:30) Adelaide", 34200 },
    { "(UTC+09:30) Darwin", 34200 },
    { "(UTC+10:00) Brisbane", 36000 },
    { "(UTC+10:00) Canberra, Melbourne, Sydney", 36000 },
    { "(UTC+10:00) Guam, Port Moresby", 36000 },
    { "(UTC+10:00) Hobart", 36000 },
    { "(UTC+10:00) Vladivostok", 36000 },
    { "(UTC+11:00) Solomon Is., New Caledonia", 39600 },
    { "(UTC+11:00) Sakhalin", 39600 },
    { "(UTC+11:00) Magadan", 39600 },
    { "(UTC+12:00) Auckland, Wellington", 43200 },
    { "(UTC+12:00) Coordinated Universal Time+12", 43200 },
    { "(UTC+12:00) Fiji", 43200 },
    { "(UTC+12:00) Petropavlovsk-Kamchatsky - Old", 43200 },
    { "(UTC+13:00) Nuku'alofa", 46800 },
    { "(UTC+13:00) Samoa", 46800 },
};
#define TIMEZONES_COUNT (sizeof(timezones)/sizeof(timezones[0]))

/// @brief Finds a timezone index by its stored name, falling back to its offset
/// @param name The stored timezone name, or NULL
/// @param offset_str The stored offset in seconds as a string, or NULL
/// @return The index of the matching timezone, or 0 (UTC) if none match
static inline size_t timezones_find(const char* name, const char* offset_str) {
    if(name!=NULL && *name) {
        for(size_t i = 0;i<TIMEZONES_COUNT;++i) {
            if(0==strcmp(timezones[i].name,name)) {
                return i;
            }
        }
    }
    if(offset_str!=NULL && *offset_str) {
        long ofs = strtol(offset_str,NULL,10);
        for(size_t i = 0;i<TIMEZONES_COUNT;++i) {
            if(timezones[i].offset==ofs) {
                return i;
            }
        }
    }
    return 0;
}

#endif // TIMEZONES_H
