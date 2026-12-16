#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "uptime_monitor.h"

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
    UptimeInfo info;

    uptime_info_init(NULL);
    TEST_CHECK(uptime_monitor_parse_uptime_file(NULL, &info) == -1);
    TEST_CHECK(uptime_monitor_parse_uptime_file("/proc/uptime", NULL) == -1);
    TEST_CHECK(uptime_monitor_parse_uptime_file(NULL, NULL) == -1);
    TEST_CHECK(uptime_monitor_collect(NULL) == -1);
    TEST_CHECK(uptime_monitor_print(NULL) == -1);

    TEST_CHECK(uptime_monitor_parse_uptime_file("build/nonexistent_uptime.tmp", &info) == -1);
    TEST_CHECK(info.valid == 0);
    TEST_CHECK(uptime_monitor_print(&info) == 0);
}

static void test_empty_files(void)
{
    UptimeInfo info;
    const char *path = "build/test_uptime_empty.tmp";

    /* 0-byte empty file */
    {
        FILE *fp = fopen(path, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fclose(fp) == 0);
    }
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    /* Whitespace / newline only */
    write_fixture(path, "   \n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == -1);
    TEST_CHECK(info.valid == 0);

    TEST_CHECK(remove(path) == 0);
}

static void test_valid_conversions(void)
{
    UptimeInfo info;
    const char *path = "build/test_uptime_valid.tmp";

    /* Fractional seconds below 1 second */
    write_fixture(path, "0.75 0.50\n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(fabs(info.uptime_seconds - 0.75) < 1e-9);
    TEST_CHECK(info.days == 0ULL);
    TEST_CHECK(info.hours == 0U);
    TEST_CHECK(info.minutes == 0U);
    TEST_CHECK(info.seconds == 0U);

    /* Below one minute */
    write_fixture(path, "45.89 12.34\n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(fabs(info.uptime_seconds - 45.89) < 1e-9);
    TEST_CHECK(info.days == 0ULL);
    TEST_CHECK(info.hours == 0U);
    TEST_CHECK(info.minutes == 0U);
    TEST_CHECK(info.seconds == 45U);

    /* Above one hour: 3661.42 s = 0d 1h 1m 1s */
    write_fixture(path, "3661.42 100.00\n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.days == 0ULL);
    TEST_CHECK(info.hours == 1U);
    TEST_CHECK(info.minutes == 1U);
    TEST_CHECK(info.seconds == 1U);

    /* Above one day: 90061.99 s = 1d 1h 1m 1s */
    write_fixture(path, "90061.99 5000.00\n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.days == 1ULL);
    TEST_CHECK(info.hours == 1U);
    TEST_CHECK(info.minutes == 1U);
    TEST_CHECK(info.seconds == 1U);
    TEST_CHECK(uptime_monitor_print(&info) == 0);

    /* Large uptime (> 32-bit seconds): 10000000000.0 s = 115740d 17h 46m 40s */
    write_fixture(path, "10000000000.0 10.0\n");
    TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(info.days == 115740ULL);
    TEST_CHECK(info.hours == 17U);
    TEST_CHECK(info.minutes == 46U);
    TEST_CHECK(info.seconds == 40U);

    TEST_CHECK(remove(path) == 0);
}

static void test_invalid_inputs(void)
{
    UptimeInfo info;
    const char *path = "build/test_uptime_invalid.tmp";
    const char *bad_inputs[] = {
        "\n",
        "abc 123.4\n",
        "-10.5 100.0\n",
        "-0.0 100.0\n",
        "+10.5 100.0\n",
        "nan 10.0\n",
        "NaN 10.0\n",
        "inf 10.0\n",
        "infinity 10.0\n",
        "0x1.fp3 10.0\n",
        "12.3abc 10.0\n",
        "1e400 10.0\n",
        "1e-400 10.0\n",
        "18446744073709551616.0 10.0\n"
    };

    for (size_t i = 0; i < sizeof(bad_inputs) / sizeof(bad_inputs[0]); i++) {
        write_fixture(path, bad_inputs[i]);
        TEST_CHECK(uptime_monitor_parse_uptime_file(path, &info) == -1);
        TEST_CHECK(info.valid == 0);
    }

    TEST_CHECK(remove(path) == 0);
}

static void test_live_uptime_collect(void)
{
    UptimeInfo info;

    TEST_CHECK(uptime_monitor_collect(&info) == 0);
    TEST_CHECK(info.valid == 1);
    TEST_CHECK(isfinite(info.uptime_seconds));
    TEST_CHECK(info.uptime_seconds >= 0.0);
    TEST_CHECK(info.hours < 24U);
    TEST_CHECK(info.minutes < 60U);
    TEST_CHECK(info.seconds < 60U);
}

int main(void)
{
    test_null_and_missing_files();
    test_empty_files();
    test_valid_conversions();
    test_invalid_inputs();
    test_live_uptime_collect();

    puts("All uptime_monitor unit tests passed.");
    return 0;
}
