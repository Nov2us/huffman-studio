/*
 * file_io.c - crash-safe file output.
 *
 * 任务 P0-1 的核心实现。关键顺序：
 *   1. 在目标文件同目录创建唯一临时文件；
 *   2. 写入、FlushFileBuffers、关闭；
 *   3. MoveFileExW(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
 *      原子替换目标；
 *   4. 任何失败只删临时文件，旧目标保持原样。
 *
 * 注意：临时文件必须和目标同目录/同卷；放到 %TEMP% 再 rename 可能变成
 * “复制 + 删除”，不再是原子替换。
 *
 * 调用方：app.c 在压缩/解压完成后调用 file_write_atomic，把整块结果写入
 * 最终路径；本模块不关心内容格式，只保证“要么旧文件完好，要么新文件完整”。
 * 所有接口返回 0 成功、-1 失败，失败原因写入宽字符缓冲区 err。
 */
#include "file_io.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#ifdef FILE_IO_TEST
size_t g_file_io_fail_after = (size_t)-1;
#endif

static volatile LONG g_temp_counter = 0;

/*
 * 把“动作描述 + Win32 错误码”格式化进调用方的宽字符缓冲区。
 * err 可为 NULL；err_count 为 0 时不写入，始终避免越界。
 */
static void set_error(wchar_t *err, size_t err_count, const wchar_t *what,
                      DWORD code)
{
    if (err != NULL && err_count > 0) {
        swprintf(err, err_count, L"%ls（错误码 %lu）。", what,
                 (unsigned long)code);
    }
}

/*
 * 在 path 同目录生成唯一临时文件名，并用 CREATE_NEW 打开。
 * 返回 INVALID_HANDLE_VALUE 时 *out_tmp 为 NULL。
 */
static HANDLE create_temp_beside(const wchar_t *path, wchar_t **out_tmp,
                                 DWORD *out_error)
{
    size_t len = wcslen(path);
    size_t capacity = len + 64;
    int attempt;

    *out_tmp = NULL;
    /* 名字冲突时最多重试 32 次；进程 ID + 原子计数基本保证一次成功。 */
    for (attempt = 0; attempt < 32; ++attempt) {
        wchar_t *tmp = (wchar_t *)malloc(capacity * sizeof(wchar_t));
        HANDLE file;

        if (tmp == NULL) {
            *out_error = ERROR_NOT_ENOUGH_MEMORY;
            return INVALID_HANDLE_VALUE;
        }

        swprintf(tmp, capacity, L"%ls.tmp.%lu.%ld", path,
                 (unsigned long)GetCurrentProcessId(),
                 (long)InterlockedIncrement(&g_temp_counter));

        file = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            *out_tmp = tmp;
            return file;
        }

        *out_error = GetLastError();
        free(tmp);
        if (*out_error != ERROR_FILE_EXISTS &&
            *out_error != ERROR_ALREADY_EXISTS) {
            return INVALID_HANDLE_VALUE;
        }
    }
    return INVALID_HANDLE_VALUE;
}

/*
 * 原子地把 size 字节写入 path。
 * 步骤：同目录建唯一临时文件 → 1 MB 分块 WriteFile → FlushFileBuffers
 *       → 关闭 → MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)。
 * 任意一步失败都只删除临时文件，path 保持原样。
 * data 由调用者持有，本函数只读；path 必须是完整绝对/相对路径而非目录。
 * 返回 0 成功，-1 失败（err 内是中文原因 + 错误码）。
 */
int file_write_atomic(const wchar_t *path, const void *data, size_t size,
                      wchar_t *err, size_t err_count)
{
    wchar_t *tmp = NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD create_error = 0;
    size_t done = 0;

    if (err != NULL && err_count > 0)
        err[0] = 0;
    if (path == NULL || path[0] == 0) {
        set_error(err, err_count, L"输出路径为空", ERROR_INVALID_PARAMETER);
        return -1;
    }
    if (size > 0 && data == NULL) {
        set_error(err, err_count, L"输出数据为空", ERROR_INVALID_PARAMETER);
        return -1;
    }

    file = create_temp_beside(path, &tmp, &create_error);
    if (file == INVALID_HANDLE_VALUE) {
        set_error(err, err_count, L"无法创建临时输出文件", create_error);
        return -1;
    }

    while (done < size) {
        DWORD want = (DWORD)((size - done) > (1u << 20)
                                 ? (1u << 20)
                                 : (size - done));
        DWORD written = 0;

#ifdef FILE_IO_TEST
        /* 测试钩子：模拟写到一半磁盘满/写失败。 */
        if (done >= g_file_io_fail_after) {
            SetLastError(ERROR_WRITE_FAULT);
            goto fail;
        }
        if (g_file_io_fail_after - done < (size_t)want)
            want = (DWORD)(g_file_io_fail_after - done);
#endif

        if (!WriteFile(file, (const unsigned char *)data + done, want,
                       &written, NULL) ||
            written == 0) {
            goto fail;
        }
        done += written;
    }

    if (!FlushFileBuffers(file))
        goto fail;
    if (!CloseHandle(file)) {
        file = INVALID_HANDLE_VALUE;
        goto fail;
    }
    file = INVALID_HANDLE_VALUE;

    /*
     * 目标已存在时 REPLACE_EXISTING 负责替换；WRITE_THROUGH 让重命名
     * 在返回前落盘。若这一步失败，旧目标仍然存在。
     */
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING |
                                  MOVEFILE_WRITE_THROUGH)) {
        goto fail;
    }

    free(tmp);
    return 0;

fail:
    {
        DWORD e = GetLastError();
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
        if (tmp != NULL)
            DeleteFileW(tmp);   /* P0-1：只删临时文件，绝不删 path */
        free(tmp);
        set_error(err, err_count, L"写入输出文件失败", e);
    }
    return -1;
}
