#define _POSIX_C_SOURCE 200809L

#include "hardware_monitor.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROC_CPUINFO_PATH "/proc/cpuinfo"
#define SYS_CPU_ROOT "/sys/devices/system/cpu"
#define SYS_DMI_ID_ROOT "/sys/class/dmi/id"
#define HARDWARE_LINE_MAX 4096
#define HARDWARE_PATH_MAX 512
#define HARDWARE_MAX_ONLINE_CPUS 65536U
#define UNAVAILABLE_VALUE "Unavailable"

typedef struct {
    unsigned int package_id;
    unsigned int core_id;
} CpuTopologyEntry;

/* Copies src into dst safely, always NUL-terminating when dst_size > 0. */
static void safe_copy(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0) {
        return;
    }

    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    snprintf(dst, dst_size, "%s", src);
}

/* Trims leading and trailing whitespace in-place. */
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

/* Parses an unsigned decimal integer and rejects signs, junk, and overflow. */
static int parse_uint_value(const char *text, unsigned int *out)
{
    const char *p = text;
    char *endptr = NULL;
    unsigned long value;

    if (text == NULL || out == NULL) {
        return -1;
    }

    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    if (!isdigit((unsigned char)*p)) {
        return -1;
    }

    errno = 0;
    value = strtoul(p, &endptr, 10);
    if (errno == ERANGE || endptr == p || value > UINT_MAX) {
        return -1;
    }

    while (*endptr != '\0' && isspace((unsigned char)*endptr)) {
        endptr++;
    }
    if (*endptr != '\0') {
        return -1;
    }

    *out = (unsigned int)value;
    return 0;
}

/* Parses an unsigned decimal token and advances the cursor to its delimiter. */
static int parse_uint_token(const char **cursor, unsigned int *out)
{
    const char *p;
    char *endptr = NULL;
    unsigned long value;

    if (cursor == NULL || *cursor == NULL || out == NULL) {
        return -1;
    }

    p = *cursor;
    if (!isdigit((unsigned char)*p)) {
        return -1;
    }

    errno = 0;
    value = strtoul(p, &endptr, 10);
    if (errno == ERANGE || endptr == p || value > UINT_MAX) {
        return -1;
    }

    *cursor = endptr;
    *out = (unsigned int)value;
    return 0;
}

/* Reads one bounded text line. Returns -1 on I/O error or an overlong line. */
static int read_text_line(FILE *fp, char *line, size_t line_size)
{
    if (fgets(line, (int)line_size, fp) == NULL) {
        return -1;
    }

    if (strchr(line, '\n') == NULL && !feof(fp)) {
        int ch;
        while ((ch = fgetc(fp)) != '\n' && ch != EOF) {
        }
        return -1;
    }

    return 0;
}

static void hardware_cpu_identity_init(HardwareInfo *info)
{
    safe_copy(info->cpu_vendor_id, sizeof(info->cpu_vendor_id),
              UNAVAILABLE_VALUE);
    info->cpu_family = 0;
    info->cpu_model = 0;
    info->cpu_stepping = 0;
    info->has_cpu_identity = 0;
}

static void hardware_topology_init(HardwareInfo *info)
{
    info->reported_cpu_package_count = 0;
    info->reported_cpu_core_count = 0;
    info->has_cpu_topology = 0;
}

void hardware_info_init(HardwareInfo *info)
{
    if (info == NULL) {
        return;
    }

    memset(info, 0, sizeof(*info));
    hardware_cpu_identity_init(info);
    hardware_topology_init(info);
    safe_copy(info->system_vendor, sizeof(info->system_vendor),
              UNAVAILABLE_VALUE);
    safe_copy(info->product_name, sizeof(info->product_name),
              UNAVAILABLE_VALUE);
}

