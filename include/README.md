# Public Headers

This directory contains the public C interfaces used by the application and test suites.

## Files

| Header | Defines |
| --- | --- |
| `app.h` | Entry point for one-shot report mode. |
| `dashboard.h` | Entry point for interactive terminal mode. |
| `os_info.h` | OS, kernel and hostname structures and collection functions. |
| `cpu_monitor.h` | CPU metadata, `/proc/stat` samples and utilization calculations. |
| `hardware_monitor.h` | CPU identity, topology and DMI structures and APIs. |
| `memory_monitor.h` | Memory values, flags and formatting interfaces. |
| `uptime_monitor.h` | Uptime values and duration conversion interfaces. |

## Interface conventions

- Pointers are checked for `NULL`.
- Structures are initialized before or by collection functions.
- Collection functions return `0` on success and `-1` on failure.
- Print functions return `0` on successful output and `-1` on output or argument errors.
- Separate validity flags distinguish unavailable and valid zero values.
- Numeric parsing is guarded against malformed values, overflow and out-of-range data.

## Adding a monitor

A new monitor should follow the existing pattern:

1. Create a public header in this directory.
2. Define a value structure, initialization function, collection function and print function.
3. Implement the module in `src/`.
4. Add unit tests in `tests/`.
5. Register source and test objects in `Makefile`.
6. Document the Linux interface and its parsing behavior.
