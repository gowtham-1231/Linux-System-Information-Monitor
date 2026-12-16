#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "dashboard.h"

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--once") == 0) {
        return app_run();
    }

    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: linux-system-monitor [--once]");
        puts("Without a TTY, the one-shot report is used automatically.");
        return 0;
    }

    if (argc != 1) {
        fprintf(stderr, "Usage: linux-system-monitor [--once]\n");
        return 2;
    }

    if (isatty(STDIN_FILENO) && isatty(STDOUT_FILENO)) {
        return dashboard_run();
    }

    return app_run();
}