int hardware_monitor_parse_cpuinfo_file(const char *path, HardwareInfo *info)
{
    FILE *fp;
    char line[HARDWARE_LINE_MAX];
    char vendor_id[HARDWARE_INFO_FIELD_MAX] = "";
    unsigned int family = 0;
    unsigned int model = 0;
    unsigned int stepping = 0;
    int has_family = 0;
    int has_model = 0;
    int has_stepping = 0;
    int has_content = 0;

    if (path == NULL || info == NULL) {
        return -1;
    }

    hardware_cpu_identity_init(info);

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

        if (strchr(line, '\n') == NULL && !feof(fp)) {
            int ch;
            while ((ch = fgetc(fp)) != '\n' && ch != EOF) {
            }
        }

        key = trim_whitespace(line);
        if (*key == '\0') {
            if (has_content) {
                break;
            }
            continue;
        }
        has_content = 1;

        colon = strchr(key, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        key = trim_whitespace(key);
        value = trim_whitespace(colon + 1);

        if (strcmp(key, "vendor_id") == 0) {
            if (*value == '\0') {
                goto invalid_cpuinfo;
            }
            safe_copy(vendor_id, sizeof(vendor_id), value);
        } else if (strcmp(key, "cpu family") == 0) {
            if (parse_uint_value(value, &family) != 0) {
                goto invalid_cpuinfo;
            }
            has_family = 1;
        } else if (strcmp(key, "model") == 0) {
            if (parse_uint_value(value, &model) != 0) {
                goto invalid_cpuinfo;
            }
            has_model = 1;
        } else if (strcmp(key, "stepping") == 0) {
            if (parse_uint_value(value, &stepping) != 0) {
                goto invalid_cpuinfo;
            }
            has_stepping = 1;
        }
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        return -1;
    }
    fclose(fp);

    if (vendor_id[0] == '\0' || !has_family || !has_model || !has_stepping) {
        fprintf(stderr, "Warning: required CPU identity fields missing in %s\n",
                path);
        return -1;
    }

    safe_copy(info->cpu_vendor_id, sizeof(info->cpu_vendor_id), vendor_id);
    info->cpu_family = family;
    info->cpu_model = model;
    info->cpu_stepping = stepping;
    info->has_cpu_identity = 1;
    return 0;

invalid_cpuinfo:
    fclose(fp);
    fprintf(stderr, "Warning: invalid CPU identity field in %s\n", path);
    return -1;
}

static int read_uint_file(const char *path, unsigned int *value)
{
    FILE *fp;
    char line[128];
    int status;

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    status = read_text_line(fp, line, sizeof(line));
    if (fclose(fp) != 0) {
        return -1;
    }
    if (status != 0 || parse_uint_value(line, value) != 0) {
        return -1;
    }

    return 0;
}

static int compare_topology_entries(const void *left, const void *right)
{
    const CpuTopologyEntry *a = (const CpuTopologyEntry *)left;
    const CpuTopologyEntry *b = (const CpuTopologyEntry *)right;

    if (a->package_id < b->package_id) {
        return -1;
    }
    if (a->package_id > b->package_id) {
        return 1;
    }
    if (a->core_id < b->core_id) {
        return -1;
    }
    if (a->core_id > b->core_id) {
        return 1;
    }
    return 0;
}

static int append_topology_entry(CpuTopologyEntry **entries,
                                 size_t *count,
                                 size_t *capacity,
                                 unsigned int package_id,
                                 unsigned int core_id)
{
    CpuTopologyEntry *new_entries;
    size_t new_capacity;

    if (*count == *capacity) {
        new_capacity = (*capacity == 0) ? 16 : *capacity * 2;
        if (new_capacity < *capacity ||
            new_capacity > HARDWARE_MAX_ONLINE_CPUS ||
            new_capacity > SIZE_MAX / sizeof(**entries)) {
            return -1;
        }

        new_entries = realloc(*entries, new_capacity * sizeof(**entries));
        if (new_entries == NULL) {
            return -1;
        }
        *entries = new_entries;
        *capacity = new_capacity;
    }

    (*entries)[*count].package_id = package_id;
    (*entries)[*count].core_id = core_id;
    (*count)++;
    return 0;
}

