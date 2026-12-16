#include "dashboard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_monitor.h"
#include "hardware_monitor.h"
#include "memory_monitor.h"
#include "os_info.h"
#include "uptime_monitor.h"

typedef enum {
    TEST_ALL_AVAILABLE,
    TEST_FAIL_INITIAL,
    TEST_MEMORY_RECOVERS,
    TEST_CPU_RECOVERS
} TestScenario;

static TestScenario scenario;
static unsigned int memory_collection_count;
static unsigned int uptime_collection_count;

static void set_string(char *destination,
                       size_t destination_size,
                       const char *value)
{
    (void)snprintf(destination, destination_size, "%s", value);
}

int os_info_collect(OsInfo *info)
{
    memset(info, 0, sizeof(*info));
    set_string(info->distro_name, sizeof(info->distro_name),
               scenario == TEST_FAIL_INITIAL ? "Unknown" : "Test Linux");
    set_string(info->os_version, sizeof(info->os_version),
               scenario == TEST_FAIL_INITIAL ? "Unknown" : "1");
    set_string(info->kernel_release, sizeof(info->kernel_release), "test");
    set_string(info->architecture, sizeof(info->architecture), "test");
    set_string(info->hostname, sizeof(info->hostname), "test");
    return scenario == TEST_FAIL_INITIAL ? -1 : 0;
}

int hardware_monitor_collect(HardwareInfo *info)
{
    memset(info, 0, sizeof(*info));
    set_string(info->cpu_vendor_id, sizeof(info->cpu_vendor_id),
               scenario == TEST_FAIL_INITIAL ? "Unavailable" : "Test");
    set_string(info->system_vendor, sizeof(info->system_vendor), "Test");
    set_string(info->product_name, sizeof(info->product_name), "Test");
    if (scenario == TEST_FAIL_INITIAL) {
        return -1;
    }
    info->has_cpu_identity = 1;
    info->cpu_family = 1;
    info->cpu_model = 1;
    info->cpu_stepping = 1;
    info->has_cpu_topology = 1;
    info->reported_cpu_package_count = 1;
    info->reported_cpu_core_count = 1;
    return 0;
}

int cpu_monitor_collect(CpuInfo *info, unsigned int sample_interval_ms)
{
    (void)sample_interval_ms;
    memset(info, 0, sizeof(*info));
    set_string(info->model_name, sizeof(info->model_name),
               scenario == TEST_FAIL_INITIAL ? "Unknown" : "Test CPU");
    info->logical_cpus = scenario == TEST_FAIL_INITIAL ? 0 : 1;
    if (scenario == TEST_FAIL_INITIAL || scenario == TEST_CPU_RECOVERS) {
        return -1;
    }
    info->curr_sample.valid = 1;
    info->curr_sample.user = 100;
    info->curr_sample.idle = 900;
    return 0;
}

int cpu_monitor_sample(CpuInfo *info)
{
    if (!info->curr_sample.valid) {
        info->curr_sample.valid = 1;
        info->curr_sample.user = 100;
        info->curr_sample.idle = 900;
        info->has_utilization = 0;
        return 0;
    }

    info->prev_sample = info->curr_sample;
    info->curr_sample.user += 20;
    info->curr_sample.idle += 80;
    info->has_utilization = 1;
    info->utilization_percent = 20.0;
    info->idle_percent = 80.0;
    return 0;
}

int memory_monitor_collect(MemoryInfo *info)
{
    memory_collection_count++;
    memset(info, 0, sizeof(*info));
    if (scenario == TEST_FAIL_INITIAL && memory_collection_count == 1U) {
        return -1;
    }
    if (scenario == TEST_MEMORY_RECOVERS && memory_collection_count == 1U) {
        return -1;
    }

    info->total_kb = 1024;
    info->available_kb = 512;
    info->free_kb = 512;
    info->used_kb = 512;
    info->usage_percent = 50.0;
    info->has_total = 1;
    info->has_available = 1;
    info->has_free = 1;
    info->valid = 1;
    return 0;
}

int uptime_monitor_collect(UptimeInfo *info)
{
    uptime_collection_count++;
    memset(info, 0, sizeof(*info));
    if (scenario == TEST_FAIL_INITIAL && uptime_collection_count == 1U) {
        return -1;
    }
    info->uptime_seconds = 60.0;
    info->minutes = 1;
    info->valid = 1;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        return 2;
    }
    if (strcmp(argv[1], "--all-available") == 0) {
        scenario = TEST_ALL_AVAILABLE;
    } else if (strcmp(argv[1], "--fail-initial") == 0) {
        scenario = TEST_FAIL_INITIAL;
    } else if (strcmp(argv[1], "--memory-recovers") == 0) {
        scenario = TEST_MEMORY_RECOVERS;
    } else if (strcmp(argv[1], "--cpu-recovers") == 0) {
        scenario = TEST_CPU_RECOVERS;
    } else {
        return 2;
    }

    return dashboard_run();
}
