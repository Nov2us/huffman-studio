/*
 * file_io.h - crash-safe file output.
 *
 * 任务 P0-1：保存文件时必须“要么完整成功，要么保持旧文件不变”。
 * 这个模块不依赖 UI，方便单元测试。
 */
#ifndef HUFFMAN_FILE_IO_H
#define HUFFMAN_FILE_IO_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/*
 * 原子地把 data[0..size) 写到 path。
 *
 * 实现方式：同目录临时文件 -> 写完并 flush -> MoveFileExW 替换目标。
 * 失败时只删除临时文件，绝不删除 path 指向的旧文件。
 *
 * 返回 0 成功，-1 失败；失败原因写入 err（宽字符，可为 NULL）。
 */
int file_write_atomic(const wchar_t *path, const void *data, size_t size,
                      wchar_t *err, size_t err_count);

#ifdef FILE_IO_TEST
/* 测试专用：写到第 N 个字节前强制失败；默认 SIZE_MAX 表示不注入。 */
extern size_t g_file_io_fail_after;
#endif

#endif /* HUFFMAN_FILE_IO_H */
