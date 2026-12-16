#include "memory_monitor.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROC_MEMINFO_PATH "/proc/meminfo"
#define MEMINFO_LINE_MAX 512
#define KIB_PER_MIB 1024.0
#define KIB_PER_GIB (1024.0 * 1024.0)
#define KIB_GIB_THRESHOLD (1024ULL * 1024ULL)

/* Discards any unread remainder when a line exceeded the fgets buffer. */
static void discard_line_remainder(FILE *fp, const char *line)
{
    if (strchr(line, '\n') == NULL && !feof(fp)) {
        int ch;
        while ((ch = fgetc(fp)) != '\n' && ch != EOF) {
        }
    }
}

/* Trims leading and trailing whitespace in-place and returns the trimmed start. */
static char *trim_whitespace(char *str)
{
    size_t len;

    while (*str != '\0' && isspace((unsigned char)*str)) {
        str++;
    }

    len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }

    return str;
}

/*
 * Parses a /proc/meminfo numeric field (e.g. "7982972 kB" or "1024").
 * Rejects negative signs, overflow, non-numeric tokens, and unexpected units.
 */
static int parse_meminfo_kb(const char *raw, unsigned long long *out_kb)
{
    const char *p = raw;
    char *endptr = NULL;
    unsigned long long val;

    if (raw == NULL || out_kb == NULL) {
        return -1;
    }

    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }

    if (*p == '\0' || !isdigit((unsigned char)*p)) {
        return -1;
    }

    errno = 0;
    val = strtoull(p, &endptr, 10);
    if (errno == ERANGE || endptr == p) {
        return -1;
    }

    if (*endptr != '\0') {
        /* Require whitespace separation before an optional "kB" unit. */
        if (!isspace((unsigned char)*endptr)) {
            return -1;
        }

        while (*endptr != '\0' && isspace((unsigned char)*endptr)) {
            endptr++;
        }

        if (*endptr != '\0' && strcmp(endptr, "kB") != 0) {
            return -1;
        }
    }

    *out_kb = val;
    return 0;
}

/* Formats a value in KiB as GiB (>= 1 GiB) or MiB (< 1 GiB). */
static void format_memory_size(unsigned long long kb, char *buf, size_t buf_size)
{
    if (buf == NULL || buf_size == 0) {
        return;
    }

    if (kb >= KIB_GIB_THRESHOLD) {
        snprintf(buf, buf_size, "%.2f GiB", (double)kb / KIB_PER_GIB);
    } else {
        snprintf(buf, buf_size, "%.1f MiB", (double)kb / KIB_PER_MIB);
    }
}

void memory_info_init(MemoryInfo *info)
{
    if (info == NULL) {
        return;
    }

    memset(info, 0, sizeof(*info));
}

int memory_monitor_parse_meminfo_file(const char *path, MemoryInfo *info)
{
    FILE *fp;
    char line[MEMINFO_LINE_MAX];

    if (path == NULL || info == NULL) {
        return -1;
    }

    memory_info_init(info);

    fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Warning: could not open %s: %s\n",
                path, strerror(errno));
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        char *colon;
        char *key;
        char *value;
        const struct {
            const char *name;
            unsigned long long *target;
            int *seen_flag;
        } fields[] = {
            {"MemTotal", &info->total_kb, &info->has_total},
            {"MemAvailable", &info->available_kb, &info->has_available},
            {"MemFree", &info->free_kb, &info->has_free}
        };

        discard_line_remainder(fp, line);

        colon = strchr(line, ':');
        if (colon == NULL) {
            continue;
        }

        *colon = '\0';
        key = trim_whitespace(line);
        value = trim_whitespace(colon + 1);

        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
            if (strcmp(key, fields[i].name) == 0) {
                if (parse_meminfo_kb(value, fields[i].target) != 0) {
                    fprintf(stderr, "Warning: invalid %s value in %s\n",
                            fields[i].name, path);
                    fclose(fp);
                    memory_info_init(info);
                    return -1;
                }
                *fields[i].seen_flag = 1;
                break;
            }
        }
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        memory_info_init(info);
        return -1;
    }

    fclose(fp);

    if (!info->has_total || !info->has_available || !info->has_free) {
        fprintf(stderr, "Warning: missing required memory fields in %s\n", path);
        memory_info_init(info);
        return -1;
    }

    if (info->total_kb == 0) {
        fprintf(stderr, "Warning: MemTotal is zero in %s\n", path);
        memory_info_init(info);
        return -1;
    }

    if (info->available_kb > info->total_kb) {
        fprintf(stderr, "Warning: MemAvailable exceeds MemTotal in %s\n", path);
        memory_info_init(info);
        return -1;
    }

    info->used_kb = info->total_kb - info->available_kb;
    info->usage_percent = ((double)info->used_kb / (double)info->total_kb) * 100.0;
    info->valid = 1;

    return 0;
}

int memory_monitor_collect(MemoryInfo *info)
{
    if (info == NULL) {
        return -1;
    }

    return memory_monitor_parse_meminfo_file(PROC_MEMINFO_PATH, info);
}

int memory_monitor_print(const MemoryInfo *info)
{
    char total_str[32];
    char used_str[32];
    char available_str[32];
    char free_str[32];

    if (info == NULL) {
        return -1;
    }

    if (!info->valid) {
        if (printf("\nMemory Information:\n"
                   "  Total         : N/A\n"
                   "  Used          : N/A\n"
                   "  Available     : N/A\n"
                   "  Free          : N/A\n"
                   "  Usage         : N/A\n") < 0) {
            return -1;
        }
        return 0;
    }

    format_memory_size(info->total_kb, total_str, sizeof(total_str));
    format_memory_size(info->used_kb, used_str, sizeof(used_str));
    format_memory_size(info->available_kb, available_str, sizeof(available_str));
    format_memory_size(info->free_kb, free_str, sizeof(free_str));

    if (printf("\nMemory Information:\n"
               "  Total         : %s\n"
               "  Used          : %s\n"
               "  Available     : %s\n"
               "  Free          : %s\n"
               "  Usage         : %.1f%%\n",
               total_str,
               used_str,
               available_str,
               free_str,
               info->usage_percent) < 0) {
        return -1;
    }

    return 0;
}
