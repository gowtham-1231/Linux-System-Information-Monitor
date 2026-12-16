#define _POSIX_C_SOURCE 200809L

#include "os_info.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

#define OS_RELEASE_PATH "/etc/os-release"
#define OS_RELEASE_FALLBACK_PATH "/usr/lib/os-release"
#define OS_RELEASE_LINE_MAX 512

/* Copies src into dst safely, always NUL-terminating when dst_size > 0. */
static void safe_copy(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0) {
        return;
    }

    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    snprintf(dst, dst_size, "%s", src);
}

/* Removes surrounding whitespace and matching quotes from an os-release value. */
static void parse_os_release_value(const char *raw, char *out, size_t out_size)
{
    size_t len;
    size_t start = 0;
    size_t end;
    size_t out_idx = 0;
    char quote = '\0';

    if (out == NULL || out_size == 0) {
        return;
    }

    out[0] = '\0';
    if (raw == NULL) {
        return;
    }

    len = strlen(raw);
    while (start < len && isspace((unsigned char)raw[start])) {
        start++;
    }

    end = len;
    while (end > start && isspace((unsigned char)raw[end - 1])) {
        end--;
    }

    if (end - start >= 2 &&
        ((raw[start] == '"' && raw[end - 1] == '"') ||
         (raw[start] == '\'' && raw[end - 1] == '\''))) {
        quote = raw[start];
        start++;
        end--;
    }

    for (size_t i = start; i < end && out_idx + 1 < out_size; i++) {
        /* Inside double quotes, os-release escapes special characters with '\'. */
        if (quote == '"' && raw[i] == '\\' && i + 1 < end) {
            i++;
        }
        out[out_idx++] = raw[i];
    }

    out[out_idx] = '\0';
}

/*
 * Reads distribution name and OS version from a specific os-release file.
 * Uses PRETTY_NAME and VERSION_ID as fallbacks when NAME or VERSION are absent.
 */
static int read_os_release_file(const char *path,
                                OsInfo *info,
                                int log_enoent,
                                int *open_enoent)
{
    FILE *fp;
    char line[OS_RELEASE_LINE_MAX];
    char pretty_name[OS_INFO_FIELD_MAX] = "";
    char version_id[OS_INFO_FIELD_MAX] = "";
    int has_name = 0;
    int has_version = 0;

    if (open_enoent != NULL) {
        *open_enoent = 0;
    }

    if (path == NULL || info == NULL) {
        return -1;
    }

    safe_copy(info->distro_name, sizeof(info->distro_name), "Unknown");
    safe_copy(info->os_version, sizeof(info->os_version), "Unknown");

    fp = fopen(path, "r");
    if (fp == NULL) {
        int saved_errno = errno;

        if (open_enoent != NULL && saved_errno == ENOENT) {
            *open_enoent = 1;
        }
        if (log_enoent || saved_errno != ENOENT) {
            fprintf(stderr, "Warning: could not open %s: %s\n",
                    path, strerror(saved_errno));
        }
        errno = saved_errno;
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        char *eq;
        char *key;
        char *val_raw;
        char value[OS_INFO_FIELD_MAX];
        size_t key_len;

        /* Discard any remainder if a line exceeded the buffer size. */
        if (strchr(line, '\n') == NULL && !feof(fp)) {
            int ch;
            while ((ch = fgetc(fp)) != '\n' && ch != EOF) {
            }
        }

        /* Trim leading whitespace on the line. */
        key = line;
        while (*key != '\0' && isspace((unsigned char)*key)) {
            key++;
        }

        /* Skip blank lines and comments. */
        if (*key == '\0' || *key == '#') {
            continue;
        }

        eq = strchr(key, '=');
        if (eq == NULL) {
            continue;
        }

        *eq = '\0';
        val_raw = eq + 1;

        /* Trim trailing whitespace from key if present. */
        key_len = strlen(key);
        while (key_len > 0 && isspace((unsigned char)key[key_len - 1])) {
            key[--key_len] = '\0';
        }

        parse_os_release_value(val_raw, value, sizeof(value));
        if (value[0] == '\0') {
            continue;
        }

        if (strcmp(key, "NAME") == 0) {
            safe_copy(info->distro_name, sizeof(info->distro_name), value);
            has_name = 1;
        } else if (strcmp(key, "PRETTY_NAME") == 0) {
            safe_copy(pretty_name, sizeof(pretty_name), value);
        } else if (strcmp(key, "VERSION") == 0) {
            safe_copy(info->os_version, sizeof(info->os_version), value);
            has_version = 1;
        } else if (strcmp(key, "VERSION_ID") == 0) {
            safe_copy(version_id, sizeof(version_id), value);
        }
    }

    if (ferror(fp)) {
        fprintf(stderr, "Warning: error reading %s: %s\n",
                path, strerror(errno));
        fclose(fp);
        return -1;
    }

    fclose(fp);

    if (!has_name && pretty_name[0] != '\0') {
        safe_copy(info->distro_name, sizeof(info->distro_name), pretty_name);
    }

    if (!has_version && version_id[0] != '\0') {
        safe_copy(info->os_version, sizeof(info->os_version), version_id);
    }

    return 0;
}

