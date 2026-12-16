#ifndef CPU_MONITOR_H
#define CPU_MONITOR_H

/* Maximum buffer size for the CPU model name (255 characters plus NUL). */
#define CPU_MODEL_NAME_MAX 256

/* Aggregate CPU time counters read from the "cpu" line in /proc/stat. */
typedef struct {
    unsigned long long user;
    unsigned long long nice;
    unsigned long long system;
    unsigned long long idle;
    unsigned long long iowait;
    unsigned long long irq;
    unsigned long long softirq;
    unsigned long long steal;
    int valid;
} CpuSample;

/* Holds static CPU metadata and real-time sampling state. */
typedef struct {
    char model_name[CPU_MODEL_NAME_MAX];
    int logical_cpus;
    double utilization_percent;
    double idle_percent;
    int has_utilization;
    CpuSample prev_sample;
    CpuSample curr_sample;
} CpuInfo;

/* Initializes a CpuInfo structure to safe defaults ("Unknown", 0, invalid). */
void cpu_info_init(CpuInfo *info);

/*
 * Parses CPU model name and logical CPU count from the given cpuinfo file path.
 * Returns 0 on success, or -1 if arguments are NULL or the file cannot be read.
 */
int cpu_monitor_parse_cpuinfo_file(const char *path, CpuInfo *info);

/*
 * Reads aggregate CPU counters from the given /proc/stat-format file path.
 * On failure, sample->valid is set to 0 and -1 is returned.
 */
int cpu_monitor_read_stat_file(const char *path, CpuSample *sample);

/*
 * Computes CPU utilization and idle percentages from two consecutive samples.
 * Rejects NULL pointers, invalid samples, counter regressions, and zero deltas.
 * Returns 0 on success, or -1 if percentages cannot be computed safely.
 */
int cpu_monitor_compute_usage(const CpuSample *prev,
                              const CpuSample *curr,
                              double *utilization_percent,
                              double *idle_percent);

/*
 * Takes a new /proc/stat sample and updates info's sampling state.
 * On the first call (no prior valid sample), stores the baseline sample with
 * has_utilization = 0. On subsequent calls, computes utilization and idle %.
 * Returns 0 if the sample was read, or -1 on error.
 */
int cpu_monitor_sample(CpuInfo *info);

/*
 * Collects CPU metadata and samples CPU counters. If sample_interval_ms > 0,
 * takes two readings separated by sample_interval_ms to compute utilization.
 * Returns 0 on success, or -1 if info is NULL or any required read fails.
 */
int cpu_monitor_collect(CpuInfo *info, unsigned int sample_interval_ms);

/*
 * Prints CPU information and utilization to standard output.
 * Returns 0 on success, or -1 if info is NULL or writing fails.
 */
int cpu_monitor_print(const CpuInfo *info);

#endif
