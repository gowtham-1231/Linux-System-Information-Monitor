#ifndef OS_INFO_H
#define OS_INFO_H

/*
 * Maximum buffer size per field (255 characters plus NUL terminator).
 * Covers Linux utsname fields (65 bytes) and hostnames up to 255 characters;
 * longer os-release values are safely truncated without buffer overflow.
 */
#define OS_INFO_FIELD_MAX 256

/* Holds operating system, kernel, architecture, and host metadata. */
typedef struct {
    char distro_name[OS_INFO_FIELD_MAX];
    char os_version[OS_INFO_FIELD_MAX];
    char kernel_name[OS_INFO_FIELD_MAX];
    char kernel_release[OS_INFO_FIELD_MAX];
    char kernel_version[OS_INFO_FIELD_MAX];
    char architecture[OS_INFO_FIELD_MAX];
    char hostname[OS_INFO_FIELD_MAX];
} OsInfo;

/*
 * Parses distribution name and OS version from the given os-release file path.
 * Initializes distro_name and os_version to "Unknown" before parsing.
 * Returns 0 on success, or -1 if arguments are NULL or the file cannot be read.
 */
int os_info_parse_os_release(const char *path, OsInfo *info);

/*
 * Collects OS information from /etc/os-release (or /usr/lib/os-release),
 * uname(), and gethostname(). Unreadable or missing fields are set to "Unknown".
 * Returns 0 when all system sources succeed, or -1 if info is NULL or any
 * system interface fails.
 */
int os_info_collect(OsInfo *info);

/*
 * Prints the collected OS information to standard output.
 * Returns 0 on success, or -1 if info is NULL or writing fails.
 */
int os_info_print(const OsInfo *info);

#endif
