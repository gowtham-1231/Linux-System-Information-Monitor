#define _POSIX_C_SOURCE 200809L

#include "dashboard.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include "cpu_monitor.h"
#include "hardware_monitor.h"
#include "memory_monitor.h"
#include "os_info.h"
#include "uptime_monitor.h"

#define DASHBOARD_REFRESH_SECONDS 1
#define DASHBOARD_MIN_ROWS 22
#define DASHBOARD_MIN_COLUMNS 48
#define DASHBOARD_FALLBACK_ROWS 24
#define DASHBOARD_FALLBACK_COLUMNS 80
#define DASHBOARD_LINE_MAX 1024
#define KIB_PER_MIB 1024.0
#define KIB_PER_GIB (1024.0 * 1024.0)
#define KIB_GIB_THRESHOLD (1024ULL * 1024ULL)

static volatile sig_atomic_t stop_requested;
static volatile sig_atomic_t resize_requested;
static volatile sig_atomic_t quit_requested;
static volatile sig_atomic_t suspend_requested;

enum {
    DASHBOARD_SIGNAL_COUNT = 6
};

typedef struct {
    struct termios original_settings;
    struct sigaction previous_actions[DASHBOARD_SIGNAL_COUNT];
    int saved_settings;
    int changed_settings;
    int installed_actions;
    int original_actions_saved;
    int cursor_hidden;
} TerminalState;

enum {
    DASHBOARD_WAIT_ERROR = -1,
    DASHBOARD_WAIT_TICK = 0,
    DASHBOARD_WAIT_QUIT = 1,
    DASHBOARD_WAIT_RESIZE = 2,
    DASHBOARD_WAIT_SUSPEND = 3
};

static const int dashboard_signals[] = {
    SIGINT, SIGTERM, SIGHUP, SIGWINCH, SIGQUIT, SIGTSTP
};

static void handle_stop_signal(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static void handle_resize_signal(int signal_number)
{
    (void)signal_number;
    resize_requested = 1;
}

static void handle_quit_signal(int signal_number)
{
    (void)signal_number;
    quit_requested = 1;
}

static void handle_suspend_signal(int signal_number)
{
    (void)signal_number;
    suspend_requested = 1;
}

static int install_signal_handlers(TerminalState *state)
{
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    sigemptyset(&action.sa_mask);

    for (size_t i = 0; i < DASHBOARD_SIGNAL_COUNT; i++) {
        if (dashboard_signals[i] == SIGWINCH) {
            action.sa_handler = handle_resize_signal;
        } else if (dashboard_signals[i] == SIGQUIT) {
            action.sa_handler = handle_quit_signal;
        } else if (dashboard_signals[i] == SIGTSTP) {
            action.sa_handler = handle_suspend_signal;
        } else {
            action.sa_handler = handle_stop_signal;
        }

        if (sigaction(dashboard_signals[i], &action,
                      state->original_actions_saved
                          ? NULL : &state->previous_actions[i]) != 0) {
            return -1;
        }
        state->installed_actions++;
    }

    state->original_actions_saved = 1;
    return 0;
}

static int restore_terminal(TerminalState *state)
{
    int status = 0;

    if (state->saved_settings) {
        if (state->changed_settings &&
            tcsetattr(STDIN_FILENO, TCSANOW,
                      &state->original_settings) != 0) {
            fprintf(stderr, "Error: could not restore terminal settings: %s\n",
                    strerror(errno));
            status = -1;
        } else {
            state->saved_settings = 0;
            state->changed_settings = 0;
        }
    }

    if (state->cursor_hidden) {
        if (fputs("\033[0m\033[?25h\n", stdout) == EOF ||
            fflush(stdout) == EOF) {
            fprintf(stderr, "Error: could not restore terminal display: %s\n",
                    strerror(errno));
            status = -1;
        } else {
            state->cursor_hidden = 0;
        }
    }

    while (state->installed_actions > 0) {
        size_t index = (size_t)(state->installed_actions - 1);
        if (sigaction(dashboard_signals[index],
                      &state->previous_actions[index], NULL) != 0) {
            fprintf(stderr, "Error: could not restore signal handler: %s\n",
                    strerror(errno));
            status = -1;
        }
        state->installed_actions--;
    }

    return status;
}

static int configure_terminal(TerminalState *state)
{
    struct termios dashboard_settings;

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "Error: interactive dashboard requires a terminal\n");
        return -1;
    }

    if (tcgetattr(STDIN_FILENO, &state->original_settings) != 0) {
        fprintf(stderr, "Error: could not read terminal settings: %s\n",
                strerror(errno));
        return -1;
    }
    state->saved_settings = 1;

    if (install_signal_handlers(state) != 0) {
        fprintf(stderr, "Error: could not install signal handlers: %s\n",
                strerror(errno));
        return -1;
    }

    dashboard_settings = state->original_settings;
    dashboard_settings.c_lflag &= (tcflag_t) ~(ICANON | ECHO);
    dashboard_settings.c_cc[VMIN] = 0;
    dashboard_settings.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSANOW, &dashboard_settings) != 0) {
        fprintf(stderr, "Error: could not configure terminal input: %s\n",
                strerror(errno));
        return -1;
    }
    state->changed_settings = 1;

    if (fputs("\033[?25l", stdout) == EOF || fflush(stdout) == EOF) {
        fprintf(stderr, "Error: could not initialize terminal display: %s\n",
                strerror(errno));
        state->cursor_hidden = 1;
        return -1;
    }
    state->cursor_hidden = 1;

    return 0;
}

