# Tests

This directory contains unit tests, dashboard integration tests and a pseudo-terminal dashboard test driver.

## Test files

| File | Coverage |
| --- | --- |
| `test_os_info.c` | os-release parsing, fallbacks, missing files and live OS collection. |
| `test_cpu_monitor.c` | CPU model/count parsing, `/proc/stat`, utilization math and sampling. |
| `test_hardware_monitor.c` | CPU identity, topology parsing, DMI values and live collection. |
| `test_memory_monitor.c` | meminfo parsing, usage calculations and invalid/missing fields. |
| `test_uptime_monitor.c` | uptime parsing, duration conversion and invalid values. |
| `test_dashboard.c` | Terminal sizing, pseudo-TTY input, resize, signals and dashboard cleanup. |
| `dashboard_test_driver.c` | Controlled monitor outcomes for dashboard scenario testing. |

## Running tests

From the project root:

```sh
make test
```

For AddressSanitizer and UndefinedBehaviorSanitizer validation:

```sh
make clean
make test CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
```

## Testing approach

### Unit tests

Each monitor has fixture-based tests for:

- Valid input.
- Missing and inaccessible files.
- Malformed values.
- Boundary conditions.
- Live collection from the active Linux environment.
- Initialization and print behavior.

### Dashboard tests

The dashboard suite starts the dashboard under pseudo-terminals and verifies:

- Lowercase `q` and uppercase `Q` exit paths.
- Terminal restoration.
- Small-terminal resize behavior.
- `SIGINT`, `SIGTERM`, `SIGHUP`, `SIGQUIT` and `SIGTSTP` handling.
- Available and unavailable metric scenarios.
- Metric recovery after an initial collection failure.
- Non-TTY initialization behavior.
