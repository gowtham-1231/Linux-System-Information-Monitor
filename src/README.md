# Source Components

This directory contains the application entry points and modular Linux system monitors.

## Files

| File | Responsibility |
| --- | --- |
| `main.c` | Parses command-line arguments and selects dashboard or one-shot mode. |
| `app.c` | Runs the one-shot report and coordinates all monitor modules. |
| `dashboard.c` | Implements the live terminal interface, refresh loop, keyboard input and signal handling. |
| `os_info.c` | Collects distribution, kernel, architecture and hostname information. |
| `cpu_monitor.c` | Reads CPU metadata and aggregate counters, then calculates utilization and idle percentages. |
| `hardware_monitor.c` | Reads CPU identity, sysfs topology and optional DMI identifiers. |
| `memory_monitor.c` | Parses memory totals and usage from `/proc/meminfo`. |
| `uptime_monitor.c` | Parses system uptime and converts seconds into a readable duration. |

## Architecture

The application uses separate collection and presentation responsibilities:

1. `main.c` determines whether standard input and output are terminals.
2. `app.c` performs a complete one-shot collection and printing pass.
3. `dashboard.c` creates an initial snapshot and refreshes live metrics.
4. Each monitor owns parsing and validation for a specific Linux information source.
5. Public structures and function declarations are declared in `include/`.

## Linux data sources

- `/etc/os-release` and `/usr/lib/os-release`
- `/proc/cpuinfo`
- `/proc/stat`
- `/proc/meminfo`
- `/proc/uptime`
- `/sys/devices/system/cpu`
- `/sys/class/dmi/id`
- `uname()` and `gethostname()`

## Error handling

Monitor functions return status values and initialize unavailable fields before collection. Optional information such as DMI identifiers and topology may be unavailable in virtualized environments; the application reports these values rather than inventing them.

Dashboard startup and terminal operations also restore terminal settings, cursor visibility and signal handlers during normal exit and supported signal handling.
