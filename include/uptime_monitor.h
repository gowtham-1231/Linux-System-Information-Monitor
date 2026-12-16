#ifndef UPTIME_MONITOR_H
#define UPTIME_MONITOR_H

/* Holds system uptime in total seconds and its days/hours/minutes/seconds breakdown. */
typedef struct {
    double uptime_seconds;
    unsigned long long days;
    unsigned int hours;
    unsigned int minutes;
    unsigned int seconds;
    int valid;
} UptimeInfo;

/* Initializes an UptimeInfo structure to zeroed, invalid defaults. */
void uptime_info_init(UptimeInfo *info);

/*
 * Parses system uptime (first floating-point value in seconds) from a
 * /proc/uptime-format file and computes days, hours, minutes, and seconds.
 * Returns 0 on success, or -1 if arguments are NULL, the file cannot be read,
 * or the uptime value is missing, negative, NaN/infinity, or out of range.
 */
int uptime_monitor_parse_uptime_file(const char *path, UptimeInfo *info);

/*
 * Collects live system uptime from /proc/uptime.
 * Returns 0 on success, or -1 if info is NULL or collection fails.
 */
int uptime_monitor_collect(UptimeInfo *info);

/*
 * Prints formatted uptime information to standard output.
 * Returns 0 on success, or -1 if info is NULL or writing fails.
 */
int uptime_monitor_print(const UptimeInfo *info);

#endif
