#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hardware_monitor.h"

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

static void make_directory(const char *path)
{
    TEST_CHECK(mkdir(path, 0700) == 0 || errno == EEXIST);
}

static void make_topology_cpu(const char *root,
                              unsigned int cpu_id,
                              unsigned int package_id,
                              unsigned int core_id)
{
    char path[256];
    int length;

    length = snprintf(path, sizeof(path), "%s/cpu%u", root, cpu_id);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    make_directory(path);

    length = snprintf(path, sizeof(path), "%s/cpu%u/topology", root, cpu_id);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    make_directory(path);

    length = snprintf(path, sizeof(path),
                      "%s/cpu%u/topology/physical_package_id", root, cpu_id);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    {
        char value[32];
        snprintf(value, sizeof(value), "%u\n", package_id);
        write_fixture(path, value);
    }

    length = snprintf(path, sizeof(path), "%s/cpu%u/topology/core_id",
                      root, cpu_id);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    {
        char value[32];
        snprintf(value, sizeof(value), "%u\n", core_id);
        write_fixture(path, value);
    }
}

static void remove_topology_fixture(const char *root, unsigned int cpu_count)
{
    char path[256];

    for (unsigned int cpu_id = 0; cpu_id < cpu_count; cpu_id++) {
        snprintf(path, sizeof(path),
                 "%s/cpu%u/topology/physical_package_id", root, cpu_id);
        TEST_CHECK(remove(path) == 0);
        snprintf(path, sizeof(path), "%s/cpu%u/topology/core_id",
                 root, cpu_id);
        TEST_CHECK(remove(path) == 0);
        snprintf(path, sizeof(path), "%s/cpu%u/topology", root, cpu_id);
        TEST_CHECK(rmdir(path) == 0);
        snprintf(path, sizeof(path), "%s/cpu%u", root, cpu_id);
        TEST_CHECK(rmdir(path) == 0);
    }

    snprintf(path, sizeof(path), "%s/online", root);
    TEST_CHECK(remove(path) == 0);
    TEST_CHECK(rmdir(root) == 0);
}

static void test_initialization_and_missing_arguments(void)
{
    HardwareInfo info;

    hardware_info_init(NULL);
    hardware_info_init(&info);

    TEST_CHECK(strcmp(info.cpu_vendor_id, "Unavailable") == 0);
    TEST_CHECK(info.has_cpu_identity == 0);
    TEST_CHECK(info.has_cpu_topology == 0);
    TEST_CHECK(strcmp(info.system_vendor, "Unavailable") == 0);
    TEST_CHECK(strcmp(info.product_name, "Unavailable") == 0);
    TEST_CHECK(hardware_monitor_parse_cpuinfo_file(NULL, &info) == -1);
    TEST_CHECK(hardware_monitor_parse_cpuinfo_file("/proc/cpuinfo", NULL) == -1);
    TEST_CHECK(hardware_monitor_parse_topology(NULL, &info) == -1);
    TEST_CHECK(hardware_monitor_parse_topology("/sys/devices/system/cpu", NULL) == -1);
    TEST_CHECK(hardware_monitor_read_dmi(NULL, &info) == -1);
    TEST_CHECK(hardware_monitor_read_dmi("/sys/class/dmi/id", NULL) == -1);
    TEST_CHECK(hardware_monitor_collect(NULL) == -1);
    TEST_CHECK(hardware_monitor_print(NULL) == -1);
}

static void test_cpu_identity_parsing(void)
{
    HardwareInfo info;
    const char *path = "build/test_hardware_cpuinfo.tmp";

    hardware_info_init(&info);
    write_fixture(path,
                  "processor : 0\n"
                  "vendor_id : GenuineIntel\n"
                  "cpu family : 6\n"
                  "model : 191\n"
                  "stepping : 2\n"
                  "model name : A model name already collected elsewhere\n"
                  "\n"
                  "processor : 1\n"
                  "vendor_id : IgnoredVendor\n"
                  "cpu family : 99\n");

    TEST_CHECK(hardware_monitor_parse_cpuinfo_file(path, &info) == 0);
    TEST_CHECK(info.has_cpu_identity == 1);
    TEST_CHECK(strcmp(info.cpu_vendor_id, "GenuineIntel") == 0);
    TEST_CHECK(info.cpu_family == 6U);
    TEST_CHECK(info.cpu_model == 191U);
    TEST_CHECK(info.cpu_stepping == 2U);
    TEST_CHECK(remove(path) == 0);
}

