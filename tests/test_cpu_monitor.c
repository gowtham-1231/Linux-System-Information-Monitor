#define _POSIX_C_SOURCE 200809L

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cpu_monitor.h"

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "Assertion failed at %s:%d: %s\n",               \
                    __FILE__, __LINE__, #cond);                              \
            exit(EXIT_FAILURE);                                              \
        }                                                                    \
    } while (0)

static void write_fixture(const char *path, const char *content)
{
    FILE *fp = fopen(path, "w");
    TEST_CHECK(fp != NULL);
    TEST_CHECK(fputs(content, fp) != EOF);
    TEST_CHECK(fclose(fp) == 0);
}

static void sleep_short_ms(unsigned int ms)
{
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000U);
    req.tv_nsec = (long)((ms % 1000U) * 1000000UL);
    nanosleep(&req, NULL);
}

static void test_null_and_missing_files(void)
{
    CpuInfo info;
    CpuSample sample;
    double util = 0.0;
    double idle = 0.0;

    cpu_info_init(NULL);
    TEST_CHECK(cpu_monitor_parse_cpuinfo_file(NULL, &info) == -1);
    TEST_CHECK(cpu_monitor_parse_cpuinfo_file("/proc/cpuinfo", NULL) == -1);
    TEST_CHECK(cpu_monitor_read_stat_file(NULL, &sample) == -1);
    TEST_CHECK(cpu_monitor_read_stat_file("/proc/stat", NULL) == -1);
    TEST_CHECK(cpu_monitor_compute_usage(NULL, &sample, &util, &idle) == -1);
    TEST_CHECK(cpu_monitor_compute_usage(&sample, NULL, &util, &idle) == -1);
    TEST_CHECK(cpu_monitor_compute_usage(&sample, &sample, NULL, &idle) == -1);
    TEST_CHECK(cpu_monitor_compute_usage(&sample, &sample, &util, NULL) == -1);
    TEST_CHECK(cpu_monitor_sample(NULL) == -1);
    TEST_CHECK(cpu_monitor_collect(NULL, 0) == -1);
    TEST_CHECK(cpu_monitor_print(NULL) == -1);

    TEST_CHECK(cpu_monitor_parse_cpuinfo_file("build/nonexistent_cpuinfo.tmp", &info) == -1);
    TEST_CHECK(strcmp(info.model_name, "Unknown") == 0);
    TEST_CHECK(info.logical_cpus == 0);

    TEST_CHECK(cpu_monitor_read_stat_file("build/nonexistent_stat.tmp", &sample) == -1);
    TEST_CHECK(sample.valid == 0);
}

static void test_cpuinfo_parsing(void)
{
    CpuInfo info;
    char long_flags[1201];
    const char *path1 = "build/test_cpuinfo_1.tmp";
    const char *path2 = "build/test_cpuinfo_2.tmp";

    memset(long_flags, 'f', 1200);
    long_flags[1200] = '\0';

    {
        FILE *fp = fopen(path1, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fprintf(fp,
                           "processor\t: 0\n"
                           "model name\t: Test CPU X100\n"
                           "flags\t\t: %s\n"
                           "\n"
                           "processor\t: 1\n"
                           "model name\t: Test CPU X100\n",
                           long_flags) > 0);
        TEST_CHECK(fclose(fp) == 0);
    }

    TEST_CHECK(cpu_monitor_parse_cpuinfo_file(path1, &info) == 0);
    TEST_CHECK(strcmp(info.model_name, "Test CPU X100") == 0);
    TEST_CHECK(info.logical_cpus == 2);
    TEST_CHECK(remove(path1) == 0);

    /* Fallback key ("Hardware") and oversized model truncation check. */
    memset(long_flags, 'M', 300);
    long_flags[300] = '\0';
    {
        FILE *fp = fopen(path2, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fprintf(fp,
                           "processor\t: 0\n"
                           "Hardware\t: %s\n",
                           long_flags) > 0);
        TEST_CHECK(fclose(fp) == 0);
    }

    TEST_CHECK(cpu_monitor_parse_cpuinfo_file(path2, &info) == 0);
    TEST_CHECK(info.logical_cpus == 1);
    TEST_CHECK(strlen(info.model_name) == CPU_MODEL_NAME_MAX - 1);
    TEST_CHECK(info.model_name[CPU_MODEL_NAME_MAX - 1] == '\0');
    TEST_CHECK(remove(path2) == 0);
}