int os_info_parse_os_release(const char *path, OsInfo *info)
{
    return read_os_release_file(path, info, 1, NULL);
}

static int read_os_release(OsInfo *info)
{
    int open_enoent = 0;

    if (read_os_release_file(OS_RELEASE_PATH, info, 0, &open_enoent) == 0) {
        return 0;
    }

    if (open_enoent) {
        return read_os_release_file(OS_RELEASE_FALLBACK_PATH, info, 1, NULL);
    }

    return -1;
}

/* Populates kernel and architecture details using uname(). */
static int read_uname_info(OsInfo *info)
{
    struct utsname uts;

    if (uname(&uts) != 0) {
        fprintf(stderr, "Warning: uname() failed: %s\n", strerror(errno));
        return -1;
    }

    safe_copy(info->kernel_name, sizeof(info->kernel_name), uts.sysname);
    safe_copy(info->kernel_release, sizeof(info->kernel_release), uts.release);
    safe_copy(info->kernel_version, sizeof(info->kernel_version), uts.version);
    safe_copy(info->architecture, sizeof(info->architecture), uts.machine);

    return 0;
}

/* Populates the system hostname using gethostname(). */
static int read_hostname_info(OsInfo *info)
{
    char buf[OS_INFO_FIELD_MAX];

    if (gethostname(buf, sizeof(buf) - 1) != 0) {
        fprintf(stderr, "Warning: gethostname() failed: %s\n", strerror(errno));
        return -1;
    }

    /* POSIX does not guarantee NUL-termination if the hostname is truncated. */
    buf[sizeof(buf) - 1] = '\0';

    if (buf[0] == '\0') {
        fprintf(stderr, "Warning: gethostname() returned an empty hostname\n");
        return -1;
    }

    safe_copy(info->hostname, sizeof(info->hostname), buf);
    return 0;
}

int os_info_collect(OsInfo *info)
{
    int status = 0;

    if (info == NULL) {
        return -1;
    }

    safe_copy(info->distro_name, sizeof(info->distro_name), "Unknown");
    safe_copy(info->os_version, sizeof(info->os_version), "Unknown");
    safe_copy(info->kernel_name, sizeof(info->kernel_name), "Unknown");
    safe_copy(info->kernel_release, sizeof(info->kernel_release), "Unknown");
    safe_copy(info->kernel_version, sizeof(info->kernel_version), "Unknown");
    safe_copy(info->architecture, sizeof(info->architecture), "Unknown");
    safe_copy(info->hostname, sizeof(info->hostname), "Unknown");

    if (read_os_release(info) != 0) {
        status = -1;
    }

    if (read_uname_info(info) != 0) {
        status = -1;
    }

    if (read_hostname_info(info) != 0) {
        status = -1;
    }

    return status;
}

int os_info_print(const OsInfo *info)
{
    if (info == NULL) {
        return -1;
    }

    if (printf("\nOperating System Information:\n"
               "  Distribution  : %s\n"
               "  OS Version    : %s\n"
               "  Kernel Name   : %s\n"
               "  Kernel Release: %s\n"
               "  Kernel Version: %s\n"
               "  Architecture  : %s\n"
               "  Hostname      : %s\n",
               info->distro_name,
               info->os_version,
               info->kernel_name,
               info->kernel_release,
               info->kernel_version,
               info->architecture,
               info->hostname) < 0) {
        return -1;
    }

    return 0;
}