static int suspend_dashboard(TerminalState *state)
{
    struct sigaction default_action;

    if (restore_terminal(state) != 0) {
        return -1;
    }

    memset(&default_action, 0, sizeof(default_action));
    sigemptyset(&default_action.sa_mask);
    default_action.sa_handler = SIG_DFL;
    if (sigaction(SIGTSTP, &default_action, NULL) != 0) {
        fprintf(stderr, "Error: could not prepare terminal suspension: %s\n",
                strerror(errno));
        return -1;
    }

    if (raise(SIGTSTP) != 0) {
        fprintf(stderr, "Error: could not suspend dashboard: %s\n",
                strerror(errno));
        return -1;
    }

    if (configure_terminal(state) != 0) {
        return -1;
    }

    return 0;
}

static int finish_sigquit(void)
{
    if (raise(SIGQUIT) != 0) {
        fprintf(stderr, "Error: could not re-raise SIGQUIT: %s\n",
                strerror(errno));
    }
    return 128 + SIGQUIT;
}

static const char *available_string(const char *value)
{
    if (value == NULL || value[0] == '\0' || strcmp(value, "Unknown") == 0) {
        return "Unavailable";
    }
    return value;
}

static void format_memory_size(unsigned long long kib,
                               char *buffer,
                               size_t buffer_size)
{
    if (kib >= KIB_GIB_THRESHOLD) {
        snprintf(buffer, buffer_size, "%.2f GiB", (double)kib / KIB_PER_GIB);
    } else {
        snprintf(buffer, buffer_size, "%.1f MiB", (double)kib / KIB_PER_MIB);
    }
}

static int render_line(int columns, const char *format, ...)
{
    char line[DASHBOARD_LINE_MAX];
    va_list args;
    int length;
    size_t visible_length;

    va_start(args, format);
    length = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (length < 0) {
        return -1;
    }

    visible_length = (size_t)length;
    if (visible_length >= sizeof(line)) {
        visible_length = sizeof(line) - 1;
    }
    if (columns > 0 && visible_length >= (size_t)columns) {
        visible_length = (size_t)columns - 1;
    }

    for (size_t i = 0; i < visible_length; i++) {
        if ((unsigned char)line[i] < 0x20 ||
            (unsigned char)line[i] == 0x7f) {
            line[i] = ' ';
        }
    }

    if (fwrite(line, 1, visible_length, stdout) != visible_length ||
        fputc('\n', stdout) == EOF) {
        return -1;
    }
    return 0;
}