static void test_stat_parsing_and_invalid_inputs(void)
{
    CpuSample sample;
    const char *path = "build/test_stat.tmp";

    /* Valid 8-counter aggregate cpu line. */
    write_fixture(path, "cpu  100 20 30 800 50 5 10 5 0 0\ncpu0 50 10 15 400\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == 0);
    TEST_CHECK(sample.valid == 1);
    TEST_CHECK(sample.user == 100ULL);
    TEST_CHECK(sample.nice == 20ULL);
    TEST_CHECK(sample.system == 30ULL);
    TEST_CHECK(sample.idle == 800ULL);
    TEST_CHECK(sample.iowait == 50ULL);
    TEST_CHECK(sample.irq == 5ULL);
    TEST_CHECK(sample.softirq == 10ULL);
    TEST_CHECK(sample.steal == 5ULL);

    /* Valid minimal 4-counter aggregate cpu line. */
    write_fixture(path, "cpu  10 0 5 85\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == 0);
    TEST_CHECK(sample.valid == 1);
    TEST_CHECK(sample.user == 10ULL);
    TEST_CHECK(sample.idle == 85ULL);
    TEST_CHECK(sample.iowait == 0ULL);

    /* Negative counter must be rejected. */
    write_fixture(path, "cpu  -1 0 5 85\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == -1);
    TEST_CHECK(sample.valid == 0);

    /* Non-numeric token must be rejected. */
    write_fixture(path, "cpu  10 abc 5 85\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == -1);
    TEST_CHECK(sample.valid == 0);

    /* Fewer than 4 counters must be rejected. */
    write_fixture(path, "cpu  10 20 30\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == -1);
    TEST_CHECK(sample.valid == 0);

    /* Missing aggregate cpu line (only per-core cpu0) must be rejected. */
    write_fixture(path, "cpu0 10 20 30 40\n");
    TEST_CHECK(cpu_monitor_read_stat_file(path, &sample) == -1);
    TEST_CHECK(sample.valid == 0);

    TEST_CHECK(remove(path) == 0);
}

static void test_compute_usage_math_and_edge_cases(void)
{
    CpuSample prev = {0};
    CpuSample curr = {0};
    double util = 0.0;
    double idle = 0.0;

    /* Invalid sample flags must be rejected. */
    TEST_CHECK(cpu_monitor_compute_usage(&prev, &curr, &util, &idle) == -1);

    /* Zero delta (curr == prev) must avoid division by zero and return -1. */
    prev.user = 100;
    prev.system = 50;
    prev.idle = 850;
    prev.valid = 1;
    curr = prev;
    TEST_CHECK(cpu_monitor_compute_usage(&prev, &curr, &util, &idle) == -1);

    /* Counter regression must be rejected. */
    curr.idle = 849;
    TEST_CHECK(cpu_monitor_compute_usage(&prev, &curr, &util, &idle) == -1);

    /* Exact arithmetic verification: delta_active = 50, delta_idle = 150, total = 200. */
    curr.user = 125;
    curr.system = 75;
    curr.idle = 1000;
    TEST_CHECK(cpu_monitor_compute_usage(&prev, &curr, &util, &idle) == 0);
    TEST_CHECK(fabs(util - 25.0) < 1e-6);
    TEST_CHECK(fabs(idle - 75.0) < 1e-6);
}

static void test_live_sampling_and_repeated_calls(void)
{
    CpuInfo info;

    /* First sample only (interval = 0): baseline established, no utilization yet. */
    TEST_CHECK(cpu_monitor_collect(&info, 0) == 0);
    TEST_CHECK(strcmp(info.model_name, "Unknown") != 0);
    TEST_CHECK(info.logical_cpus > 0);
    TEST_CHECK(info.curr_sample.valid == 1);
    TEST_CHECK(info.has_utilization == 0);

    /* Repeated real-time samples with short delays. */
    for (int i = 0; i < 3; i++) {
        sleep_short_ms(120U);
        TEST_CHECK(cpu_monitor_sample(&info) == 0);
        TEST_CHECK(info.prev_sample.valid == 1);
        TEST_CHECK(info.curr_sample.valid == 1);
        if (info.has_utilization) {
            TEST_CHECK(info.utilization_percent >= 0.0 && info.utilization_percent <= 100.0);
            TEST_CHECK(info.idle_percent >= 0.0 && info.idle_percent <= 100.0);
            TEST_CHECK(fabs((info.utilization_percent + info.idle_percent) - 100.0) < 1e-6);
        }
    }

    /* Convenience two-sample collection. */
    TEST_CHECK(cpu_monitor_collect(&info, 150U) == 0);
    TEST_CHECK(info.has_utilization == 1);
    TEST_CHECK(info.utilization_percent >= 0.0 && info.utilization_percent <= 100.0);
    TEST_CHECK(info.idle_percent >= 0.0 && info.idle_percent <= 100.0);
}

int main(void)
{
    test_null_and_missing_files();
    test_cpuinfo_parsing();
    test_stat_parsing_and_invalid_inputs();
    test_compute_usage_math_and_edge_cases();
    test_live_sampling_and_repeated_calls();

    puts("All cpu_monitor unit tests passed.");
    return 0;
}