static void test_missing_and_malformed_cpu_identity(void)
{
    HardwareInfo info;
    const char *path = "build/test_hardware_cpuinfo_bad.tmp";
    const char *malformed[] = {
        "cpu family : abc\n",
        "cpu family : -1\n",
        "model : 4x\n",
        "stepping : 4294967296\n"
    };

    hardware_info_init(&info);
    write_fixture(path,
                  "vendor_id : GenuineIntel\n"
                  "cpu family : 6\n"
                  "model : 191\n");
    TEST_CHECK(hardware_monitor_parse_cpuinfo_file(path, &info) == -1);
    TEST_CHECK(info.has_cpu_identity == 0);
    TEST_CHECK(strcmp(info.cpu_vendor_id, "Unavailable") == 0);

    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); i++) {
        char fixture[512];
        int length = snprintf(fixture, sizeof(fixture),
                              "vendor_id : GenuineIntel\n"
                              "%s"
                              "model : 191\n"
                              "stepping : 2\n",
                              malformed[i]);
        TEST_CHECK(length > 0 && (size_t)length < sizeof(fixture));
        write_fixture(path, fixture);
        TEST_CHECK(hardware_monitor_parse_cpuinfo_file(path, &info) == -1);
        TEST_CHECK(info.has_cpu_identity == 0);
        TEST_CHECK(strcmp(info.cpu_vendor_id, "Unavailable") == 0);
    }

    TEST_CHECK(hardware_monitor_parse_cpuinfo_file(
                   "build/nonexistent_hardware_cpuinfo.tmp", &info) == -1);
    TEST_CHECK(info.has_cpu_identity == 0);
    TEST_CHECK(remove(path) == 0);
}

static void test_topology_counting_and_missing_information(void)
{
    HardwareInfo info;
    const char *root = "build/test_hardware_topology";
    char path[256];

    make_directory(root);
    snprintf(path, sizeof(path), "%s/online", root);
    write_fixture(path, "0-3\n");

    make_topology_cpu(root, 0, 0, 0);
    make_topology_cpu(root, 1, 0, 0);
    make_topology_cpu(root, 2, 0, 1);
    make_topology_cpu(root, 3, 1, 0);

    hardware_info_init(&info);
    TEST_CHECK(hardware_monitor_parse_topology(root, &info) == 0);
    TEST_CHECK(info.has_cpu_topology == 1);
    TEST_CHECK(info.reported_cpu_package_count == 2U);
    TEST_CHECK(info.reported_cpu_core_count == 3U);
    remove_topology_fixture(root, 4);

    make_directory(root);
    snprintf(path, sizeof(path), "%s/online", root);
    write_fixture(path, "0-1\n");
    make_topology_cpu(root, 0, 0, 0);

    hardware_info_init(&info);
    TEST_CHECK(hardware_monitor_parse_topology(root, &info) == -1);
    TEST_CHECK(info.has_cpu_topology == 0);
    TEST_CHECK(info.reported_cpu_package_count == 0U);
    TEST_CHECK(info.reported_cpu_core_count == 0U);

    snprintf(path, sizeof(path), "%s/cpu0/topology/physical_package_id", root);
    TEST_CHECK(remove(path) == 0);
    snprintf(path, sizeof(path), "%s/cpu0/topology/core_id", root);
    TEST_CHECK(remove(path) == 0);
    snprintf(path, sizeof(path), "%s/cpu0/topology", root);
    TEST_CHECK(rmdir(path) == 0);
    snprintf(path, sizeof(path), "%s/cpu0", root);
    TEST_CHECK(rmdir(path) == 0);
    snprintf(path, sizeof(path), "%s/online", root);
    TEST_CHECK(remove(path) == 0);
    TEST_CHECK(rmdir(root) == 0);

    TEST_CHECK(hardware_monitor_parse_topology(
                   "build/nonexistent_hardware_sys_cpu", &info) == -1);
    TEST_CHECK(info.has_cpu_topology == 0);
}

static void test_dmi_values_and_missing_files(void)
{
    HardwareInfo info;
    const char *root = "build/test_hardware_dmi";
    char path[256];

    make_directory(root);
    snprintf(path, sizeof(path), "%s/sys_vendor", root);
    write_fixture(path, "Example Systems Inc.\n");
    snprintf(path, sizeof(path), "%s/product_name", root);
    write_fixture(path, "Virtual Machine\n");

    hardware_info_init(&info);
    TEST_CHECK(hardware_monitor_read_dmi(root, &info) == 0);
    TEST_CHECK(strcmp(info.system_vendor, "Example Systems Inc.") == 0);
    TEST_CHECK(strcmp(info.product_name, "Virtual Machine") == 0);

    snprintf(path, sizeof(path), "%s/sys_vendor", root);
    TEST_CHECK(remove(path) == 0);
    snprintf(path, sizeof(path), "%s/product_name", root);
    TEST_CHECK(remove(path) == 0);
    TEST_CHECK(rmdir(root) == 0);

    TEST_CHECK(hardware_monitor_read_dmi(
                   "build/nonexistent_hardware_dmi", &info) == 0);
    TEST_CHECK(strcmp(info.system_vendor, "Unavailable") == 0);
    TEST_CHECK(strcmp(info.product_name, "Unavailable") == 0);
}

