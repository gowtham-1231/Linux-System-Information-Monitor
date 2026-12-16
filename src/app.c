#include <stdio.h>

#include "app.h"
#include "cpu_monitor.h"
#include "hardware_monitor.h"
#include "memory_monitor.h"
#include "os_info.h"
#include "uptime_monitor.h"

#define APP_CPU_SAMPLE_INTERVAL_MS 250U

int app_run(void)
{
    OsInfo os_info;
    CpuInfo cpu_info;
    HardwareInfo hardware_info;
    MemoryInfo mem_info;
    UptimeInfo uptime_info;
    int os_status;
    int cpu_status;
    int hardware_status;
    int mem_status;
    int uptime_status;

    if (puts("Linux System Information Monitor") == EOF) {
        return 1;
    }

    os_status = os_info_collect(&os_info);
    if (os_info_print(&os_info) != 0) {
        return 1;
    }

    cpu_status = cpu_monitor_collect(&cpu_info, APP_CPU_SAMPLE_INTERVAL_MS);
    if (cpu_monitor_print(&cpu_info) != 0) {
        return 1;
    }

    hardware_status = hardware_monitor_collect(&hardware_info);
    if (hardware_monitor_print(&hardware_info) != 0) {
        return 1;
    }

    mem_status = memory_monitor_collect(&mem_info);
    if (memory_monitor_print(&mem_info) != 0) {
        return 1;
    }

    uptime_status = uptime_monitor_collect(&uptime_info);
    if (uptime_monitor_print(&uptime_info) != 0) {
        return 1;
    }

    return (os_status == 0 && cpu_status == 0 && hardware_status == 0 &&
            mem_status == 0 && uptime_status == 0) ? 0 : 1;
}