static int get_terminal_size(int *rows, int *columns)
{
    struct winsize size;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        size.ws_row > 0 && size.ws_col > 0) {
        *rows = (int)size.ws_row;
        *columns = (int)size.ws_col;
    } else {
        *rows = DASHBOARD_FALLBACK_ROWS;
        *columns = DASHBOARD_FALLBACK_COLUMNS;
    }

    return 0;
}

static int render_dashboard(const OsInfo *os_info,
                            int os_status,
                            const CpuInfo *cpu_info,
                            const MemoryInfo *memory_info,
                            const UptimeInfo *uptime_info,
                            const HardwareInfo *hardware_info,
                            int hardware_status,
                            int cpu_status,
                            int live_status)
{
    char total_memory[32] = "Unavailable";
    char used_memory[32] = "Unavailable";
    char available_memory[32] = "Unavailable";
    char memory_usage[32] = "Unavailable";
    char cpu_utilization[32] = "N/A";
    char cpu_idle[32] = "N/A";
    char cpu_family[32] = "Unavailable";
    char cpu_model[32] = "Unavailable";
    char cpu_stepping[32] = "Unavailable";
    char package_count[32] = "Unavailable";
    char core_count[32] = "Unavailable";
    int rows;
    int columns;
    int result = 0;

    get_terminal_size(&rows, &columns);
    if (fputs("\033[H\033[2J", stdout) == EOF) {
        return -1;
    }

    if (rows < DASHBOARD_MIN_ROWS || columns < DASHBOARD_MIN_COLUMNS) {
        if (render_line(columns, "Linux System Information Monitor") != 0 ||
            render_line(columns, "Terminal too small (%d rows x %d columns).",
                        rows, columns) != 0 ||
            render_line(columns, "Resize to at least %d rows x %d columns.",
                        DASHBOARD_MIN_ROWS,
                        DASHBOARD_MIN_COLUMNS) != 0 ||
            render_line(columns, "Press Q or q to quit.") != 0) {
            return -1;
        }
        return fflush(stdout) == EOF ? -1 : 0;
    }

    if (memory_info->valid) {
        format_memory_size(memory_info->total_kb, total_memory,
                           sizeof(total_memory));
        format_memory_size(memory_info->used_kb, used_memory,
                           sizeof(used_memory));
        format_memory_size(memory_info->available_kb, available_memory,
                           sizeof(available_memory));
        snprintf(memory_usage, sizeof(memory_usage), "%.1f%%",
                 memory_info->usage_percent);
    }

    if (cpu_info->has_utilization) {
        snprintf(cpu_utilization, sizeof(cpu_utilization), "%.1f%%",
                 cpu_info->utilization_percent);
        snprintf(cpu_idle, sizeof(cpu_idle), "%.1f%%", cpu_info->idle_percent);
    }

    if (hardware_info->has_cpu_identity) {
        snprintf(cpu_family, sizeof(cpu_family), "%u",
                 hardware_info->cpu_family);
        snprintf(cpu_model, sizeof(cpu_model), "%u",
                 hardware_info->cpu_model);
        snprintf(cpu_stepping, sizeof(cpu_stepping), "%u",
                 hardware_info->cpu_stepping);
    }

    if (hardware_info->has_cpu_topology) {
        snprintf(package_count, sizeof(package_count), "%u",
                 hardware_info->reported_cpu_package_count);
        snprintf(core_count, sizeof(core_count), "%u",
                 hardware_info->reported_cpu_core_count);
    }

    if (fputs("\033[1;36mLinux System Information Monitor\033[0m\n"
              "------------------------------------------------\n",
              stdout) == EOF) {
        return -1;
    }

#define DRAW(...)                                                           \
    do {                                                                    \
        if (render_line(columns, __VA_ARGS__) != 0) {                       \
            result = -1;                                                    \
            goto render_done;                                               \
        }                                                                   \
    } while (0)

    DRAW("OS: Distribution: %s", os_status == 0
         ? available_string(os_info->distro_name) : "Unavailable");
    DRAW("    OS version: %s", os_status == 0
         ? available_string(os_info->os_version) : "Unavailable");
    DRAW("    Kernel release: %s", os_status == 0
         ? available_string(os_info->kernel_release) : "Unavailable");
    DRAW("    Architecture: %s", os_status == 0
         ? available_string(os_info->architecture) : "Unavailable");
    DRAW("    Hostname: %s", os_status == 0
         ? available_string(os_info->hostname) : "Unavailable");
    DRAW("CPU: Model: %s", available_string(cpu_info->model_name));
    if (cpu_info->logical_cpus > 0) {
        DRAW("    Logical CPUs: %d", cpu_info->logical_cpus);
    } else {
        DRAW("    Logical CPUs: Unavailable");
    }
    DRAW("    Utilization: %s | Idle: %s", cpu_utilization, cpu_idle);
    DRAW("Memory: Total: %s | Used: %s", total_memory, used_memory);
    DRAW("        Available: %s | Usage: %s",
         available_memory, memory_usage);
    if (uptime_info->valid) {
        DRAW("Uptime: %llu days, %u hours, %u minutes, %u seconds",
             uptime_info->days, uptime_info->hours,
             uptime_info->minutes, uptime_info->seconds);
        DRAW("        Total: %.2f seconds", uptime_info->uptime_seconds);
    } else {
        DRAW("Uptime: Unavailable");
        DRAW("        Total: Unavailable");
    }
    DRAW("Hardware: CPU vendor: %s",
         available_string(hardware_info->cpu_vendor_id));
    DRAW("          Family: %s | Model: %s | Stepping: %s",
         cpu_family, cpu_model, cpu_stepping);
    DRAW("          Packages: %s | Cores: %s (kernel-reported)",
         package_count, core_count);
    DRAW("          System vendor: %s",
         available_string(hardware_info->system_vendor));
    DRAW("          Product: %s",
         available_string(hardware_info->product_name));
    DRAW("");
    DRAW("Q/q: quit | Refresh: every 1 second%s",
         (os_status != 0 || hardware_status != 0 || cpu_status != 0 ||
          live_status != 0) ? " | Some metrics unavailable" : "");

render_done:
#undef DRAW
    if (fflush(stdout) == EOF) {
        return -1;
    }
    return result;
}

