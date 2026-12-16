#define _XOPEN_SOURCE 600

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "Assertion failed at %s:%d: %s\n",               \
                    __FILE__, __LINE__, #cond);                              \
            exit(EXIT_FAILURE);                                              \
        }                                                                    \
    } while (0)

#define DASHBOARD_PATH "./build/linux-system-monitor"
#define DASHBOARD_TEST_DRIVER_PATH "./build/test-dashboard-driver"
#define PTY_OUTPUT_MAX 32768
#define TEST_TIMEOUT_SECONDS 5

static double monotonic_seconds(void)
{
    struct timespec now;
    TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

static int read_until(int master_fd,
                      pid_t child_pid,
                      const char *needle,
                      char *output,
                      size_t output_size,
                      double timeout_seconds)
{
    size_t used = strlen(output);
    double deadline = monotonic_seconds() + timeout_seconds;

    while (monotonic_seconds() < deadline) {
        fd_set read_set;
        struct timeval timeout = {0, 100000};
        int selected;
        pid_t waited;

        if (strstr(output, needle) != NULL) {
            return 1;
        }

        FD_ZERO(&read_set);
        FD_SET(master_fd, &read_set);
        selected = select(master_fd + 1, &read_set, NULL, NULL, &timeout);
        if (selected > 0) {
            ssize_t bytes = read(master_fd, output + used,
                                 output_size - used - 1);
            if (bytes > 0) {
                used += (size_t)bytes;
                output[used] = '\0';
            } else if (bytes < 0 && errno != EAGAIN && errno != EINTR &&
                       errno != EIO) {
                return 0;
            }
        } else if (selected < 0 && errno != EINTR) {
            return 0;
        }

        waited = waitpid(child_pid, NULL, WNOHANG);
        if (waited == child_pid) {
            return 0;
        }
        if (used + 1 >= output_size) {
            return 0;
        }
    }

    return strstr(output, needle) != NULL;
}

static int output_has_after_last(const char *output,
                                 const char *anchor,
                                 const char *needle)
{
    const char *last_anchor = NULL;
    const char *cursor = output;

    while ((cursor = strstr(cursor, anchor)) != NULL) {
        last_anchor = cursor;
        cursor++;
    }

    return last_anchor != NULL &&
           strstr(last_anchor + strlen(anchor), needle) != NULL;
}

static int read_until_after_last(int master_fd,
                                pid_t child_pid,
                                const char *anchor,
                                const char *needle,
                                char *output,
                                size_t output_size,
                                double timeout_seconds)
{
    size_t used = strlen(output);
    double deadline = monotonic_seconds() + timeout_seconds;

    while (monotonic_seconds() < deadline) {
        fd_set read_set;
        struct timeval timeout = {0, 100000};
        int selected;
        pid_t waited;

        if (output_has_after_last(output, anchor, needle)) {
            return 1;
        }

        FD_ZERO(&read_set);
        FD_SET(master_fd, &read_set);
        selected = select(master_fd + 1, &read_set, NULL, NULL, &timeout);
        if (selected > 0) {
            ssize_t bytes = read(master_fd, output + used,
                                 output_size - used - 1);
            if (bytes > 0) {
                used += (size_t)bytes;
                output[used] = '\0';
            } else if (bytes < 0 && errno != EAGAIN && errno != EINTR &&
                       errno != EIO) {
                return 0;
            }
        } else if (selected < 0 && errno != EINTR) {
            return 0;
        }

        waited = waitpid(child_pid, NULL, WNOHANG);
        if (waited == child_pid) {
            return 0;
        }
        if (used + 1 >= output_size) {
            return 0;
        }
    }

    return output_has_after_last(output, anchor, needle);
}

static int wait_for_stopped_child(pid_t child_pid,
                                  int expected_signal,
                                  int master_fd,
                                  int *status)
{
    double deadline = monotonic_seconds() + TEST_TIMEOUT_SECONDS;

    while (monotonic_seconds() < deadline) {
        pid_t waited = waitpid(child_pid, status, WNOHANG | WUNTRACED);
        if (waited == child_pid) {
            return WIFSTOPPED(*status) &&
                   WSTOPSIG(*status) == expected_signal ? 0 : -1;
        }
        if (waited < 0 && errno != EINTR) {
            return -1;
        }

        {
            fd_set read_set;
            struct timeval timeout = {0, 100000};
            FD_ZERO(&read_set);
            FD_SET(master_fd, &read_set);
            (void)select(master_fd + 1, &read_set, NULL, NULL, &timeout);
        }
    }

    return -1;
}

static int wait_for_child(pid_t child_pid, int master_fd, int *status)
{
    double deadline = monotonic_seconds() + TEST_TIMEOUT_SECONDS;
    char discard[1024];

    while (monotonic_seconds() < deadline) {
        pid_t waited = waitpid(child_pid, status, WNOHANG);
        if (waited == child_pid) {
            ssize_t bytes_read = read(master_fd, discard, sizeof(discard));
            if (bytes_read < 0 && errno != EIO && errno != EAGAIN &&
                errno != EINTR) {
                return -1;
            }
            return 0;
        }
        if (waited < 0 && errno != EINTR) {
            return -1;
        }

        {
            fd_set read_set;
            struct timeval timeout = {0, 100000};
            FD_ZERO(&read_set);
            FD_SET(master_fd, &read_set);
            if (select(master_fd + 1, &read_set, NULL, NULL, &timeout) > 0) {
                ssize_t bytes_read = read(master_fd, discard, sizeof(discard));
                if (bytes_read < 0 && errno != EIO && errno != EAGAIN &&
                    errno != EINTR) {
                    return -1;
                }
            }
        }
    }

    (void)kill(child_pid, SIGKILL);
    (void)waitpid(child_pid, status, 0);
    return -1;
}

static int termios_matches(const struct termios *left,
                           const struct termios *right)
{
    return left->c_iflag == right->c_iflag &&
           left->c_oflag == right->c_oflag &&
           left->c_cflag == right->c_cflag &&
           left->c_lflag == right->c_lflag &&
           left->c_line == right->c_line &&
           memcmp(left->c_cc, right->c_cc, sizeof(left->c_cc)) == 0 &&
           cfgetispeed(left) == cfgetispeed(right) &&
           cfgetospeed(left) == cfgetospeed(right);
}

static int terminal_matches(const char *slave_name,
                            const struct termios *original_settings)
{
    struct termios current_settings;
    int slave_fd = open(slave_name, O_RDWR | O_NOCTTY);
    int matches;

    if (slave_fd < 0 || tcgetattr(slave_fd, &current_settings) != 0) {
        if (slave_fd >= 0) {
            close(slave_fd);
        }
        return 0;
    }

    matches = termios_matches(original_settings, &current_settings);
    close(slave_fd);
    return matches;
}

static int run_pty_case(int initial_rows,
                        int initial_columns,
                        char quit_key,
                        int resize_terminal,
                        int signal_number,
                        int expected_signal,
                        int suspend_resume,
                        const char *executable_path,
                        const char *scenario)
{
    struct winsize initial_size;
    struct winsize expanded_size;
    struct termios original_settings;
    struct termios final_settings;
    char output[PTY_OUTPUT_MAX] = "";
    char *slave_name;
    int master_fd;
    int slave_fd;
    int child_status;
    int input_result;
    pid_t child_pid;

    master_fd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (master_fd < 0 || grantpt(master_fd) != 0 ||
        unlockpt(master_fd) != 0) {
        if (master_fd >= 0) {
            close(master_fd);
        }
        return 1;
    }

    slave_name = ptsname(master_fd);
    if (slave_name == NULL) {
        close(master_fd);
        return 1;
    }

    slave_fd = open(slave_name, O_RDWR | O_NOCTTY);
    if (slave_fd < 0 || tcgetattr(slave_fd, &original_settings) != 0) {
        if (slave_fd >= 0) {
            close(slave_fd);
        }
        close(master_fd);
        return 1;
    }

    initial_size.ws_row = (unsigned short)initial_rows;
    initial_size.ws_col = (unsigned short)initial_columns;
    initial_size.ws_xpixel = 0;
    initial_size.ws_ypixel = 0;
    if (ioctl(master_fd, TIOCSWINSZ, &initial_size) != 0) {
        close(slave_fd);
        close(master_fd);
        return 1;
    }

    child_pid = fork();
    if (child_pid < 0) {
        close(slave_fd);
        close(master_fd);
        return 1;
    }

    if (child_pid == 0) {
        int child_slave;

        close(master_fd);
        if (suspend_resume) {
            if (setpgid(0, 0) < 0) {
                _exit(120);
            }
        } else if (setsid() < 0) {
            _exit(120);
        }
        child_slave = open(slave_name,
                           O_RDWR | (suspend_resume ? O_NOCTTY : 0));
        if (child_slave < 0 ||
            (!suspend_resume && ioctl(child_slave, TIOCSCTTY, 0) != 0)) {
            _exit(121);
        }
        if (dup2(child_slave, STDIN_FILENO) < 0 ||
            dup2(child_slave, STDOUT_FILENO) < 0 ||
            dup2(child_slave, STDERR_FILENO) < 0) {
            _exit(122);
        }
        if (child_slave > STDERR_FILENO) {
            close(child_slave);
        }
        close(slave_fd);
        if (scenario == NULL) {
            execl(executable_path, executable_path, (char *)NULL);
        } else {
            execl(executable_path, executable_path, scenario, (char *)NULL);
        }
        _exit(123);
    }

    if (close(slave_fd) != 0) {
        (void)kill(child_pid, SIGKILL);
        (void)waitpid(child_pid, NULL, 0);
        close(master_fd);
        return 1;
    }

    if (initial_rows < 22 || initial_columns < 48) {
        if (!read_until(master_fd, child_pid, "Terminal too small",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
        }
    } else if (!read_until(master_fd, child_pid, "Q/q: quit",
                           output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
        if (suspend_resume) {
            fprintf(stderr, "Dashboard did not start for suspend test. Output:\n%s\n",
                    output);
        }
        (void)kill(child_pid, SIGKILL);
        (void)waitpid(child_pid, NULL, 0);
        close(master_fd);
        return 1;
    }

    if (scenario != NULL &&
        (strcmp(scenario, "--fail-initial") == 0 ||
         strcmp(scenario, "--memory-recovers") == 0 ||
         strcmp(scenario, "--cpu-recovers") == 0) &&
        !read_until(master_fd, child_pid, "Some metrics unavailable",
                    output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
        (void)kill(child_pid, SIGKILL);
        (void)waitpid(child_pid, NULL, 0);
        close(master_fd);
        return 1;
    }

    if (scenario != NULL && strcmp(scenario, "--memory-recovers") == 0) {
        if (!read_until(master_fd, child_pid,
                        "Memory: Total: 1.0 MiB | Used: 0.5 MiB",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard recovery frame missing. Output:\n%s\n",
                    output);
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
        }
        if (!read_until(master_fd, child_pid,
                        "Q/q: quit | Refresh: every 1 second\r\n",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard recovery status missing. Output:\n%s\n",
                    output);
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
        }
    }

    if (scenario != NULL && strcmp(scenario, "--cpu-recovers") == 0) {
        if (!read_until(master_fd, child_pid,
                        "Utilization: 20.0% | Idle: 80.0%",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS) ||
            !read_until(master_fd, child_pid,
                        "Q/q: quit | Refresh: every 1 second\r\n",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard CPU recovery status missing. Output:\n%s\n",
                    output);
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
        }
    }

    if (suspend_resume) {
        const char *restore_sequence = "\033[0m\033[?25h";
        const char *hide_sequence = "\033[?25l";

        if (kill(child_pid, SIGTSTP) != 0) {
            fprintf(stderr, "Could not request dashboard suspension.\n");
            goto suspend_failure;
        }
        if (!read_until(master_fd, child_pid, restore_sequence,
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard did not restore terminal before stopping.\n");
            goto suspend_failure;
        }
        if (wait_for_stopped_child(child_pid, SIGTSTP, master_fd,
                                   &child_status) != 0) {
            fprintf(stderr, "Dashboard did not stop on SIGTSTP.\n");
            goto suspend_failure;
        }
        if (!terminal_matches(slave_name, &original_settings)) {
            fprintf(stderr, "Terminal was not restored while dashboard stopped.\n");
            goto suspend_failure;
        }
        if (kill(child_pid, SIGCONT) != 0) {
            fprintf(stderr, "Could not resume dashboard.\n");
            goto suspend_failure;
        }
        if (!read_until_after_last(master_fd, child_pid, restore_sequence,
                                   hide_sequence, output, sizeof(output),
                                   TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard did not hide cursor after resuming.\n");
            goto suspend_failure;
        }
        if (!read_until_after_last(master_fd, child_pid, hide_sequence,
                                   "Q/q: quit", output, sizeof(output),
                                   TEST_TIMEOUT_SECONDS)) {
            fprintf(stderr, "Dashboard did not redraw after resuming.\n");
            goto suspend_failure;
        }
    }

    if (resize_terminal) {
        expanded_size.ws_row = 24;
        expanded_size.ws_col = 80;
        expanded_size.ws_xpixel = 0;
        expanded_size.ws_ypixel = 0;
        if (ioctl(master_fd, TIOCSWINSZ, &expanded_size) != 0 ||
            kill(child_pid, SIGWINCH) != 0 ||
            !read_until(master_fd, child_pid, "CPU: Model:",
                        output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
        }
    }

    if (suspend_resume) {
        input_result = write(master_fd, &quit_key, 1) == 1 ? 0 : -1;
    } else if (signal_number != 0) {
        input_result = kill(child_pid, signal_number);
    } else {
        input_result = write(master_fd, &quit_key, 1) == 1 ? 0 : -1;
    }

    if (input_result != 0) {
        fprintf(stderr, "Could not finish dashboard after signal/input.\n");
        goto final_failure;
    }

    if (suspend_resume
            ? !read_until_after_last(master_fd, child_pid, "\033[?25l",
                                     "\033[0m\033[?25h", output,
                                     sizeof(output), TEST_TIMEOUT_SECONDS)
            : !read_until(master_fd, child_pid, "\033[0m\033[?25h",
                          output, sizeof(output), TEST_TIMEOUT_SECONDS)) {
        fprintf(stderr, "Dashboard did not restore terminal on final exit.\n");
        goto final_failure;
    }

    if (wait_for_child(child_pid, master_fd, &child_status) != 0) {
        fprintf(stderr, "Dashboard did not exit after final input.\n");
        goto final_failure;
    }

    goto child_finished;

final_failure:
    {
        if (suspend_resume) {
            fprintf(stderr, "Final output:\n%s\n", output);
        }
        (void)kill(child_pid, SIGKILL);
        (void)waitpid(child_pid, NULL, 0);
        close(master_fd);
        return 1;
    }

child_finished:
    if ((expected_signal != 0
             ? !WIFSIGNALED(child_status) ||
                   WTERMSIG(child_status) != expected_signal
             : !WIFEXITED(child_status) ||
                   WEXITSTATUS(child_status) != 0) ||
        strstr(output, "\033[0m\033[?25h") == NULL) {
        if (suspend_resume) {
            fprintf(stderr, "Dashboard exit or final ANSI cleanup mismatch.\n");
        }
        close(master_fd);
        return 1;
    }

    slave_fd = open(slave_name, O_RDWR | O_NOCTTY);
    if (slave_fd < 0 || tcgetattr(slave_fd, &final_settings) != 0) {
        if (slave_fd >= 0) {
            close(slave_fd);
        }
        close(master_fd);
        return 1;
    }

    if (!termios_matches(&original_settings, &final_settings)) {
        if (suspend_resume) {
            fprintf(stderr, "Terminal state mismatch after resumed dashboard exit.\n");
        }
        close(slave_fd);
        close(master_fd);
        return 1;
    }

    close(slave_fd);
    close(master_fd);
    return 0;

suspend_failure:
            (void)kill(child_pid, SIGKILL);
            (void)waitpid(child_pid, NULL, 0);
            close(master_fd);
            return 1;
}

static int run_non_tty_fatal_case(void)
{
    int status;
    pid_t child_pid = fork();

    if (child_pid < 0) {
        return 1;
    }
    if (child_pid == 0) {
        int null_fd = open("/dev/null", O_RDWR);

        if (null_fd < 0 ||
            dup2(null_fd, STDIN_FILENO) < 0 ||
            dup2(null_fd, STDOUT_FILENO) < 0 ||
            dup2(null_fd, STDERR_FILENO) < 0) {
            _exit(120);
        }
        if (null_fd > STDERR_FILENO) {
            close(null_fd);
        }
        execl(DASHBOARD_TEST_DRIVER_PATH, DASHBOARD_TEST_DRIVER_PATH,
              "--all-available", (char *)NULL);
        _exit(123);
    }

    if (waitpid(child_pid, &status, 0) != child_pid) {
        return 1;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 1 ? 0 : 1;
}

int main(void)
{
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 0,
                     DASHBOARD_PATH, NULL) != 0) {
        fprintf(stderr, "Dashboard lowercase-q/restore test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'Q', 0, 0, 0, 0,
                     DASHBOARD_PATH, NULL) != 0) {
        fprintf(stderr, "Dashboard uppercase-Q/restore test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(10, 30, 'q', 1, 0, 0, 0,
                     DASHBOARD_PATH, NULL) != 0) {
        fprintf(stderr, "Dashboard resize/small-terminal test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, SIGINT, 0, 0,
                     DASHBOARD_PATH, NULL) != 0) {
        fprintf(stderr, "Dashboard SIGINT/restore test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--all-available") != 0 ||
        run_pty_case(24, 80, 'Q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--all-available") != 0) {
        fprintf(stderr, "Dashboard available-metrics Q/q exit test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--fail-initial") != 0 ||
        run_pty_case(24, 80, 'Q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--fail-initial") != 0) {
        fprintf(stderr, "Dashboard failed-metrics Q/q exit test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--memory-recovers") != 0) {
        fprintf(stderr, "Dashboard metric recovery test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH,
                     "--cpu-recovers") != 0) {
        fprintf(stderr, "Dashboard CPU recovery test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, SIGTERM, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH, "--all-available") != 0 ||
        run_pty_case(24, 80, 'q', 0, SIGHUP, 0, 0,
                     DASHBOARD_TEST_DRIVER_PATH, "--all-available") != 0) {
        fprintf(stderr, "Dashboard SIGTERM/SIGHUP cleanup test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, SIGQUIT, SIGQUIT, 0,
                     DASHBOARD_TEST_DRIVER_PATH, "--all-available") != 0) {
        fprintf(stderr, "Dashboard SIGQUIT cleanup test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_pty_case(24, 80, 'q', 0, 0, 0, 1,
                     DASHBOARD_TEST_DRIVER_PATH, "--all-available") != 0) {
        fprintf(stderr, "Dashboard SIGTSTP/SIGCONT test failed.\n");
        return EXIT_FAILURE;
    }
    if (run_non_tty_fatal_case() != 0) {
        fprintf(stderr, "Dashboard fatal initialization status test failed.\n");
        return EXIT_FAILURE;
    }

    puts("All dashboard pseudo-terminal tests passed.");
    return EXIT_SUCCESS;
}
