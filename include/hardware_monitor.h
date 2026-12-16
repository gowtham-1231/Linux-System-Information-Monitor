#ifndef HARDWARE_MONITOR_H
#define HARDWARE_MONITOR_H

#define HARDWARE_INFO_FIELD_MAX 256

/* Holds CPU identity, kernel-reported topology, and optional DMI identifiers. */
typedef struct {
    char cpu_vendor_id[HARDWARE_INFO_FIELD_MAX];
    unsigned int cpu_family;
    unsigned int cpu_model;
    unsigned int cpu_stepping;
    int has_cpu_identity;

    unsigned int reported_cpu_package_count;
    unsigned int reported_cpu_core_count;
    int has_cpu_topology;

    char system_vendor[HARDWARE_INFO_FIELD_MAX];
    char product_name[HARDWARE_INFO_FIELD_MAX];
} HardwareInfo;

/* Initializes unavailable strings and numeric fields to safe defaults. */
void hardware_info_init(HardwareInfo *info);

/*
 * Parses CPU identity fields from the first processor record in a cpuinfo file.
 * Returns 0 on success, or -1 if required fields are missing or invalid.
 */
int hardware_monitor_parse_cpuinfo_file(const char *path, HardwareInfo *info);

/*
 * Counts unique package/core pairs among CPUs listed in the sysfs "online" file.
 * cpu_sysfs_root is the directory containing "online" and "cpuN" directories.
 * Returns 0 on success, or -1 if topology is unavailable or malformed.
 */
int hardware_monitor_parse_topology(const char *cpu_sysfs_root,
                                    HardwareInfo *info);

/*
 * Reads optional sys_vendor and product_name files from a DMI id directory.
 * Missing files are represented as "Unavailable".
 */
int hardware_monitor_read_dmi(const char *dmi_id_root, HardwareInfo *info);

/* Collects hardware information from /proc and /sys. */
int hardware_monitor_collect(HardwareInfo *info);

/* Prints collected hardware information to standard output. */
int hardware_monitor_print(const HardwareInfo *info);

#endif