static void test_unreadable_dmi_files(void)
{
    HardwareInfo info;
    const char *root = "build/test_hardware_dmi_io_error";
    char path[256];

    make_directory(root);
    snprintf(path, sizeof(path), "%s/sys_vendor", root);
    make_directory(path);
    snprintf(path, sizeof(path), "%s/product_name", root);
    write_fixture(path, "Available Product\n");

    hardware_info_init(&info);
    TEST_CHECK(hardware_monitor_read_dmi(root, &info) == -1);
    TEST_CHECK(strcmp(info.system_vendor, "Unavailable") == 0);
    TEST_CHECK(strcmp(info.product_name, "Available Product") == 0);

    snprintf(path, sizeof(path), "%s/sys_vendor", root);
    TEST_CHECK(rmdir(path) == 0);
    snprintf(path, sizeof(path), "%s/product_name", root);
    TEST_CHECK(remove(path) == 0);
    TEST_CHECK(rmdir(root) == 0);
}

static void test_valid_hardware_with_missing_dmi(void)
{
    HardwareInfo info;
    const char *cpuinfo_path = "build/test_hardware_cpuinfo_no_dmi.tmp";
    const char *topology_root = "build/test_hardware_topology_no_dmi";
    char path[256];

    write_fixture(cpuinfo_path,
                  "processor : 0\n"
                  "vendor_id : FixtureVendor\n"
                  "cpu family : 42\n"
                  "model : 7\n"
                  "stepping : 3\n");

    make_directory(topology_root);
    snprintf(path, sizeof(path), "%s/online", topology_root);
    write_fixture(path, "0-1\n");
    make_topology_cpu(topology_root, 0, 0, 0);
    make_topology_cpu(topology_root, 1, 0, 0);

    hardware_info_init(&info);
    TEST_CHECK(hardware_monitor_parse_cpuinfo_file(cpuinfo_path, &info) == 0);
    TEST_CHECK(hardware_monitor_parse_topology(topology_root, &info) == 0);
    TEST_CHECK(hardware_monitor_read_dmi(
                   "build/nonexistent_hardware_dmi", &info) == 0);

    TEST_CHECK(info.has_cpu_identity == 1);
    TEST_CHECK(info.has_cpu_topology == 1);
    TEST_CHECK(info.reported_cpu_package_count == 1U);
    TEST_CHECK(info.reported_cpu_core_count == 1U);
    TEST_CHECK(strcmp(info.system_vendor, "Unavailable") == 0);
    TEST_CHECK(strcmp(info.product_name, "Unavailable") == 0);

    remove_topology_fixture(topology_root, 2);
    TEST_CHECK(remove(cpuinfo_path) == 0);
}

static void test_print_unavailable_fields(void)
{
    HardwareInfo info;
    FILE *capture;
    char output[1024];
    int saved_stdout;
    size_t bytes_read;

    hardware_info_init(&info);
    capture = tmpfile();
    TEST_CHECK(capture != NULL);
    fflush(stdout);
    saved_stdout = dup(STDOUT_FILENO);
    TEST_CHECK(saved_stdout >= 0);
    TEST_CHECK(dup2(fileno(capture), STDOUT_FILENO) >= 0);

    TEST_CHECK(hardware_monitor_print(&info) == 0);
    TEST_CHECK(fflush(stdout) == 0);
    TEST_CHECK(dup2(saved_stdout, STDOUT_FILENO) >= 0);
    TEST_CHECK(close(saved_stdout) == 0);

    TEST_CHECK(fseek(capture, 0, SEEK_SET) == 0);
    bytes_read = fread(output, 1, sizeof(output) - 1, capture);
    output[bytes_read] = '\0';
    TEST_CHECK(strstr(output, "CPU Vendor ID       : Unavailable") != NULL);
    TEST_CHECK(strstr(output, "CPU Family          : Unavailable") != NULL);
    TEST_CHECK(strstr(output, "CPU Packages        : Unavailable") != NULL);
    TEST_CHECK(strstr(output, "System Vendor       : Unavailable") != NULL);
    TEST_CHECK(strstr(output, "Product Name        : Unavailable") != NULL);
    TEST_CHECK(fclose(capture) == 0);
}

static void test_live_collection(void)
{
    HardwareInfo info;

    TEST_CHECK(hardware_monitor_collect(&info) == 0);
    TEST_CHECK(info.has_cpu_identity == 1);
    TEST_CHECK(info.cpu_vendor_id[0] != '\0');
    if (info.has_cpu_topology) {
        TEST_CHECK(info.reported_cpu_package_count > 0U);
        TEST_CHECK(info.reported_cpu_core_count > 0U);
    } else {
        TEST_CHECK(info.reported_cpu_package_count == 0U);
        TEST_CHECK(info.reported_cpu_core_count == 0U);
    }
    TEST_CHECK(hardware_monitor_print(&info) == 0);
}

int main(void)
{
    test_initialization_and_missing_arguments();
    test_cpu_identity_parsing();
    test_missing_and_malformed_cpu_identity();
    test_topology_counting_and_missing_information();
    test_dmi_values_and_missing_files();
    test_unreadable_dmi_files();
    test_valid_hardware_with_missing_dmi();
    test_print_unavailable_fields();
    test_live_collection();

    puts("All hardware_monitor unit tests passed.");
    return 0;
}
