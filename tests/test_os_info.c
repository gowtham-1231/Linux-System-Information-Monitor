#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os_info.h"

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "Assertion failed at %s:%d: %s\n",               \
                    __FILE__, __LINE__, #cond);                              \
            exit(EXIT_FAILURE);                                              \
        }                                                                    \
    } while (0)

static void write_fixture(const char *path, const char *content)
{
    FILE *fp = fopen(path, "w");
    TEST_CHECK(fp != NULL);
    TEST_CHECK(fputs(content, fp) != EOF);
    TEST_CHECK(fclose(fp) == 0);
}

static void test_null_arguments(void)
{
    OsInfo info;

    TEST_CHECK(os_info_collect(NULL) == -1);
    TEST_CHECK(os_info_print(NULL) == -1);
    TEST_CHECK(os_info_parse_os_release(NULL, &info) == -1);
    TEST_CHECK(os_info_parse_os_release("/etc/os-release", NULL) == -1);
    TEST_CHECK(os_info_parse_os_release(NULL, NULL) == -1);
}

static void test_missing_os_release_file(void)
{
    OsInfo info;

    TEST_CHECK(os_info_parse_os_release("build/nonexistent_os_release.tmp", &info) == -1);
    TEST_CHECK(strcmp(info.distro_name, "Unknown") == 0);
    TEST_CHECK(strcmp(info.os_version, "Unknown") == 0);
}

static void test_os_release_parsing_and_fallbacks(void)
{
    OsInfo info;
    char long_content[601];

    /* 1. Standard quoting, escaping, comments, and oversized-line skipping. */
    const char *path1 = "build/test_os_release_1.tmp";
    memset(long_content, 'x', 600);
    long_content[600] = '\0';
    {
        FILE *fp = fopen(path1, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fprintf(fp,
                           "# Sample comment\n"
                           "\n"
                           "  LONG_KEY=\"%s\"\n"
                           "NAME=\"Test \\\"Distro\\\"\\\\OS\"\n"
                           "VERSION='1.0 (Test)'\n",
                           long_content) > 0);
        TEST_CHECK(fclose(fp) == 0);
    }

    TEST_CHECK(os_info_parse_os_release(path1, &info) == 0);
    TEST_CHECK(strcmp(info.distro_name, "Test \"Distro\"\\OS") == 0);
    TEST_CHECK(strcmp(info.os_version, "1.0 (Test)") == 0);
    TEST_CHECK(remove(path1) == 0);

    /* 2. Fallback to PRETTY_NAME and VERSION_ID when NAME/VERSION are missing. */
    const char *path2 = "build/test_os_release_2.tmp";
    write_fixture(path2, "PRETTY_NAME=\"Fallback Distro\"\nVERSION_ID=42\n");
    TEST_CHECK(os_info_parse_os_release(path2, &info) == 0);
    TEST_CHECK(strcmp(info.distro_name, "Fallback Distro") == 0);
    TEST_CHECK(strcmp(info.os_version, "42") == 0);
    TEST_CHECK(remove(path2) == 0);

    /* 3. Missing distro/version fields default safely to "Unknown". */
    const char *path3 = "build/test_os_release_3.tmp";
    write_fixture(path3, "ID=minimal\n");
    TEST_CHECK(os_info_parse_os_release(path3, &info) == 0);
    TEST_CHECK(strcmp(info.distro_name, "Unknown") == 0);
    TEST_CHECK(strcmp(info.os_version, "Unknown") == 0);
    TEST_CHECK(remove(path3) == 0);

    /* 4. Values exceeding OS_INFO_FIELD_MAX - 1 truncate safely with NUL. */
    const char *path4 = "build/test_os_release_4.tmp";
    memset(long_content, 'A', 300);
    long_content[300] = '\0';
    {
        FILE *fp = fopen(path4, "w");
        TEST_CHECK(fp != NULL);
        TEST_CHECK(fprintf(fp, "NAME=\"%s\"\n", long_content) > 0);
        TEST_CHECK(fclose(fp) == 0);
    }
    TEST_CHECK(os_info_parse_os_release(path4, &info) == 0);
    TEST_CHECK(strlen(info.distro_name) == OS_INFO_FIELD_MAX - 1);
    TEST_CHECK(info.distro_name[OS_INFO_FIELD_MAX - 1] == '\0');
    TEST_CHECK(remove(path4) == 0);
}

static void test_live_os_info_collect(void)
{
    OsInfo info;

    TEST_CHECK(os_info_collect(&info) == 0);
    TEST_CHECK(info.distro_name[0] != '\0');
    TEST_CHECK(info.os_version[0] != '\0');
    TEST_CHECK(info.kernel_name[0] != '\0');
    TEST_CHECK(info.kernel_release[0] != '\0');
    TEST_CHECK(info.kernel_version[0] != '\0');
    TEST_CHECK(info.architecture[0] != '\0');
    TEST_CHECK(info.hostname[0] != '\0');
    TEST_CHECK(strcmp(info.kernel_name, "Unknown") != 0);
    TEST_CHECK(strcmp(info.kernel_release, "Unknown") != 0);
    TEST_CHECK(strcmp(info.architecture, "Unknown") != 0);
    TEST_CHECK(strcmp(info.hostname, "Unknown") != 0);
}

int main(void)
{
    test_null_arguments();
    test_missing_os_release_file();
    test_os_release_parsing_and_fallbacks();
    test_live_os_info_collect();

    puts("All os_info unit tests passed.");
    return 0;
}
