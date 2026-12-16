#define _POSIX_C_SOURCE 200809L

#include "cpu_monitor.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PROC_CPUINFO_PATH "/proc/cpuinfo"
#define PROC_STAT_PATH "/proc/stat"
#define CPU_LINE_MAX 1024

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

/* Parses an unsigned long long token, rejecting signs, empty strings, and overflow. */
static int parse_ull_token(const char **cursor, unsigned long long *out)
{
    const char *p = *cursor;
    char *endptr = NULL;
    unsigned long long val;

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

    if (*endptr != '\0' && !isspace((unsigned char)*endptr)) {
        return -1;
    }

    *out = val;
    *cursor = endptr;
    return 0;
}

/* Parses the aggregate "cpu ..." line from /proc/stat into sample. */
static int parse_proc_stat_cpu_line(const char *line, CpuSample *sample)
{
    const char *p = line + 3;
    unsigned long long fields[8] = {0};
    int count = 0;

    for (int i = 0; i < 8; i++) {
        const char *lookahead = p;

        while (*lookahead != '\0' && isspace((unsigned char)*lookahead)) {
            lookahead++;
        }

        if (*lookahead == '\0') {
            break;
        }

        if (parse_ull_token(&p, &fields[i]) != 0) {
            return -1;
        }
        count++;
    }

    /* /proc/stat always provides at least user, nice, system, and idle. */
    if (count < 4) {
        return -1;
    }

    sample->user = fields[0];
    sample->nice = fields[1];
    sample->system = fields[2];
    sample->idle = fields[3];
    sample->iowait = fields[4];
    sample->irq = fields[5];
    sample->softirq = fields[6];
    sample->steal = fields[7];
    sample->valid = 1;

    return 0;
}

static void sleep_ms(unsigned int milliseconds)
{
    struct timespec req;

    req.tv_sec = (time_t)(milliseconds / 1000U);
    req.tv_nsec = (long)((milliseconds % 1000U) * 1000000UL);

    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
    }
}

void cpu_info_init(CpuInfo *info)
{
    if (info == NULL) {
        return;
    }

    memset(info, 0, sizeof(*info));
    safe_copy(info->model_name, sizeof(info->model_name), "Unknown");
}

int cpu_monitor_parse_cpuinfo_file(const char *path, CpuInfo *info)
{
    FILE *fp;
    char line[CPU_LINE_MAX];
    char fallback_model[CPU_MODEL_NAME_MAX] = "";
    int has_model_name = 0;
    int cpu_count = 0;

    if (path == NULL || info == NULL) {
        return -1;
    }

    safe_copy(info->model_name, sizeof(info->model_name), "Unknown");
    info->logical_cpus = 0;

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

        discard_line_remainder(fp, line);

        colon = strchr(line, ':');
        if (colon == NULL) {
            continue;
        }

        *colon = '\0';
        key = trim_whitespace(line);
        value = trim_whitespace(colon + 1);

        if (strcmp(key, "processor") == 0) {
            cpu_count++;
        } else if (!has_model_name && strcmp(key, "model name") == 0 && value[0] != '\0') {
            safe_copy(info->model_name, sizeof(info->model_name), value);
            has_model_name = 1;
        } else if (fallback_model[0] == '\0' && value[0] != '\0' &&
                   (strcmp(key, "Model") == 0 ||
                    strcmp(key, "Hardware") == 0 ||
                    strcmp(key, "Processor") == 0)) {
            safe_copy(fallback_model, sizeof(fallback_model), value);
        }
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        return -1;
    }

    fclose(fp);

    if (!has_model_name && fallback_model[0] != '\0') {
        safe_copy(info->model_name, sizeof(info->model_name), fallback_model);
    }

    info->logical_cpus = cpu_count;
    return 0;
}

int cpu_monitor_read_stat_file(const char *path, CpuSample *sample)
{
    FILE *fp;
    char line[CPU_LINE_MAX];
    int found = 0;

    if (path == NULL || sample == NULL) {
        return -1;
    }

    memset(sample, 0, sizeof(*sample));

    fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Warning: could not open %s: %s\n",
                path, strerror(errno));
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        discard_line_remainder(fp, line);

        if (strncmp(line, "cpu", 3) == 0 && isspace((unsigned char)line[3])) {
            if (parse_proc_stat_cpu_line(line, sample) != 0) {
                fprintf(stderr, "Warning: invalid aggregate cpu line in %s\n", path);
                fclose(fp);
                memset(sample, 0, sizeof(*sample));
                return -1;
            }
            found = 1;
            break;
        }
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        memset(sample, 0, sizeof(*sample));
        return -1;
    }

    fclose(fp);

    if (!found) {
        fprintf(stderr, "Warning: aggregate cpu line not found in %s\n", path);
        return -1;
    }

    return 0;
}