static int collect_live_metrics(CpuInfo *cpu_info,
                                MemoryInfo *memory_info,
                                UptimeInfo *uptime_info,
                                int *cpu_status)
{
    int status = 0;

    if (cpu_monitor_sample(cpu_info) != 0) {
        *cpu_status = -1;
        status = -1;
    } else if (strcmp(cpu_info->model_name, "Unknown") != 0 &&
               cpu_info->logical_cpus > 0) {
        *cpu_status = 0;
    }
    if (memory_monitor_collect(memory_info) != 0) {
        status = -1;
    }
    if (uptime_monitor_collect(uptime_info) != 0) {
        status = -1;
    }

    return status;
}

static int take_pending_signal(int *wait_result)
{
    if (stop_requested || quit_requested) {
        *wait_result = DASHBOARD_WAIT_QUIT;
    } else if (suspend_requested) {
        suspend_requested = 0;
        *wait_result = DASHBOARD_WAIT_SUSPEND;
    } else if (resize_requested) {
        resize_requested = 0;
        *wait_result = DASHBOARD_WAIT_RESIZE;
    } else {
        return 0;
    }

    return 1;
}

static int wait_for_keyboard_or_refresh(void)
{
    fd_set input_set;
    struct timeval timeout;
    char input[64];
    int selected;
    int wait_result;
    ssize_t bytes_read;

    if (take_pending_signal(&wait_result)) {
        return wait_result;
    }

    FD_ZERO(&input_set);
    FD_SET(STDIN_FILENO, &input_set);
    timeout.tv_sec = DASHBOARD_REFRESH_SECONDS;
    timeout.tv_usec = 0;

    selected = select(STDIN_FILENO + 1, &input_set, NULL, NULL, &timeout);
    if (take_pending_signal(&wait_result)) {
        return wait_result;
    }
    if (selected < 0) {
        if (errno == EINTR) {
            return DASHBOARD_WAIT_TICK;
        }
        fprintf(stderr, "Error: terminal input wait failed: %s\n",
                strerror(errno));
        return DASHBOARD_WAIT_ERROR;
    }
    if (selected == 0) {
        return DASHBOARD_WAIT_TICK;
    }

    bytes_read = read(STDIN_FILENO, input, sizeof(input));
    if (bytes_read < 0) {
        if (errno == EINTR || errno == EAGAIN) {
            if (take_pending_signal(&wait_result)) {
                return wait_result;
            }
            return DASHBOARD_WAIT_TICK;
        }
        fprintf(stderr, "Error: could not read terminal input: %s\n",
                strerror(errno));
        return DASHBOARD_WAIT_ERROR;
    }
    if (bytes_read == 0) {
        if (take_pending_signal(&wait_result)) {
            return wait_result;
        }
        return DASHBOARD_WAIT_TICK;
    }

    for (ssize_t i = 0; i < bytes_read; i++) {
        if (input[i] == 'q' || input[i] == 'Q') {
            return DASHBOARD_WAIT_QUIT;
        }
    }

    return DASHBOARD_WAIT_RESIZE;
}

