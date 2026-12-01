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

extern const timezone_entry_t timezones[];
extern const size_t timezones_size;

/// @brief Finds a timezone index by its stored name, falling back to its offset
/// @param name The stored timezone name, or NULL
/// @param offset_str The stored offset in seconds as a string, or NULL
/// @return The index of the matching timezone, or 0 (UTC) if none match
size_t timezones_find(const char* name, const char* offset_str);

#endif // TIMEZONES_H