int cpu_monitor_compute_usage(const CpuSample *prev,
                              const CpuSample *curr,
                              double *utilization_percent,
                              double *idle_percent)
{
    unsigned long long prev_idle;
    unsigned long long curr_idle;
    unsigned long long prev_active;
    unsigned long long curr_active;
    unsigned long long delta_idle;
    unsigned long long delta_active;
    unsigned long long delta_total;

    if (prev == NULL || curr == NULL ||
        utilization_percent == NULL || idle_percent == NULL) {
        return -1;
    }

    if (!prev->valid || !curr->valid) {
        return -1;
    }

    prev_idle = prev->idle + prev->iowait;
    curr_idle = curr->idle + curr->iowait;

    prev_active = prev->user + prev->nice + prev->system +
                  prev->irq + prev->softirq + prev->steal;
    curr_active = curr->user + curr->nice + curr->system +
                  curr->irq + curr->softirq + curr->steal;

    if (curr_idle < prev_idle || curr_active < prev_active) {
        return -1;
    }

    delta_idle = curr_idle - prev_idle;
    delta_active = curr_active - prev_active;
    delta_total = delta_idle + delta_active;

    if (delta_total == 0) {
        return -1;
    }

    *idle_percent = ((double)delta_idle / (double)delta_total) * 100.0;
    *utilization_percent = ((double)delta_active / (double)delta_total) * 100.0;

    return 0;
}

int cpu_monitor_sample(CpuInfo *info)
{
    CpuSample new_sample;
    double util = 0.0;
    double idle = 0.0;

    if (info == NULL) {
        return -1;
    }

    if (cpu_monitor_read_stat_file(PROC_STAT_PATH, &new_sample) != 0) {
        info->has_utilization = 0;
        info->utilization_percent = 0.0;
        info->idle_percent = 0.0;
        return -1;
    }

    if (!info->curr_sample.valid) {
        /* First valid reading establishes the baseline without computing usage. */
        info->curr_sample = new_sample;
        info->has_utilization = 0;
        info->utilization_percent = 0.0;
        info->idle_percent = 0.0;
        return 0;
    }

    info->prev_sample = info->curr_sample;
    info->curr_sample = new_sample;

    if (cpu_monitor_compute_usage(&info->prev_sample, &info->curr_sample,
                                  &util, &idle) == 0) {
        info->utilization_percent = util;
        info->idle_percent = idle;
        info->has_utilization = 1;
    } else {
        info->utilization_percent = 0.0;
        info->idle_percent = 0.0;
        info->has_utilization = 0;
    }

    return 0;
}

int cpu_monitor_collect(CpuInfo *info, unsigned int sample_interval_ms)
{
    int status = 0;

    if (info == NULL) {
        return -1;
    }

    cpu_info_init(info);

    if (cpu_monitor_parse_cpuinfo_file(PROC_CPUINFO_PATH, info) != 0) {
        status = -1;
    }

    if (cpu_monitor_sample(info) != 0) {
        status = -1;
    } else if (sample_interval_ms > 0) {
        sleep_ms(sample_interval_ms);
        if (cpu_monitor_sample(info) != 0) {
            status = -1;
        }
    }

    return status;
}

int cpu_monitor_print(const CpuInfo *info)
{
    if (info == NULL) {
        return -1;
    }

    if (printf("\nCPU Information:\n"
               "  Model Name    : %s\n"
               "  Logical CPUs  : %d\n",
               info->model_name,
               info->logical_cpus) < 0) {
        return -1;
    }

    if (info->has_utilization) {
        if (printf("  Utilization   : %.1f%%\n"
                   "  Idle          : %.1f%%\n",
                   info->utilization_percent,
                   info->idle_percent) < 0) {
            return -1;
        }
    } else {
        if (printf("  Utilization   : N/A (baseline sample only)\n"
                   "  Idle          : N/A (baseline sample only)\n") < 0) {
            return -1;
        }
    }

    return 0;
}
