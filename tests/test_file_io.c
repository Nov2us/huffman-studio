/*
 * test_file_io.c - P0-1 regression tests.
 *
 * 覆盖：
 *   - 目标文件已存在时成功替换；
 *   - 写到第 0 / 1 / 中间字节时失败，旧文件必须保持不变；
 *   - 失败后临时文件必须清理；
 *   - 二进制数据（含 0 字节）往返一致。
 *
 * 构建：build.ps1 -Test 会编译并运行本测试。
 */
#include "../src/file_io.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            printf("  [FAIL] %s:%d  ", __FILE__, __LINE__);                   \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
            fflush(stdout);                                                    \
        }                                                                      \
    } while (0)

static int read_all(const wchar_t *path, unsigned char *buf, size_t cap,
                    size_t *out_size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER size;
    DWORD done = 0;
    if (file == INVALID_HANDLE_VALUE)
        return -1;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
        (uint64_t)size.QuadPart > cap) {
        CloseHandle(file);
        return -1;
    }
    while (done < (DWORD)size.QuadPart) {
        DWORD chunk = 0;
        DWORD want = (DWORD)size.QuadPart - done;
        if (!ReadFile(file, buf + done, want, &chunk, NULL) || chunk == 0) {
            CloseHandle(file);
            return -1;
        }
        done += chunk;
    }
    CloseHandle(file);
    *out_size = (size_t)size.QuadPart;
    return 0;
}

static int count_files(const wchar_t *dir)
{
    wchar_t pattern[32768];
    WIN32_FIND_DATAW data;
    HANDLE find;
    int count = 0;

    swprintf(pattern, 32768, L"%ls\\*", dir);
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if (wcscmp(data.cFileName, L".") != 0 &&
            wcscmp(data.cFileName, L"..") != 0)
            ++count;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return count;
}

static int count_temp_files(const wchar_t *dir)
{
    wchar_t pattern[32768];
    WIN32_FIND_DATAW data;
    HANDLE find;
    int count = 0;

    swprintf(pattern, 32768, L"%ls\\*.tmp.*", dir);
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return 0;
    do {
        ++count;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return count;
}

static int make_temp_dir(wchar_t *dir, size_t count)
{
    wchar_t base[MAX_PATH];
    if (!GetCurrentDirectoryW(MAX_PATH, base))
        return -1;
    /* 放在仓库的 build 目录下，避免系统临时目录的权限差异。 */
    swprintf(dir, count, L"%ls\\build\\file_io_test_%lu_%lu", base,
             (unsigned long)GetCurrentProcessId(),
             (unsigned long)GetTickCount());
    if (!CreateDirectoryW(dir, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        wprintf(L"make_temp_dir failed: [%ls] error=%lu\n", dir,
                (unsigned long)GetLastError());
        return -1;
    }
    return 0;
}

static void cleanup_dir(const wchar_t *dir)
{
    wchar_t pattern[32768];
    WIN32_FIND_DATAW data;
    HANDLE find;

    swprintf(pattern, 32768, L"%ls\\*", dir);
    find = FindFirstFileW(pattern, &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            wchar_t path[32768];
            if (wcscmp(data.cFileName, L".") == 0 ||
                wcscmp(data.cFileName, L"..") == 0)
                continue;
            swprintf(path, 32768, L"%ls\\%ls", dir, data.cFileName);
            DeleteFileW(path);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(dir);
}

static void run_failure_case(const wchar_t *dir, const wchar_t *target,
                             const unsigned char *old_data, size_t old_size,
                             const unsigned char *new_data, size_t new_size,
                             size_t fail_after)
{
    wchar_t err[512];
    unsigned char got[64];
    size_t got_size = 0;
    int rc;

    printf("  case fail_after=%llu\n", (unsigned long long)fail_after);
    fflush(stdout);

    /* 先放一个旧文件。 */
    g_file_io_fail_after = (size_t)-1;
    rc = file_write_atomic(target, old_data, old_size, err, 512);
    CHECK(rc == 0, "准备旧文件失败");

    /* 再模拟写到一半失败。 */
    g_file_io_fail_after = fail_after;
    rc = file_write_atomic(target, new_data, new_size, err, 512);
    CHECK(rc != 0, "fail_after=%llu 时本应失败，却成功了",
          (unsigned long long)fail_after);

    got_size = 0;
    rc = read_all(target, got, sizeof(got), &got_size);
    CHECK(rc == 0, "失败后目标文件不见了");
    CHECK(got_size == old_size, "失败后大小变了: %llu -> %llu",
          (unsigned long long)old_size, (unsigned long long)got_size);
    CHECK(got_size == old_size && memcmp(got, old_data, old_size) == 0,
          "失败后旧内容被破坏了");
    CHECK(count_temp_files(dir) == 0, "失败后留下了临时文件");

    /* 失败后仍应能正常覆盖。 */
    g_file_io_fail_after = (size_t)-1;
    rc = file_write_atomic(target, new_data, new_size, err, 512);
    CHECK(rc == 0, "失败后的正常写入仍失败");
    got_size = 0;
    rc = read_all(target, got, sizeof(got), &got_size);
    CHECK(rc == 0 && got_size == new_size &&
              memcmp(got, new_data, new_size) == 0,
          "成功写入后内容不一致");
    CHECK(count_temp_files(dir) == 0, "成功后留下了临时文件");
}

int main(void)
{
    wchar_t dir[32768];
    wchar_t target[32768];
    static const unsigned char old_data[] = "OLD";
    static const unsigned char new_data[] = { 0x00, 0x01, 0xFE, 0xFF, 0x41 };

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("file_io atomic write tests\n");
    printf("==========================\n");

    if (make_temp_dir(dir, 32768) != 0) {
        printf("无法创建测试目录\n");
        return 1;
    }
    swprintf(target, 32768, L"%ls\\target.huf", dir);

    run_failure_case(dir, target, old_data, sizeof(old_data) - 1,
                     new_data, sizeof(new_data), 0);
    run_failure_case(dir, target, old_data, sizeof(old_data) - 1,
                     new_data, sizeof(new_data), 1);
    run_failure_case(dir, target, old_data, sizeof(old_data) - 1,
                     new_data, sizeof(new_data), 2);

    /* 成功路径 + 二进制内容。 */
    g_file_io_fail_after = (size_t)-1;
    {
        wchar_t err[512];
        unsigned char got[64];
        size_t got_size = 0;
        int rc = file_write_atomic(target, new_data, sizeof(new_data), err, 512);
        CHECK(rc == 0, "二进制写入失败");
        rc = read_all(target, got, sizeof(got), &got_size);
        CHECK(rc == 0 && got_size == sizeof(new_data) &&
                  memcmp(got, new_data, sizeof(new_data)) == 0,
              "二进制内容不一致");
    }
    CHECK(count_files(dir) == 1, "测试目录应只剩目标文件");

    cleanup_dir(dir);
    printf("==========================\n");
    printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
