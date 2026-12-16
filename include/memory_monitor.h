#ifndef MEMORY_MONITOR_H
#define MEMORY_MONITOR_H

/* Holds memory metrics parsed from /proc/meminfo (raw values in KiB). */
typedef struct {
    unsigned long long total_kb;
    unsigned long long available_kb;
    unsigned long long free_kb;
    unsigned long long used_kb;
    double usage_percent;
    int has_total;
    int has_available;
    int has_free;
    int valid;
} MemoryInfo;

/* Initializes a MemoryInfo structure to zeroed, invalid defaults. */
void memory_info_init(MemoryInfo *info);

/*
 * Parses MemTotal, MemAvailable, and MemFree from a /proc/meminfo-format file,
 * validates them, and computes used_kb and usage_percent.
 * Returns 0 on success, or -1 if arguments are NULL, the file cannot be read,
 * required fields are missing/malformed, total_kb is 0, or available_kb > total_kb.
 */
int memory_monitor_parse_meminfo_file(const char *path, MemoryInfo *info);

/*
 * Collects live memory information from /proc/meminfo.
 * Returns 0 on success, or -1 if info is NULL or collection fails.
 */
int memory_monitor_collect(MemoryInfo *info);

/*
 * Prints formatted memory information (MiB/GiB and usage %) to standard output.
 * Returns 0 on success, or -1 if info is NULL or writing fails.
 */
int memory_monitor_print(const MemoryInfo *info);

#endif
