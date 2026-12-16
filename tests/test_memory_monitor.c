#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "memory_monitor.h"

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

static void test_null_and_missing_files(void)
{
    MemoryInfo info;

    memory_info_init(NULL);
    TEST_CHECK(memory_monitor_parse_meminfo_file(NULL, &info) == -1);
    TEST_CHECK(memory_monitor_parse_meminfo_file("/proc/meminfo", NULL) == -1);
    TEST_CHECK(memory_monitor_parse_meminfo_file(NULL, NULL) == -1);
    TEST_CHECK(memory_monitor_collect(NULL) == -1);
    TEST_CHECK(memory_monitor_print(NULL) == -1);

    TEST_CHECK(memory_monitor_parse_meminfo_file("build/nonexistent_meminfo.tmp", &info) == -1);
    TEST_CHECK(info.valid == 0);
    TEST_CHECK(info.total_kb == 0ULL);
    TEST_CHECK(memory_monitor_print(&info) == 0);
}

static void test_valid_meminfo_fixture_and_usage(void)
{
    MemoryInfo info;
    char long_padding[701];
    const char *path = "build/test_meminfo_valid.tmp";

    memset(long_padding, 'x', 700);
    long_padding[700] = '\0';

    {
        FILE *fp = fopen(path, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fprintf(fp,
                           "MemTotal:        8388608 kB\n"
                           "MemFree:         4194304 kB\n"
                           "MemAvailable:    6291456 kB\n"
                           "Buffers:            1024 kB\n"
                           "IgnoredLongLine: %s\n"
                           "Cached:           204800 kB\n",
                           long_padding) > 0);
        TEST_CHECK(fclose(fp) == 0);
    }

    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.has_total == 1);
    TEST_CHECK(info.has_available == 1);
    TEST_CHECK(info.has_free == 1);
    TEST_CHECK(info.total_kb == 8388608ULL);
    TEST_CHECK(info.available_kb == 6291456ULL);
    TEST_CHECK(info.free_kb == 4194304ULL);
    TEST_CHECK(info.used_kb == 2097152ULL);
    TEST_CHECK(fabs(info.usage_percent - 25.0) < 1e-6);
    TEST_CHECK(memory_monitor_print(&info) == 0);
    TEST_CHECK(remove(path) == 0);
}

static void test_missing_required_fields(void)
{
    MemoryInfo info;
    const char *path = "build/test_meminfo_missing.tmp";

    /* Missing MemAvailable */
    write_fixture(path, "MemTotal: 1024 kB\nMemFree: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Missing MemFree */
    write_fixture(path, "MemTotal: 1024 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Missing MemTotal */
    write_fixture(path, "MemFree: 512 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    TEST_CHECK(remove(path) == 0);
}

static void test_malformed_and_invalid_values(void)
{
    MemoryInfo info;
    const char *path = "build/test_meminfo_bad.tmp";

    /* Negative value */
    write_fixture(path, "MemTotal: -1024 kB\nMemFree: 512 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Non-numeric value */
    write_fixture(path, "MemTotal: 1024 kB\nMemFree: abc kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Trailing non-space after digits */
    write_fixture(path, "MemTotal: 1024abc kB\nMemFree: 512 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Unexpected unit */
    write_fixture(path, "MemTotal: 1024 GB\nMemFree: 512 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Unsigned long long overflow */
    write_fixture(path,
                  "MemTotal: 99999999999999999999999999999 kB\n"
                  "MemFree: 512 kB\nMemAvailable: 512 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Zero MemTotal (division-by-zero guard) */
    write_fixture(path, "MemTotal: 0 kB\nMemFree: 0 kB\nMemAvailable: 0 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* MemAvailable > MemTotal (underflow guard) */
    write_fixture(path, "MemTotal: 1024 kB\nMemFree: 512 kB\nMemAvailable: 2048 kB\n");
    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    TEST_CHECK(remove(path) == 0);
}

static void test_large_values_and_conversion(void)
{
    MemoryInfo info;
    const char *path = "build/test_meminfo_large.tmp";

    /* 16 TiB in KiB (17179869184 kB, exceeds 32-bit UINT_MAX). */
    write_fixture(path,
                  "MemTotal:     17179869184 kB\n"
                  "MemFree:       4294967296 kB\n"
                  "MemAvailable: 12884901888 kB\n");

    TEST_CHECK(memory_monitor_parse_meminfo_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.total_kb == 17179869184ULL);
    TEST_CHECK(info.available_kb == 12884901888ULL);
    TEST_CHECK(info.used_kb == 4294967296ULL);
    TEST_CHECK(fabs(info.usage_percent - 25.0) < 1e-6);
    TEST_CHECK(memory_monitor_print(&info) == 0);
    TEST_CHECK(remove(path) == 0);
}

static void test_live_memory_collect(void)
{
    MemoryInfo info;

    TEST_CHECK(memory_monitor_collect(&info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.total_kb > 0ULL);
    TEST_CHECK(info.available_kb <= info.total_kb);
    TEST_CHECK(info.used_kb == info.total_kb - info.available_kb);
    TEST_CHECK(info.usage_percent >= 0.0 && info.usage_percent <= 100.0);
}

int main(void)
{
    test_null_and_missing_files();
    test_valid_meminfo_fixture_and_usage();
    test_missing_required_fields();
    test_malformed_and_invalid_values();
    test_large_values_and_conversion();
    test_live_memory_collect();

    puts("All memory_monitor unit tests passed.");
    return 0;
}
