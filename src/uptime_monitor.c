#include "uptime_monitor.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROC_UPTIME_PATH "/proc/uptime"
#define UPTIME_LINE_MAX 256
#define SECONDS_PER_MINUTE 60ULL
#define SECONDS_PER_HOUR 3600ULL
#define SECONDS_PER_DAY 86400ULL

/*
 * Parses the primary decimal uptime value in seconds from a /proc/uptime line.
 * Rejects empty input, signs, hex floats, NaN/Inf, range errors, and trailing
 * non-whitespace characters directly attached to the number.
 */
static int parse_uptime_seconds(const char *line, double *out_seconds)
{
    const char *p = line;
    char *endptr = NULL;
    double val;

    if (line == NULL || out_seconds == NULL) {
        return -1;
    }

    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }

    /* Require a decimal digit start (rejects '-', '+', NaN, Inf, and empty text). */
    if (*p == '\0' || !isdigit((unsigned char)*p)) {
        return -1;
    }

    /* Reject hexadecimal floats (e.g., "0x1.fp3"), which strtod() accepts in C11. */
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        return -1;
    }

    errno = 0;
    val = strtod(p, &endptr);
    if (errno == ERANGE || endptr == p) {
        return -1;
    }

    if (*endptr != '\0' && !isspace((unsigned char)*endptr)) {
        return -1;
    }

    /* Reject NaN, infinity, negatives, and values >= 2^64 that overflow uint64. */
    if (!isfinite(val) || val < 0.0 || val >= (double)ULLONG_MAX) {
        return -1;
    }

    *out_seconds = val;
    return 0;
}

void uptime_info_init(UptimeInfo *info)
{
    if (info == NULL) {
        return;
    }

    memset(info, 0, sizeof(*info));
}

int uptime_monitor_parse_uptime_file(const char *path, UptimeInfo *info)
{
    FILE *fp;
    char line[UPTIME_LINE_MAX];
    double seconds_val = 0.0;
    unsigned long long total_secs;
    unsigned long long remainder;

    if (path == NULL || info == NULL) {
        return -1;
    }

    uptime_info_init(info);

    fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Warning: could not open %s: %s\n",
                path, strerror(errno));
        return -1;
    }

    if (fgets(line, sizeof(line), fp) == NULL) {
        if (ferror(fp)) {
            fprintf(stderr, "Warning: error reading %s: %s\n",
                    path, strerror(errno));
        } else {
            fprintf(stderr, "Warning: empty uptime file %s\n", path);
        }
        fclose(fp);
        return -1;
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        return -1;
    }

    fclose(fp);

    if (parse_uptime_seconds(line, &seconds_val) != 0) {
        fprintf(stderr, "Warning: invalid uptime value in %s\n", path);
        return -1;
    }

    total_secs = (unsigned long long)seconds_val;

    info->uptime_seconds = seconds_val;
    info->days = total_secs / SECONDS_PER_DAY;
    remainder = total_secs % SECONDS_PER_DAY;
    info->hours = (unsigned int)(remainder / SECONDS_PER_HOUR);
    remainder %= SECONDS_PER_HOUR;
    info->minutes = (unsigned int)(remainder / SECONDS_PER_MINUTE);
    info->seconds = (unsigned int)(remainder % SECONDS_PER_MINUTE);
    info->valid = 1;

    return 0;
}

int uptime_monitor_collect(UptimeInfo *info)
{
    if (info == NULL) {
        return -1;
    }

    return uptime_monitor_parse_uptime_file(PROC_UPTIME_PATH, info);
}

int uptime_monitor_print(const UptimeInfo *info)
{
    if (info == NULL) {
        return -1;
    }

    if (!info->valid) {
        if (printf("\nSystem Uptime:\n"
                   "  Formatted     : N/A\n"
                   "  Total Seconds : N/A\n") < 0) {
            return -1;
        }
        return 0;
    }

    if (printf("\nSystem Uptime:\n"
               "  Formatted     : %llu %s, %u %s, %u %s, %u %s\n"
               "  Total Seconds : %.2f s\n",
               info->days, (info->days == 1ULL) ? "day" : "days",
               info->hours, (info->hours == 1U) ? "hour" : "hours",
               info->minutes, (info->minutes == 1U) ? "minute" : "minutes",
               info->seconds, (info->seconds == 1U) ? "second" : "seconds",
               info->uptime_seconds) < 0) {
        return -1;
    }

    return 0;
}