static int read_cpu_topology_entry(const char *root,
                                   unsigned int cpu_id,
                                   unsigned int *package_id,
                                   unsigned int *core_id)
{
    char path[HARDWARE_PATH_MAX];
    int length;

    length = snprintf(path, sizeof(path),
                      "%s/cpu%u/topology/physical_package_id",
                      root, cpu_id);
    if (length < 0 || (size_t)length >= sizeof(path) ||
        read_uint_file(path, package_id) != 0) {
        return -1;
    }

    length = snprintf(path, sizeof(path), "%s/cpu%u/topology/core_id",
                      root, cpu_id);
    if (length < 0 || (size_t)length >= sizeof(path) ||
        read_uint_file(path, core_id) != 0) {
        return -1;
    }

    return 0;
}

static int parse_cpu_id_list(const char *root,
                             const char *list,
                             CpuTopologyEntry **entries,
                             size_t *entry_count)
{
    const char *p = list;
    size_t capacity = 0;
    size_t online_count = 0;
    CpuTopologyEntry *collected = NULL;

    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    if (*p == '\0') {
        return -1;
    }

    while (*p != '\0') {
        unsigned int first;
        unsigned int last;
        unsigned int cpu_id;

        if (parse_uint_token(&p, &first) != 0) {
            goto failure;
        }
        last = first;

        if (*p == '-') {
            p++;
            if (parse_uint_token(&p, &last) != 0) {
                goto failure;
            }
            if (last < first) {
                goto failure;
            }
        }

        if ((unsigned long long)last - first + 1ULL >
            HARDWARE_MAX_ONLINE_CPUS - online_count) {
            goto failure;
        }

        cpu_id = first;
        for (;;) {
            unsigned int package_id;
            unsigned int core_id;

            if (read_cpu_topology_entry(root, cpu_id,
                                        &package_id, &core_id) != 0 ||
                append_topology_entry(&collected, &online_count, &capacity,
                                      package_id, core_id) != 0) {
                goto failure;
            }

            if (cpu_id == last) {
                break;
            }
            cpu_id++;
        }

        while (*p != '\0' && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (*p != ',') {
            goto failure;
        }
        p++;
        while (*p != '\0' && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            goto failure;
        }
    }

    if (online_count == 0) {
        goto failure;
    }

    *entries = collected;
    *entry_count = online_count;
    return 0;

failure:
    free(collected);
    return -1;
}

int hardware_monitor_parse_topology(const char *cpu_sysfs_root,
                                    HardwareInfo *info)
{
    char online_path[HARDWARE_PATH_MAX];
    char online_list[HARDWARE_LINE_MAX];
    CpuTopologyEntry *entries = NULL;
    size_t entry_count = 0;
    int length;
    int status = -1;
    FILE *fp;

    if (cpu_sysfs_root == NULL || info == NULL) {
        return -1;
    }

    hardware_topology_init(info);

    length = snprintf(online_path, sizeof(online_path), "%s/online",
                      cpu_sysfs_root);
    if (length < 0 || (size_t)length >= sizeof(online_path)) {
        return -1;
    }

    fp = fopen(online_path, "r");
    if (fp == NULL) {
        return -1;
    }
    status = read_text_line(fp, online_list, sizeof(online_list));
    if (fclose(fp) != 0) {
        return -1;
    }
    if (status != 0) {
        return -1;
    }

    if (parse_cpu_id_list(cpu_sysfs_root, online_list,
                          &entries, &entry_count) != 0) {
        return -1;
    }

    qsort(entries, entry_count, sizeof(*entries), compare_topology_entries);
    info->reported_cpu_core_count = 0;
    info->reported_cpu_package_count = 0;

    for (size_t i = 0; i < entry_count; i++) {
        if (i == 0 || entries[i].package_id != entries[i - 1].package_id) {
            info->reported_cpu_package_count++;
        }
        if (i == 0 ||
            entries[i].package_id != entries[i - 1].package_id ||
            entries[i].core_id != entries[i - 1].core_id) {
            info->reported_cpu_core_count++;
        }
    }

    info->has_cpu_topology = 1;
    status = 0;
    free(entries);
    return status;
}

static int read_optional_dmi_value(const char *path,
                                   char *value,
                                   size_t value_size)
{
    FILE *fp;
    char line[HARDWARE_INFO_FIELD_MAX];
    int read_status;

    safe_copy(value, value_size, UNAVAILABLE_VALUE);

    fp = fopen(path, "r");
    if (fp == NULL) {
        if (errno != ENOENT) {
            fprintf(stderr, "Warning: could not open %s: %s\n",
                    path, strerror(errno));
            return -1;
        }
        return 0;
    }

    read_status = read_text_line(fp, line, sizeof(line));
    if (fclose(fp) != 0) {
        fprintf(stderr, "Warning: error closing %s: %s\n",
                path, strerror(errno));
        return -1;
    }
    if (read_status != 0) {
        fprintf(stderr, "Warning: invalid or unreadable DMI value in %s\n", path);
        return -1;
    }

    {
        char *trimmed = trim_whitespace(line);
        if (*trimmed != '\0') {
            safe_copy(value, value_size, trimmed);
        }
    }

    return 0;
}

int hardware_monitor_read_dmi(const char *dmi_id_root, HardwareInfo *info)
{
    char path[HARDWARE_PATH_MAX];
    int length;
    int status = 0;

    if (dmi_id_root == NULL || info == NULL) {
        return -1;
    }

    length = snprintf(path, sizeof(path), "%s/sys_vendor", dmi_id_root);
    if (length < 0 || (size_t)length >= sizeof(path)) {
        return -1;
    }
    if (read_optional_dmi_value(path, info->system_vendor,
                                sizeof(info->system_vendor)) != 0) {
        status = -1;
    }

    length = snprintf(path, sizeof(path), "%s/product_name", dmi_id_root);
    if (length < 0 || (size_t)length >= sizeof(path)) {
        safe_copy(info->product_name, sizeof(info->product_name),
                  UNAVAILABLE_VALUE);
        return -1;
    }
    if (read_optional_dmi_value(path, info->product_name,
                                sizeof(info->product_name)) != 0) {
        status = -1;
    }

    return status;
}

int hardware_monitor_collect(HardwareInfo *info)
{
    int status;

    if (info == NULL) {
        return -1;
    }

    hardware_info_init(info);
    status = hardware_monitor_parse_cpuinfo_file(PROC_CPUINFO_PATH, info);

    /* Topology and DMI are optional in virtualized and restricted environments. */
    (void)hardware_monitor_parse_topology(SYS_CPU_ROOT, info);
    (void)hardware_monitor_read_dmi(SYS_DMI_ID_ROOT, info);

    return status;
}

int hardware_monitor_print(const HardwareInfo *info)
{
    char family[32] = UNAVAILABLE_VALUE;
    char model[32] = UNAVAILABLE_VALUE;
    char stepping[32] = UNAVAILABLE_VALUE;

    if (info == NULL) {
        return -1;
    }

    if (info->has_cpu_identity) {
        snprintf(family, sizeof(family), "%u", info->cpu_family);
        snprintf(model, sizeof(model), "%u", info->cpu_model);
        snprintf(stepping, sizeof(stepping), "%u", info->cpu_stepping);
    }

    if (printf("\nHardware Information:\n"
               "  CPU Vendor ID       : %s\n"
               "  CPU Family          : %s\n"
               "  CPU Model           : %s\n"
               "  CPU Stepping        : %s\n",
               info->cpu_vendor_id, family, model, stepping) < 0) {
        return -1;
    }

    if (info->has_cpu_topology) {
        if (printf("  CPU Packages        : %u (kernel-reported)\n"
                   "  CPU Cores           : %u (kernel-reported)\n",
                   info->reported_cpu_package_count,
                   info->reported_cpu_core_count) < 0) {
            return -1;
        }
    } else if (printf("  CPU Packages        : %s\n"
                      "  CPU Cores           : %s\n",
                      UNAVAILABLE_VALUE, UNAVAILABLE_VALUE) < 0) {
        return -1;
    }

    if (printf("  System Vendor       : %s\n"
               "  Product Name        : %s\n",
               info->system_vendor, info->product_name) < 0) {
        return -1;
    }

    return 0;
}