int dashboard_run(void)
{
    OsInfo os_info;
    CpuInfo cpu_info;
    MemoryInfo memory_info;
    UptimeInfo uptime_info;
    HardwareInfo hardware_info;
    TerminalState terminal_state = {0};
    int os_status;
    int hardware_status;
    int cpu_status;
    int result = 0;
    int wait_result;
    int live_status = 0;

    stop_requested = 0;
    resize_requested = 0;
    quit_requested = 0;
    suspend_requested = 0;

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "Error: interactive dashboard requires a terminal\n");
        return 1;
    }

    os_status = os_info_collect(&os_info);
    hardware_status = hardware_monitor_collect(&hardware_info);
    cpu_status = cpu_monitor_collect(&cpu_info, 0);
    if (memory_monitor_collect(&memory_info) != 0) {
        memory_info.valid = 0;
        live_status = -1;
    }
    if (uptime_monitor_collect(&uptime_info) != 0) {
        uptime_info.valid = 0;
        live_status = -1;
    }

    if (configure_terminal(&terminal_state) != 0) {
        result = 1;
        goto cleanup;
    }

    if (render_dashboard(&os_info, os_status, &cpu_info,
                         &memory_info, &uptime_info, &hardware_info,
                         hardware_status, cpu_status, live_status) != 0) {
        fprintf(stderr, "Error: could not draw dashboard: %s\n",
                strerror(errno));
        result = 1;
        goto cleanup;
    }

    while (!stop_requested && !quit_requested) {
        wait_result = wait_for_keyboard_or_refresh();
        if (wait_result == DASHBOARD_WAIT_QUIT) {
            break;
        }
        if (wait_result == DASHBOARD_WAIT_SUSPEND) {
            if (suspend_dashboard(&terminal_state) != 0) {
                result = 1;
                break;
            }
            if (render_dashboard(&os_info, os_status, &cpu_info,
                                 &memory_info, &uptime_info,
                                 &hardware_info, hardware_status,
                                 cpu_status, live_status) != 0) {
                fprintf(stderr, "Error: could not draw dashboard: %s\n",
                        strerror(errno));
                result = 1;
                break;
            }
            continue;
        }
        if (wait_result == DASHBOARD_WAIT_ERROR) {
            result = 1;
            break;
        }

        if (wait_result == DASHBOARD_WAIT_TICK) {
            live_status = collect_live_metrics(&cpu_info, &memory_info,
                                               &uptime_info, &cpu_status);
        }

        if (render_dashboard(&os_info, os_status, &cpu_info,
                             &memory_info, &uptime_info,
                             &hardware_info, hardware_status,
                             cpu_status, live_status) != 0) {
            fprintf(stderr, "Error: could not draw dashboard: %s\n",
                    strerror(errno));
            result = 1;
            break;
        }
    }

cleanup:
    if (restore_terminal(&terminal_state) != 0) {
        result = 1;
    }

    if (quit_requested) {
        return finish_sigquit();
    }

    return result;
}
