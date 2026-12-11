/*
 * app.c - 应用状态机：文档生命周期、后台任务、批量队列、输入与动画。
 *
 * 绘制在 app_ui.c，这里只管“数据与行为”，分层很干净：
 *
 *   打开文件   read_whole_file -> loaded_build_plain/archive -> Loaded
 *   提交文档   app_commit_document 把 Loaded 移交给 App，再建树/排序/布局
 *   导出       app_compress -> 后台线程 huf_encode + 原子写 -> 完成层
 *   交互       鼠标/键盘 -> dispatch_hit 命中表 -> 具体动作
 *
 * 三条主线索：
 *   1. 所有耗时操作（读 256 MB 文件、编码、写盘）都在 app_job_thread 里跑，
 *      UI 线程只收 WM_APP_JOB_PROGRESS / WM_APP_JOB_DONE 消息，绝不被卡住。
 *   2. 一次拖入多个文件时由 AppBatch 排队，逐个“打开 -> 导出”，
 *      失败不打断后面的文件，最后给一条汇总消息。
 *   3. 命中区（hit）是绘制时顺手登记的矩形，输入时从后往前扫，
 *      所以后画的浮层天然盖住底下的按钮。
 */
#include "app_internal.h"
#include "demo_data.h"
#include "file_io.h"

#include <math.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include <commdlg.h>
#include <shellapi.h>

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------- */

/* 请求重画整帧；无窗口（--render）时 hwnd 为空，直接跳过。 */
void app_invalidate(App *app)
{
    if (app != NULL && app->hwnd != NULL)
        InvalidateRect(app->hwnd, NULL, FALSE);
}

/* 启动 15ms 的动画定时器并立即重画一次。
 * 所有“需要过渡动画”的动作都靠它把循环踢起来，app_tick 里再决定何时停。 */
static void app_start_animation(App *app)
{
    if (app != NULL && app->hwnd != NULL && !app->timer_on) {
        app->last_tick = GetTickCount64();
        app->timer_on = SetTimer(app->hwnd, 1, 15, NULL) != 0;
    }
}

void app_kick(App *app)
{
    app_start_animation(app);
    app_invalidate(app);
}

/* 弹出一条轻提示（底部 toast）。text 最多 255 个 wchar，error 决定配色；
 * 提示存活 3.6 秒，由 app_tick 负责淡出并关掉定时器。 */
void app_toast(App *app, const wchar_t *text, int error)
{
    if (app == NULL || text == NULL || app->headless)
        return;
    wcsncpy(app->toast_text, text, 255);
    app->toast_text[255] = 0;
    app->toast_error = error;
    app->toast_on = 1;
    app->toast_start = GetTickCount64();
    app_kick(app);
}

/* 把核心层返回的 UTF-8 错误文本转成宽字符，供界面显示。
 * 转换失败时输出空串，调用方再回退到自己的中文兜底文案。 */
void app_utf8_to_wide(const char *utf8, wchar_t *out, size_t out_count)
{
    int written;
    if (out == NULL || out_count == 0)
        return;
    out[0] = 0;
    if (utf8 == NULL || utf8[0] == 0)
        return;
    written = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, (int)out_count);
    if (written <= 0)
        out[0] = 0;
}

/* 字节数 -> 人类可读的 B / KB / MB / GB，保留一到两位小数。 */
void app_format_bytes(uint64_t bytes, wchar_t *out, size_t out_count)
{
    if (out_count == 0)
        return;
    if (bytes < 1024)
        swprintf(out, out_count, L"%llu B", (unsigned long long)bytes);
    else if (bytes < 1024ull * 1024ull)
        swprintf(out, out_count, L"%.1f KB", (double)bytes / 1024.0);
    else if (bytes < 1024ull * 1024ull * 1024ull)
        swprintf(out, out_count, L"%.2f MB", (double)bytes / (1024.0 * 1024.0));
    else
        swprintf(out, out_count, L"%.2f GB",
                 (double)bytes / (1024.0 * 1024.0 * 1024.0));
}

/* 千分位格式化（3058 -> 3,058）。缓冲区不够时退化为不带逗号的原始数字。 */
void app_format_count(uint64_t value, wchar_t *out, size_t out_count)
{
    wchar_t digits[32];
    int len, commas, i, j = 0;
    if (out_count == 0)
        return;
    swprintf(digits, 32, L"%llu", (unsigned long long)value);
    len = (int)wcslen(digits);
    commas = (len - 1) / 3;
    if ((size_t)(len + commas + 1) > out_count) {
        wcsncpy(out, digits, out_count - 1);
        out[out_count - 1] = 0;
        return;
    }
    for (i = 0; i < len; ++i) {
        if (i > 0 && (len - i) % 3 == 0)
            out[j++] = L',';
        out[j++] = digits[i];
    }
    out[j] = 0;
}

/* 0..1 的小数 -> "27.4%"，统一保留一位小数。 */
void app_format_pct(double fraction, wchar_t *out, size_t out_count)
{
    if (out_count == 0)
        return;
    swprintf(out, out_count, L"%.1f%%", fraction * 100.0);
}

/* 字节的短标签（表格“字节”列）：可打印字符加引号，
 * 控制字符用 NUL/Tab/LF/CR/SP，其余用两位十六进制。
 * 返回传入的缓冲区，方便直接塞进 swprintf 的参数里。 */
const wchar_t *app_byte_short(unsigned char byte, wchar_t *buf, size_t count)
{
    if (byte >= 33 && byte <= 126) {
        swprintf(buf, count, L"'%c'", (wchar_t)byte);
    } else {
        switch (byte) {
        case 0:  wcsncpy(buf, L"NUL", count); break;
        case 9:  wcsncpy(buf, L"Tab", count); break;
        case 10: wcsncpy(buf, L"LF", count); break;
        case 13: wcsncpy(buf, L"CR", count); break;
        case 32: wcsncpy(buf, L"SP", count); break;
        default: swprintf(buf, count, L"%02X", (unsigned)byte); break;
        }
        buf[count - 1] = 0;
    }
    return buf;
}

/* 字节的“字符”列：同上，但不可打印字节显示成 0xNN 形式，
 * 空格单独写作“空格”，方便和 NUL 区分。 */
const wchar_t *app_byte_char(unsigned char byte, wchar_t *buf, size_t count)
{
    if (byte >= 33 && byte <= 126) {
        swprintf(buf, count, L"'%c'", (wchar_t)byte);
    } else {
        switch (byte) {
        case 0:  wcsncpy(buf, L"NUL", count); break;
        case 9:  wcsncpy(buf, L"Tab", count); break;
        case 10: wcsncpy(buf, L"LF", count); break;
        case 13: wcsncpy(buf, L"CR", count); break;
        case 32: wcsncpy(buf, L"空格", count); break;
        default: swprintf(buf, count, L"0x%02X", (unsigned)byte); break;
        }
        buf[count - 1] = 0;
    }
    return buf;
}

/* ------------------------------------------------------------------------- */
/* Hits                                                                      */
/* ------------------------------------------------------------------------- */

/* 每帧绘制开始时清空命中表，绘制函数随后按实际布局重新登记。 */
void app_hit_clear(App *app)
{
    app->hit_count = 0;
}

/* 登记一个点击热区。表满时写调试输出而不是静默丢弃，
 * 这样漏登记的控件在调试器里能立刻看出来。 */
void app_hit_add(App *app, int id, RectF rect)
{
    if (id == HIT_NONE)
        return;
    if (app->hit_count >= APP_MAX_HITS) {
        /* P3-11：不再静默丢弃，调试时能看到是哪个命中区没登记。 */
        OutputDebugStringW(L"[hits] APP_MAX_HITS reached; click target dropped\n");
        return;
    }
    app->hits[app->hit_count].id = id;
    app->hits[app->hit_count].rect = rect;
    ++app->hit_count;
}

/* 从后往前找第一个包含 (x,y) 的热区：后登记的（浮层、弹窗）优先。 */
int app_hit_at(App *app, float x, float y)
{
    int i;
    for (i = app->hit_count - 1; i >= 0; --i) {
        if (ui_contains(app->hits[i].rect, x, y))
            return app->hits[i].id;
    }
    return HIT_NONE;
}

/* ------------------------------------------------------------------------- */
/* Paths and formatting                                                      */
/* ------------------------------------------------------------------------- */

/* 按最后一个反斜杠或斜杠把路径拆成目录与文件名，两者都做截断保护。 */
static void split_path(const wchar_t *path, wchar_t *dir, size_t dir_count,
                       wchar_t *name, size_t name_count)
{
    const wchar_t *slash = NULL;
    const wchar_t *p;
    size_t len;
    if (dir_count)
        dir[0] = 0;
    if (name_count)
        name[0] = 0;
    if (path == NULL)
        return;
    for (p = path; *p; ++p) {
        if (*p == L'\\' || *p == L'/')
            slash = p;
    }
    if (slash != NULL) {
        len = (size_t)(slash - path);
        if (len >= dir_count)
            len = dir_count ? dir_count - 1 : 0;
        if (dir_count) {
            wcsncpy(dir, path, len);
            dir[len] = 0;
        }
        wcsncpy(name, slash + 1, name_count - 1);
        name[name_count - 1] = 0;
    } else {
        wcsncpy(name, path, name_count - 1);
        name[name_count - 1] = 0;
    }
}

/* 取扩展名并转大写（HUF/TXT）。没有扩展名、或点号出现在目录名里时返回空串；
 * 以点开头的隐藏文件（.gitignore）不算扩展名。 */
static void path_extension(const wchar_t *path, wchar_t *out, size_t count)
{
    const wchar_t *p, *dot = NULL, *slash = NULL;
    size_t i, len = 0;
    if (count == 0)
        return;
    out[0] = 0;
    if (path == NULL)
        return;
    for (p = path; *p; ++p) {
        if (*p == L'\\' || *p == L'/')
            slash = p;
        else if (*p == L'.')
            dot = p;
    }
    if (dot == NULL || (slash != NULL && dot < slash))
        return;
    if (slash != NULL && dot == slash + 1)
        return; /* dotfile such as .gitignore */
    ++dot;
    for (i = 0; dot[i] && len + 1 < count; ++i)
        out[len++] = (wchar_t)towupper(dot[i]);
    out[len] = 0;
}

/* 读文件的最后修改时间，格式化成 "YYYY-MM-DD HH:MM"（本地时区）。
 * 任何一步失败都留空串，界面显示为空而不是乱码。 */
static void path_modified(const wchar_t *path, wchar_t *out, size_t count)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    SYSTEMTIME st;
    FILETIME local;
    if (count == 0)
        return;
    out[0] = 0;
    if (path == NULL || path[0] == 0)
        return;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad))
        return;
    if (!FileTimeToLocalFileTime(&fad.ftLastWriteTime, &local))
        return;
    if (!FileTimeToSystemTime(&local, &st))
        return;
    swprintf(out, count, L"%04d-%02d-%02d %02d:%02d",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
}

/* 生成文件头里的“类型”文字：归档 -> "HUF 归档"，
 * 有扩展名 -> "TXT 文件"，没有扩展名 -> "二进制文件"。 */
static void make_type_text(App *app)
{
    if (app->is_archive)
        wcsncpy(app->type_text, L"HUF 归档", 63);
    else if (app->ext_text[0] == 0)
        wcsncpy(app->type_text, L"二进制文件", 63);
    else
        swprintf(app->type_text, 64, L"%ls 文件", app->ext_text);
    app->type_text[63] = 0;
}

/* ------------------------------------------------------------------------- */
/* Reading and writing files                                                 */
/* ------------------------------------------------------------------------- */

/* 一次性读入整个文件。先看大小再分配，超过 max_bytes（默认 256 MB）直接拒绝；
 * 读取按 1 MB 分块循环，避免单次 ReadFile 的长度上限。
 * 成功返回 0 并把 malloc 的缓冲区交给调用方；失败返回 -1 并写中文 err。 */
static int read_whole_file(const wchar_t *path, uint8_t **out, size_t *out_size,
                           uint64_t max_bytes, wchar_t *err, size_t err_count)
{
    HANDLE file;
    LARGE_INTEGER size;
    uint8_t *data;
    size_t done = 0;
    DWORD chunk;

    if (err_count)
        err[0] = 0;
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        swprintf(err, err_count, L"无法打开文件（错误码 %lu）。",
                 (unsigned long)GetLastError());
        return -1;
    }
    if (!GetFileSizeEx(file, &size)) {
        CloseHandle(file);
        swprintf(err, err_count, L"无法读取文件大小。");
        return -1;
    }
    if (size.QuadPart < 0 || (uint64_t)size.QuadPart > max_bytes) {
        CloseHandle(file);
        swprintf(err, err_count,
                 L"文件超过 %llu MB，当前上限为 %llu MB。",
                 (unsigned long long)((uint64_t)size.QuadPart / (1024u * 1024u)),
                 (unsigned long long)(max_bytes / (1024u * 1024u)));
        return -1;
    }
    data = (uint8_t *)malloc((size_t)(size.QuadPart ? size.QuadPart : 1));
    if (data == NULL) {
        CloseHandle(file);
        swprintf(err, err_count, L"内存不足，无法载入这个文件。");
        return -1;
    }
    while (done < (size_t)size.QuadPart) {
        DWORD want = (DWORD)(((size_t)size.QuadPart - done) > (1u << 20)
                                 ? (1u << 20)
                                 : ((size_t)size.QuadPart - done));
        if (!ReadFile(file, data + done, want, &chunk, NULL) || chunk == 0) {
            CloseHandle(file);
            free(data);
            swprintf(err, err_count, L"读取文件失败（错误码 %lu）。",
                     (unsigned long)GetLastError());
            return -1;
        }
        done += chunk;
    }
    CloseHandle(file);
    *out = data;
    *out_size = (size_t)size.QuadPart;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Tree layout and table ordering                                            */
/* ------------------------------------------------------------------------- */

typedef struct {
    int symbol;
    uint64_t freq;
} OrderItem;

/* 编码表排序：频率从高到低，频率相同按字节值升序，保证结果稳定。 */
static int order_compare(const void *a, const void *b)
{
    const OrderItem *x = (const OrderItem *)a;
    const OrderItem *y = (const OrderItem *)b;
    if (x->freq < y->freq) return 1;
    if (x->freq > y->freq) return -1;
    return x->symbol - y->symbol;
}

/* 生成编码表的显示顺序：只收集出现过的字节，按 order_compare 排序，
 * 结果写进 table_order[]，绘制与复制都以这个顺序为准。 */
void app_table_order_build(App *app)
{
    OrderItem items[256];
    int i, n = 0;
    app->table_count = 0;
    if (!app->tree_valid)
        return;
    for (i = 0; i < 256; ++i) {
        if (app->tree.codes[i].length > 0) {
            items[n].symbol = i;
            items[n].freq = app->tree.freq[i];
            ++n;
        }
    }
    qsort(items, (size_t)n, sizeof(items[0]), order_compare);
    for (i = 0; i < n; ++i)
        app->table_order[i] = items[i].symbol;
    app->table_count = n;
}

/* ------------------------------------------------------------------------- */
/* Document lifecycle                                                        */
/* ------------------------------------------------------------------------- */

/* 加载阶段的临时容器：所有者为 Loaded，成功提交时整体移交给 App。
 * original/archive 通常直接指向 raw 的内部，不能重复释放。 */
typedef struct {
    uint8_t  *raw;
    size_t    raw_size;
    uint8_t  *original;
    size_t    original_size;
    uint8_t  *archive;
    size_t    archive_size;
    HufTree   tree;
    int       tree_valid;
    HufArchive meta;
    int       is_archive;
} Loaded;

/* 释放加载中的文档。original/archive 指向 raw 时不单独释放，
 * 避免同一块内存被 free 两次。 */
static void loaded_release(Loaded *doc)
{
    if (doc == NULL)
        return;
    if (doc->tree_valid)
        huf_tree_free(&doc->tree);
    if (doc->original != NULL && doc->original != doc->raw)
        free(doc->original);
    if (doc->archive != NULL && doc->archive != doc->raw)
        free(doc->archive);
    free(doc->raw);
    memset(doc, 0, sizeof(*doc));
}

static int loaded_build_plain(Loaded *doc, uint8_t *raw, size_t raw_size,
                              char *err, size_t err_count)
{
    doc->raw = raw;
    doc->raw_size = raw_size;
    doc->original = raw;
    doc->original_size = raw_size;
    if (huf_build(doc->original, doc->original_size, &doc->tree,
                  err, err_count) != 0)
        return -1;
    doc->tree_valid = 1;

    /*
     * 任务 P1-3：打开普通文件时只建树，不生成位流。
     *
     * 旧代码为了显示“压缩后大小”调用 huf_encode，256 MB 输入会同时保留
     * 原始数据 + 压缩结果。huf_build 已经算出精确的 archive_bytes，直接
     * 用它显示即可；真正点“压缩为 .huf”时再编码。
     */
    doc->archive = NULL;
    doc->archive_size = (size_t)doc->tree.archive_bytes;

    doc->meta.original_size = doc->original_size;
    doc->meta.archive_bytes = doc->tree.archive_bytes;
    doc->meta.header_bytes = doc->tree.header_bytes;
    doc->meta.payload_bytes = doc->tree.bitstream_bytes;
    doc->meta.symbol_count = (uint16_t)doc->tree.used_count;
    doc->meta.version = HUF_ARCHIVE_VERSION;
    doc->meta.crc32 = huf_crc32(doc->original, doc->original_size);
    return 0;
}

/* 打开 .huf：解析头 -> 校验魔数/CRC -> 解压出原文 -> 用原文重建树。
 * 归档里声明的大小同样受 max_bytes 限制，防止解压炸弹。 */
static int loaded_build_archive(Loaded *doc, uint8_t *raw, size_t raw_size,
                                uint64_t max_bytes, char *err, size_t err_count)
{
    HufArchive check;
    doc->raw = raw;
    doc->raw_size = raw_size;
    doc->archive = raw;
    doc->archive_size = raw_size;
    doc->is_archive = 1;

    if (huf_archive_parse(raw, raw_size, &check, err, err_count) != 0)
        return -1;
    if (check.original_size > max_bytes) {
        snprintf(err, err_count,
                 "归档声明的原始大小为 %llu 字节，超过当前 %llu MB 上限。",
                 (unsigned long long)check.original_size,
                 (unsigned long long)(max_bytes / (1024u * 1024u)));
        return -1;
    }
    /* P1-6：把应用层上限交给核心层，分配内存前校验。 */
    if (huf_decompress(raw, raw_size, (size_t)max_bytes,
                       &doc->original, &doc->original_size,
                       &doc->meta, err, err_count) != 0)
        return -1;
    if (huf_analyze_archive(doc->original, doc->original_size, &doc->meta,
                            &doc->tree, err, err_count) != 0)
        return -1;
    doc->tree_valid = 1;
    return 0;
}

/* 清空当前文档：释放树、原始数据、归档数据与布局，并把所有与文档相关的
 * 显示字段复位（文件名、路径、大小、滚动位置、缩放、标签页）。 */
static void app_clear_document(App *app)
{
    if (app->tree_valid)
        huf_tree_free(&app->tree);
    if (app->original != NULL && app->original != app->raw)
        free(app->original);
    if (app->archive != NULL && app->archive != app->raw)
        free(app->archive);
    free(app->raw);
    app->raw = NULL;
    app->original = NULL;
    app->archive = NULL;
    app->raw_size = app->original_size = app->archive_size = 0;
    app->tree_valid = 0;
    app->is_archive = 0;
    app->is_demo = 0;
    memset(&app->meta, 0, sizeof(app->meta));
    app->tree_node_count = 0;
    app->tree_dragging = 0;
    app->tree_preview = -1;
    app->tree_preview_strength = 0.0f;
    app->tree_orbit = 0;
    app->tree_presentation = 0;
    app->tree_fit_scale = 0;
    app->table_count = 0;
    app->table_scroll = 0;
    app->tree_hover = -1;
    app->tree_selected = -1;
    app->tree_fit = 1;
    app->tree_scale = 0;
    app->tree_pan_x = 0;
    app->tree_pan_y = 0;
    app->path[0] = 0;
    app->name[0] = 0;
    app->dir[0] = 0;
    app->size_text[0] = 0;
    app->modified_text[0] = 0;
    app->type_text[0] = 0;
    app->ext_text[0] = 0;
    app->file_size = 0;
    app->tab = 0;
    app->tab_pos = 0;
    app->donut_t = 0;
    app->modal = 0;
    app->workbench = 1;
    app->about = 0;
}

/* 把加载结果提交为“当前文档”：先清空旧文档，再整体接管 Loaded 的缓冲区
 * 和树（所有权转移），随后补全显示信息、建表序、建树布局并启动动画。
 * demo=1 时不写磁盘路径，标题用 display_name。 */
static void app_commit_document(App *app, Loaded *doc, const wchar_t *path,
                                const wchar_t *display_name, int demo)
{
    app_clear_document(app);

    app->raw = doc->raw;
    app->raw_size = doc->raw_size;
    app->original = doc->original;
    app->original_size = doc->original_size;
    app->archive = doc->archive;
    app->archive_size = doc->archive_size;
    app->tree = doc->tree;
    app->tree_valid = doc->tree_valid;
    app->meta = doc->meta;
    app->is_archive = doc->is_archive;
    app->is_demo = demo;
    app->file_size = doc->raw_size;
    app->tree_fit = 1;
    app->tree_scale = 0;
    app->tree_pan_x = 0;
    app->tree_pan_y = 0;
    app->modal = 0;
    app->about = 0;
    app->workbench = 0;
    app->tab = 0;
    app->tab_pos = 0;
    app->donut_t = 0;
    app->table_scroll = 0;

    if (demo) {
        wcsncpy(app->name, display_name ? display_name : L"树冠演示.bin", 511);
        app->name[511] = 0;
        wcsncpy(app->modified_text, L"内置示例", 63);
        path_extension(app->name, app->ext_text, 32);
        app->path[0] = 0;
        app->dir[0] = 0;
    } else {
        wcsncpy(app->path, path ? path : L"", 32767);
        app->path[32767] = 0;
        split_path(app->path, app->dir, 32768, app->name, 512);
        if (app->name[0] == 0)
            wcsncpy(app->name, L"未命名文件", 511);
        path_extension(app->name, app->ext_text, 32);
        path_modified(app->path, app->modified_text, 64);
    }
    make_type_text(app);
    app_format_bytes(app->file_size, app->size_text, 64);

    app_table_order_build(app);
    app_tree_layout_build(app);

    memset(doc, 0, sizeof(*doc));
    if (app->headless) {
        app->donut_t = 1.0f;
        app->tab_pos = (float)app->tab;
        app->modal_t = (float)(app->modal ? 1 : 0);
    }
    app_kick(app);
}

/* 同步打开文件，只在无窗口模式（--render / 测试）下使用。
 * 有窗口时走 app_start_job() 的异步路径，避免大文件卡住消息循环。
 * 返回 1 表示已提交文档，0 表示失败（错误已通过 toast 显示）。 */
static int app_load_path_sync(App *app, const wchar_t *path)
{
    uint8_t *raw = NULL;
    size_t raw_size = 0;
    wchar_t werr[512];
    char err[512] = {0};
    Loaded doc;
    int treat_archive;
    wchar_t ext[32];

    if (read_whole_file(path, &raw, &raw_size, app->max_bytes,
                        werr, 512) != 0) {
        app_toast(app, werr, 1);
        return 0;
    }
    path_extension(path, ext, 32);
    treat_archive = (raw_size >= 4 && memcmp(raw, HUF_ARCHIVE_MAGIC, 4) == 0) ||
                    _wcsicmp(ext, L"HUF") == 0;

    memset(&doc, 0, sizeof(doc));
    if (treat_archive) {
        if (loaded_build_archive(&doc, raw, raw_size, app->max_bytes,
                                 err, sizeof(err)) != 0) {
            loaded_release(&doc);
            app_utf8_to_wide(err, werr, 512);
            if (werr[0] == 0)
                wcsncpy(werr, L"不是有效的 Huffman 归档。", 511);
            app_toast(app, werr, 1);
            return 0;
        }
    } else {
        if (loaded_build_plain(&doc, raw, raw_size, err, sizeof(err)) != 0) {
            loaded_release(&doc);
            app_utf8_to_wide(err, werr, 512);
            if (werr[0] == 0)
                wcsncpy(werr, L"无法对这个文件进行编码。", 511);
            app_toast(app, werr, 1);
            return 0;
        }
    }

    app_commit_document(app, &doc, path, NULL, 0);
    if (app->is_archive) {
        wchar_t msg[640], original_text[64];
        app_format_bytes((uint64_t)app->original_size, original_text, 64);
        swprintf(msg, 640, L"已校验 HUF 归档 · CRC32 通过 · 原始大小 %ls",
                 original_text);
        app_toast(app, msg, 0);
    } else {
        wchar_t msg[640], packed[64];
        app_format_bytes((uint64_t)app->archive_size, packed, 64);
        swprintf(msg, 640, L"编码完成 · %ls · 压缩后 %ls", app->type_text, packed);
        app_toast(app, msg, 0);
    }
    return 1;
}

/* ------------------------------------------------------------------------- */
/* P0-2: background jobs                                                     */
/* ------------------------------------------------------------------------- */

/* 后台处理文件读取、编解码或内置示例。 */
typedef enum {
    APP_JOB_OPEN = 1,
    APP_JOB_COMPRESS,
    APP_JOB_DECOMPRESS,
    APP_JOB_DEMO
} AppJobKind;

/* 一个后台任务的全部输入输出。由 UI 线程 malloc，worker 填结果，
 * 结束后在 app_job_done 里统一释放；路径用固定数组避免跨线程管理字符串。 */
typedef struct {
    App           *app;
    int            kind;
    wchar_t        path[32768];
    wchar_t        out[32768];
    int            pending_action; /* 0 none, 1 compress, 2 decompress */
    Loaded         doc;            /* APP_JOB_OPEN result                  */
    uint8_t       *archive;        /* APP_JOB_COMPRESS result              */
    size_t         archive_size;
    int            ok;
    wchar_t        err[512];
} AppJob;

/* P2-7：一次拖入多个文件时的队列。 */
/* 批量队列：一份路径列表 + 当前进度。phase 0 表示正在“打开”，
 * phase 1 表示已经打开、正在“导出”，两个阶段共用同一个 worker 通道。 */
typedef struct {
    wchar_t      **paths;
    int            count;
    int            index;
    int            zone;       /* 0 auto, 1 compress, 2 decompress */
    int            action;     /* action for the current path      */
    int            phase;      /* 0 opening, 1 writing             */
    int            success;
    int            current_compressed;
    int            failed;
    int            cancelled;
    wchar_t        first_error[512];
} AppBatch;

/* 释放 worker 的产物（文档缓冲区或归档字节），可重复调用。 */
static void job_release(AppJob *job)
{
    if (job == NULL)
        return;
    loaded_release(&job->doc);
    free(job->archive);
    job->archive = NULL;
}

/* 上报进度：先写原子变量给 UI 线程读，再 PostMessage 触发重绘。
 * 用 PostMessage 而不是 SendMessage，worker 永远不会被 UI 阻塞。 */
static void job_report(AppJob *job, int percent)
{
    App *app = job->app;
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    InterlockedExchange(&app->job_progress, percent);
    if (app->hwnd != NULL)
        PostMessageW(app->hwnd, WM_APP_JOB_PROGRESS, (WPARAM)percent, 0);
}

/* 非阻塞地检查取消事件，worker 在几个关键点之间调用它。 */
static int job_is_cancelled(AppJob *job)
{
    return WaitForSingleObject(job->app->job_cancel, 0) == WAIT_OBJECT_0;
}

/* 记录宽字符错误文本，NULL 时给一句通用兜底。 */
static void job_set_error(AppJob *job, const wchar_t *message)
{
    wcsncpy(job->err, message != NULL ? message : L"操作失败。", 511);
    job->err[511] = 0;
}

/* 核心层返回 UTF-8 错误，这里转成宽字符；转不出来才用 fallback。 */
static void job_set_error_narrow(AppJob *job, const char *message,
                                 const wchar_t *fallback)
{
    job->err[0] = 0;
    if (message != NULL && message[0] != 0)
        app_utf8_to_wide(message, job->err, 512);
    if (job->err[0] == 0)
        job_set_error(job, fallback);
    else
        job->err[511] = 0;
}

/* Built-in data follows the same analysis path as a file read from disk.
 * Each complete page has the same byte histogram; the file cap is in MiB. */
static int load_demo_data(App *app, Loaded *doc, AppJob *job, char *err, size_t err_count)
{
    size_t size = app->max_bytes < DEMO_DATA_BYTES ? (size_t)app->max_bytes : DEMO_DATA_BYTES;
    uint8_t *raw = (uint8_t *)malloc(size);
    if (raw == NULL) {
        snprintf(err, err_count, "内存不足，无法准备演示数据。");
        return -1;
    }
    demo_fill_page(raw);
    for (size_t offset = DEMO_PAGE_BYTES; offset < size; offset += DEMO_PAGE_BYTES) {
        if (job != NULL && offset % (16u * DEMO_PAGE_BYTES) == 0) {
            if (job_is_cancelled(job)) {
                free(raw);
                return -1;
            }
            job_report(job, 5 + (int)(offset * 25u / size));
        }
        memcpy(raw + offset, raw, DEMO_PAGE_BYTES);
    }
    if (job != NULL)
        job_report(job, 36);
    return loaded_build_plain(doc, raw, size, err, err_count);
}

static void commit_demo_data(App *app, Loaded *doc)
{
    app_commit_document(app, doc, NULL, L"树冠演示.bin", 1);
    app_set_tab(app, 1);
}

/* 后台线程主体。
 *
 * OPEN：读文件 -> 判断是归档还是普通文件 -> 建 Loaded -> 用 PostMessage
 *       把“完成”交给 UI 线程提交（提交必须在 UI 线程做，因为要动 App）。
 * COMPRESS：优先复用 app->archive（之前保存过），否则现编码，再原子写盘。
 * DECOMPRESS：原文早已在内存里（打开归档时解压过），这里只做原子写盘。
 *
 * 每个阶段之间检查取消；线程结束时总是 PostMessage(WM_APP_JOB_DONE)，
 * UI 线程在 app_job_done 里 join 它，保证之后再无并发访问。 */
static unsigned __stdcall app_job_thread(void *param)
{
    AppJob *job = (AppJob *)param;
    App *app = job->app;
    wchar_t werr[512] = {0};
    char nerr[512] = {0};

    if (job->kind == APP_JOB_DEMO) {
        int rc;
        job_report(job, 5);
        rc = load_demo_data(app, &job->doc, job, nerr, sizeof(nerr));
        if (job_is_cancelled(job))
            job_set_error(job, L"已取消。");
        else if (rc != 0)
            job_set_error_narrow(job, nerr, L"无法生成示例数据。");
        else {
            job->ok = 1;
            job_report(job, 100);
        }
        goto finished;
    }

    if (job->kind == APP_JOB_OPEN) {
        uint8_t *raw = NULL;
        size_t raw_size = 0;
        Loaded doc;
        int treat_archive;
        wchar_t ext[32];

        job_report(job, 5);
        if (read_whole_file(job->path, &raw, &raw_size, app->max_bytes,
                            werr, 512) != 0) {
            job_set_error(job, werr);
            goto finished;
        }
        if (job_is_cancelled(job)) {
            free(raw);
            job_set_error(job, L"已取消。");
            goto finished;
        }

        job_report(job, 30);
        path_extension(job->path, ext, 32);
        treat_archive =
            (raw_size >= 4 && memcmp(raw, HUF_ARCHIVE_MAGIC, 4) == 0) ||
            _wcsicmp(ext, L"HUF") == 0;

        memset(&doc, 0, sizeof(doc));
        if (treat_archive) {
            if (loaded_build_archive(&doc, raw, raw_size, app->max_bytes,
                                     nerr, sizeof(nerr)) != 0) {
                loaded_release(&doc);
                job_set_error_narrow(job, nerr,
                                     L"不是有效的 Huffman 归档。");
                goto finished;
            }
        } else {
            if (loaded_build_plain(&doc, raw, raw_size, nerr,
                                   sizeof(nerr)) != 0) {
                loaded_release(&doc);
                job_set_error_narrow(job, nerr,
                                     L"无法对这个文件进行编码。");
                goto finished;
            }
        }

        if (job_is_cancelled(job)) {
            loaded_release(&doc);
            job_set_error(job, L"已取消。");
            goto finished;
        }

        job->doc = doc;
        job->ok = 1;
        job_report(job, 100);
        goto finished;
    }

    if (job->kind == APP_JOB_COMPRESS) {
        uint8_t *data = app->archive;
        size_t data_size = app->archive_size;

        job_report(job, 10);
        if (data == NULL) {
            if (huf_encode(&app->tree, app->original, app->original_size,
                           &job->archive, &job->archive_size,
                           nerr, sizeof(nerr)) != 0) {
                job_set_error_narrow(job, nerr, L"编码失败。");
                goto finished;
            }
            data = job->archive;
            data_size = job->archive_size;
        }

        job_report(job, 70);
        if (job_is_cancelled(job)) {
            job_set_error(job, L"已取消。");
            goto finished;
        }
        if (file_write_atomic(job->out, data, data_size, werr, 512) != 0) {
            job_set_error(job, werr);
            goto finished;
        }

        job->archive_size = data_size;
        job->ok = 1;
        job_report(job, 100);
        goto finished;
    }

    if (job->kind == APP_JOB_DECOMPRESS) {
        job_report(job, 10);
        if (job_is_cancelled(job)) {
            job_set_error(job, L"已取消。");
            goto finished;
        }
        if (file_write_atomic(job->out, app->original, app->original_size,
                              werr, 512) != 0) {
            job_set_error(job, werr);
            goto finished;
        }
        job->ok = 1;
        job_report(job, 100);
        goto finished;
    }

    job_set_error(job, L"未知的后台任务。");

finished:
    if (!job->ok && job->err[0] == 0)
        job_set_error(job, L"操作失败。");
    if (app->hwnd != NULL)
        PostMessageW(app->hwnd, WM_APP_JOB_DONE, 0, 0);
    return 0;
}

/* 取路径最后一段，用于进度层显示“正在处理 xxx”。 */
static const wchar_t *job_file_name(const wchar_t *path)
{
    const wchar_t *name = path;
    const wchar_t *p;
    if (path == NULL)
        return L"";
    for (p = path; *p != 0; ++p) {
        if (*p == L'\\' || *p == L'/')
            name = p + 1;
    }
    return name;
}

/* 启动一个后台任务并立刻返回：
 * 返回 1 表示已启动，0 表示当前有任务在跑（调用方自己提示），
 * -1 表示资源不足（已 toast）。pending_action 让“拖入即压缩/解压”在
 * 打开完成后再接着走一步。 */
static int app_start_job(App *app, int kind, const wchar_t *path,
                         const wchar_t *out, int pending_action)
{
    AppJob *job;
    uintptr_t thread;
    const wchar_t *detail;

    if (app == NULL || app->job_busy || app->hwnd == NULL)
        return 0;

    job = (AppJob *)calloc(1, sizeof(*job));
    if (job == NULL) {
        app_toast(app, L"内存不足，无法启动后台任务。", 1);
        return -1;
    }
    job->app = app;
    job->kind = kind;
    job->pending_action = pending_action;
    if (path != NULL) {
        wcsncpy(job->path, path, 32767);
        job->path[32767] = 0;
    }
    if (out != NULL) {
        wcsncpy(job->out, out, 32767);
        job->out[32767] = 0;
    }

    app->job_cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (app->job_cancel == NULL) {
        free(job);
        app_toast(app, L"无法创建取消事件。", 1);
        return -1;
    }

    app->job = job;
    app->job_busy = 1;
    app->job_kind = kind;
    app->job_pending_action = pending_action;
    InterlockedExchange(&app->job_progress, 0);
    InterlockedExchange(&app->job_cancelled, 0);
    app->hover = HIT_NONE;
    app->pressed = HIT_NONE;

    if (kind == APP_JOB_OPEN) {
        wcsncpy(app->job_title, L"正在读取并建立编码树…", 63);
        detail = job_file_name(path);
    } else if (kind == APP_JOB_DEMO) {
        wcsncpy(app->job_title, L"正在准备树冠演示…", 63);
        detail = L"生成样本并计算编码";
    } else if (kind == APP_JOB_COMPRESS) {
        wcsncpy(app->job_title, L"正在编码并写入归档…", 63);
        detail = job_file_name(out);
    } else {
        wcsncpy(app->job_title, L"正在还原并写入文件…", 63);
        detail = job_file_name(out);
    }
    app->job_title[63] = 0;
    swprintf(app->job_detail, 160, L"%ls", detail != NULL ? detail : L"");
    app->job_detail[159] = 0;

    thread = _beginthreadex(NULL, 0, app_job_thread, job, 0, NULL);
    if (thread == 0) {
        CloseHandle(app->job_cancel);
        app->job_cancel = NULL;
        app->job = NULL;
        app->job_busy = 0;
        free(job);
        app_toast(app, L"无法启动后台线程。", 1);
        return -1;
    }
    app->job_thread = (HANDLE)thread;
    app_kick(app);
    return 1;
}

/* WC_APP_JOB_PROGRESS 的处理入口：只重画，不做别的（进度值由 worker 写）。 */
void app_job_progress(App *app)
{
    if (app != NULL && app->job_busy)
        app_invalidate(app);
}

/* 请求取消：置标志、SetEvent 唤醒 worker，并同步更新进度层文案。
 * 批量模式还会把队列标记为取消，避免当前文件结束后又启动下一个。 */
void app_cancel_job(App *app)
{
    if (app == NULL || !app->job_busy || app->job_cancel == NULL)
        return;
    if (app->batch != NULL)
        ((AppBatch *)app->batch)->cancelled = 1;
    InterlockedExchange(&app->job_cancelled, 1);
    SetEvent(app->job_cancel);
    wcsncpy(app->job_detail, L"正在取消，请稍候…", 159);
    app->job_detail[159] = 0;
    app_kick(app);
}

static void app_batch_handle_done(App *app, AppJob *job);
static void app_batch_free(AppBatch *batch);

/* 保存成功后接管压缩结果，后续另存时可以直接复用归档。 */
static void app_commit_archive(App *app, AppJob *job)
{
    if (job->archive == NULL)
        return;
    free(app->archive);
    app->archive = job->archive;
    app->archive_size = job->archive_size;
    job->archive = NULL;
    app->meta.archive_bytes = app->archive_size;
    app->meta.payload_bytes = app->tree.bitstream_bytes;
}

static void app_show_compressed_tree(App *app)
{
    if (app->tree_node_count == 0)
        return;
    app_tree_reset_camera(app);
    app_set_tab(app, 1);
    app->tree_orbit = 1;
}

/* 后台任务完成的统一收口（UI 线程）。
 *
 * 1) join worker、关掉取消事件，此后 App 不再被 worker 触碰；
 * 2) 批量模式把控制权交给 app_batch_handle_done；
 * 3) 单任务按 kind 落地：打开则提交文档，压缩则接管归档字节，
 *    解压则弹出“解压完成”层（6 秒后自动收起）；
 * 4) 失败/取消只弹 toast，绝不改动原文件（写盘是原子的）。 */
void app_job_done(App *app)
{
    AppJob *job;
    int kind;
    int pending;
    int ok;
    int cancelled;

    if (app == NULL || app->job == NULL)
        return;
    job = (AppJob *)app->job;
    app->job = NULL;

    /* worker 在 PostMessage 之后马上返回；这里 join 保证不再访问 App。 */
    if (app->job_thread != NULL) {
        WaitForSingleObject(app->job_thread, INFINITE);
        CloseHandle(app->job_thread);
        app->job_thread = NULL;
    }
    if (app->job_cancel != NULL) {
        CloseHandle(app->job_cancel);
        app->job_cancel = NULL;
    }

    app->job_busy = 0;
    kind = job->kind;
    pending = job->pending_action;
    ok = job->ok;
    cancelled = (int)InterlockedCompareExchange(&app->job_cancelled, 0, 0);

    if (app->batch != NULL) {
        /*
         * P2-7：批量队列自己决定下一步。先清掉当前任务的进度，
         * 再让 batch handler 启动下一项；它会把 job_busy 重新置 1。
         */
        InterlockedExchange(&app->job_progress, 0);
        InterlockedExchange(&app->job_cancelled, 0);
        app_batch_handle_done(app, job);
        job_release(job);
        free(job);
        app_kick(app);
        return;
    }

    if (ok && kind == APP_JOB_DEMO && cancelled)
        ok = 0;
    if (ok) {
        if (kind == APP_JOB_DEMO) {
            commit_demo_data(app, &job->doc);
        } else if (kind == APP_JOB_OPEN) {
            app_commit_document(app, &job->doc, job->path, NULL, 0);
            if (app->is_archive) {
                wchar_t msg[640], original_text[64];
                app_format_bytes((uint64_t)app->original_size,
                                 original_text, 64);
                swprintf(msg, 640,
                         L"已校验 HUF 归档 · CRC32 通过 · 原始大小 %ls",
                         original_text);
                app_toast(app, msg, 0);
            } else {
                wchar_t msg[640], packed[64];
                app_format_bytes((uint64_t)app->archive_size, packed, 64);
                swprintf(msg, 640, L"编码完成 · %ls · 压缩后 %ls",
                         app->type_text, packed);
                app_toast(app, msg, 0);
            }
        } else if (kind == APP_JOB_COMPRESS) {
            wchar_t packed[64], msg[640];
            app_commit_archive(app, job);
            app_show_compressed_tree(app);
            app_format_bytes((uint64_t)app->archive_size, packed, 64);
            swprintf(msg, 640, app->tree_orbit ?
                     L"压缩完成 · %ls · 空格暂停环绕" : L"压缩完成 · 已写入 %ls", packed);
            app_toast(app, msg, 0);
        } else {
            wcsncpy(app->modal_out_path, job->out, 32767);
            app->modal_out_path[32767] = 0;
            app->modal_out_size = (uint64_t)app->original_size;
            app->modal = 3;
            app->modal_t = app->headless ? 1.0f : 0.0f;
            /* 完成层 6 秒后自动收起：用户不必再手动找关闭按钮。 */
            app->modal_close_at =
                app->headless ? 0 : GetTickCount64() + 6000;
        }
    } else {
        if (cancelled) {
            app_toast(app, L"已取消，原文件未改动。", 0);
        } else {
            app_toast(app, job->err[0] ? job->err : L"操作失败。", 1);
        }
    }

    job_release(job);
    free(job);
    InterlockedExchange(&app->job_progress, 0);
    InterlockedExchange(&app->job_cancelled, 0);
    app->job_pending_action = 0;
    app->hover = HIT_NONE;
    app->pressed = HIT_NONE;
    app_kick(app);

    /* 拖入文件时，打开成功后继续执行压缩/解压。 */
    if (ok && kind == APP_JOB_OPEN && pending != 0) {
        if (pending == 1)
            app_compress(app);
        else
            app_decompress(app);
    }
}

/* ------------------------------------------------------------------------- */
/* P2-7: batch queue                                                         */
/* ------------------------------------------------------------------------- */

/* 释放批量队列及其拷贝的路径字符串。 */
static void app_batch_free(AppBatch *batch)
{
    int i;
    if (batch == NULL)
        return;
    if (batch->paths != NULL) {
        for (i = 0; i < batch->count; ++i)
            free(batch->paths[i]);
        free(batch->paths);
    }
    free(batch);
}

/* 判断路径是否存在，用于自动起名时避开重名。 */
static int batch_path_exists(const wchar_t *path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

/*
 * 批量模式的输出不加保存对话框：
 *   压缩 -> 源文件.huf；重名时 source (2).huf
 *   解压 -> 去掉 .huf；重名时 name (2)
 * 这样拖 10 个文件不会弹 10 次保存框。
 */
static void batch_output_path(const wchar_t *source, int action,
                              wchar_t *out, size_t count)
{
    int n;
    if (action == 1) {
        for (n = 1; n < 1000; ++n) {
            if (n == 1)
                swprintf(out, count, L"%ls.huf", source);
            else
                swprintf(out, count, L"%ls (%d).huf", source, n);
            if (!batch_path_exists(out))
                return;
        }
    } else {
        wchar_t base[32768];
        size_t len;
        wcsncpy(base, source, 32767);
        base[32767] = 0;
        len = wcslen(base);
        if (len > 4 && _wcsicmp(base + len - 4, L".huf") == 0)
            base[len - 4] = 0;
        if (base[0] == 0)
            wcscpy(base, L"decompressed");
        for (n = 1; n < 1000; ++n) {
            if (n == 1)
                swprintf(out, count, L"%ls", base);
            else
                swprintf(out, count, L"%ls (%d)", base, n);
            if (!batch_path_exists(out))
                return;
        }
        swprintf(out, count, L"%ls.out", base);
    }
}

/* 决定一个路径在批量模式下该做什么：1 压缩、2 解压、0 跳过。
 * zone 是拖放区域（1 压缩区 / 2 解压区 / 0 自动），
 * 区域与文件类型冲突时返回 0 并计为失败。 */
static int batch_action_for(const wchar_t *path, int zone)
{
    wchar_t ext[32];
    int is_huf;
    path_extension(path, ext, 32);
    is_huf = _wcsicmp(ext, L"HUF") == 0;
    if (zone == 1)
        return is_huf ? 0 : 1;
    if (zone == 2)
        return is_huf ? 2 : 0;
    return is_huf ? 2 : 1;
}

/* 刷新进度层标题，例如“批量压缩 3/10 · 第 3/10 个 · a.txt”。 */
static void app_batch_update_title(App *app)
{
    AppBatch *batch = (AppBatch *)app->batch;
    const wchar_t *name;
    if (batch == NULL || batch->index < 0 || batch->index >= batch->count)
        return;
    swprintf(app->job_title, 64, L"批量%ls %d/%d",
             batch->action == 1 ? L"压缩" : L"解压",
             batch->index + 1, batch->count);
    app->job_title[63] = 0;
    name = job_file_name(batch->paths[batch->index]);
    swprintf(app->job_detail, 160, L"第 %d/%d 个 · %ls",
             batch->index + 1, batch->count, name);
    app->job_detail[159] = 0;
}

/* 结束批量任务：汇总成功/失败数量（失败时带上第一条错误），
 * 释放队列并把 job_busy 复位。 */
static void app_batch_finish(App *app, int cancelled)
{
    AppBatch *batch = (AppBatch *)app->batch;
    wchar_t msg[640];
    int success;
    int failed;

    if (batch == NULL)
        return;
    success = batch->success;
    failed = batch->failed;

    if (cancelled || batch->cancelled) {
        swprintf(msg, 640, L"批量任务已取消：成功 %d 个，失败 %d 个。",
                 success, failed);
    } else if (failed > 0) {
        swprintf(msg, 640, L"批量完成：成功 %d 个，失败 %d 个。%ls",
                 success, failed,
                 batch->first_error[0] ? batch->first_error : L"");
    } else {
        swprintf(msg, 640, L"批量完成：%d 个文件全部成功。", success);
    }

    if (!cancelled && !batch->cancelled && batch->current_compressed)
        app_show_compressed_tree(app);
    app->batch = NULL;
    app_batch_free(batch);
    app->job_busy = 0;
    app->job = NULL;
    app_toast(app, msg, 0);
    app_kick(app);
}

/* 推进到下一个文件：跳过类型不匹配的条目，为当前文件启动 OPEN 任务。
 * 全部处理完就收尾。 */
static void app_batch_next(App *app)
{
    AppBatch *batch = (AppBatch *)app->batch;

    if (batch == NULL)
        return;
    if (batch->cancelled) {
        app_batch_finish(app, 1);
        return;
    }

    while (batch->index < batch->count) {
        const wchar_t *path = batch->paths[batch->index];
        int action = batch_action_for(path, batch->zone);
        int rc;

        if (action == 0) {
            ++batch->failed;
            if (batch->first_error[0] == 0)
                wcsncpy(batch->first_error,
                        L"有文件类型与拖放区域不匹配。", 511);
            ++batch->index;
            continue;
        }

        batch->action = action;
        batch->phase = 0;
        rc = app_start_job(app, APP_JOB_OPEN, path, NULL, 0);
        if (rc != 1) {
            ++batch->failed;
            if (batch->first_error[0] == 0)
                wcsncpy(batch->first_error, L"无法启动后台任务。", 511);
            ++batch->index;
            continue;
        }
        app_batch_update_title(app);
        return;
    }

    app_batch_finish(app, 0);
}

/* 批量队列的状态推进：
 * 打开失败 -> 记失败、下一个；
 * 打开成功 -> 提交文档、算输出名、启动 COMPRESS/DECOMPRESS；
 * 写盘完成 -> 记成功、下一个。 */
static void app_batch_handle_done(App *app, AppJob *job)
{
    AppBatch *batch = (AppBatch *)app->batch;

    if (batch == NULL)
        return;

    if (batch->cancelled) {
        app_batch_finish(app, 1);
        return;
    }

    if (!job->ok) {
        ++batch->failed;
        if (batch->first_error[0] == 0) {
            wcsncpy(batch->first_error,
                    job->err[0] ? job->err : L"操作失败。", 511);
            batch->first_error[511] = 0;
        }
        ++batch->index;
        app_batch_next(app);
        return;
    }

    if (job->kind == APP_JOB_OPEN) {
        wchar_t out[32768];

        app_commit_document(app, &job->doc, job->path, NULL, 0);
        batch->current_compressed = 0;
        batch->phase = 1;
        batch_output_path(job->path, batch->action, out, 32768);

        if (batch->action == 1)
            app_compress_to_path(app, out);
        else
            app_decompress_to_path(app, out);

        if (!app->job_busy) {
            ++batch->failed;
            if (batch->first_error[0] == 0)
                wcsncpy(batch->first_error, L"无法启动写入任务。", 511);
            ++batch->index;
            app_batch_next(app);
            return;
        }
        app_batch_update_title(app);
        return;
    }

    if (job->kind == APP_JOB_COMPRESS) {
        app_commit_archive(app, job);
        batch->current_compressed = 1;
    }
    ++batch->success;
    ++batch->index;
    app_batch_next(app);
}

/* 建立批量队列并启动第一项。路径会逐个 _wcsdup 拷走，
 * 调用方随后可以立即释放自己的数组。 */
static void app_batch_start(App *app, const wchar_t **paths, int count, int zone)
{
    AppBatch *batch;
    int i;

    if (app == NULL || paths == NULL || count <= 0)
        return;
    if (app->job_busy || app->batch != NULL) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }

    batch = (AppBatch *)calloc(1, sizeof(*batch));
    if (batch == NULL)
        return;
    batch->paths = (wchar_t **)calloc((size_t)count, sizeof(wchar_t *));
    if (batch->paths == NULL) {
        free(batch);
        return;
    }
    batch->count = count;
    batch->zone = zone;
    for (i = 0; i < count; ++i) {
        batch->paths[i] = _wcsdup(paths[i]);
        if (batch->paths[i] == NULL) {
            batch->count = i;
            app_batch_free(batch);
            app_toast(app, L"内存不足，无法创建批量队列。", 1);
            return;
        }
    }

    app->batch = batch;
    app->job_busy = 0;
    app_batch_next(app);
}

/* 打开路径的统一入口：有窗口走异步任务，无窗口（--render/测试）走同步。 */
static void app_open_path_ex(App *app, const wchar_t *path, int pending_action)
{
    if (app == NULL || path == NULL || path[0] == 0)
        return;
    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (app->headless) {
        /* 无窗口渲染/测试保持同步，行为可预测。 */
        app_load_path_sync(app, path);
        return;
    }
    app_start_job(app, APP_JOB_OPEN, path, NULL, pending_action);
}

/* 打开路径（不做后续动作）。 */
void app_open_path(App *app, const wchar_t *path)
{
    app_open_path_ex(app, path, 0);
}

/* 打开文件对话框。mode：0 任意文件，1 只收 .huf，2 只收普通文件。
 * 压缩/解压两种模式允许多选；多选返回值是“目录\0文件1\0文件2\0\0”，
 * 这里把它拆成完整路径数组后交给批量队列。 */
static void open_file_dialog(App *app, int mode)
{
    OPENFILENAMEW ofn;
    wchar_t file[65536];
    static const wchar_t all_filter[] =
        L"支持的文件\0*.huf;*.txt;*.md;*.c;*.h;*.cpp;*.csv;*.json;*.xml;*.log;*.ini\0"
        L"HUF 归档\0*.huf\0所有文件\0*.*\0\0";
    static const wchar_t huf_filter[] =
        L"Huffman 归档\0*.huf\0所有文件\0*.*\0\0";
    static const wchar_t plain_filter[] =
        L"要压缩的文件\0*.*\0文本文件\0*.txt;*.md;*.c;*.h;*.cpp;*.csv;*.json;*.xml;*.log\0"
        L"所有文件\0*.*\0\0";
    int archive_only = (mode == 1);

    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (app->hwnd == NULL)
        return;
    memset(file, 0, sizeof(file));
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = app->hwnd;
    ofn.lpstrFilter = archive_only ? huf_filter
                                   : (mode == 2 ? plain_filter : all_filter);
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file;
    ofn.nMaxFile = 65536;
    ofn.lpstrTitle = archive_only ? L"选择要解压的 HUF 归档"
                                  : (mode == 2 ? L"选择要压缩的文件"
                                               : L"打开文件");
    ofn.lpstrInitialDir = app->dir[0] ? app->dir : NULL;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                OFN_NOCHANGEDIR;
    /* P2-7：压缩/解压对话框允许一次选多个；普通“打开”仍保持单选。 */
    if (mode == 1 || mode == 2)
        ofn.Flags |= OFN_ALLOWMULTISELECT;

    if (GetOpenFileNameW(&ofn)) {
        size_t first_len = wcslen(file);
        wchar_t ext[32];

        /*
         * 多选时 Windows 返回 "目录\0文件1\0文件2\0\0"；
         * 单选时返回完整路径，file[first_len + 1] 为 0。
         */
        if ((mode == 1 || mode == 2) &&
            first_len + 1 < 65536 && file[first_len + 1] != 0) {
            wchar_t **paths = NULL;
            int count = 0;
            int capacity = 0;
            wchar_t *p = file + first_len + 1;

            while (*p != 0) {
                wchar_t *full;
                if (count == capacity) {
                    int next = capacity ? capacity * 2 : 16;
                    wchar_t **grown = (wchar_t **)realloc(
                        paths, (size_t)next * sizeof(wchar_t *));
                    if (grown == NULL)
                        break;
                    paths = grown;
                    capacity = next;
                }
                full = (wchar_t *)malloc(32768 * sizeof(wchar_t));
                if (full == NULL)
                    break;
                swprintf(full, 32768, L"%ls\\%ls", file, p);
                paths[count++] = full;
                p += wcslen(p) + 1;
            }

            if (count > 0) {
                app_drop_files(app, (const wchar_t **)paths, count,
                               mode == 2 ? 1 : 2);
            }
            while (count > 0)
                free(paths[--count]);
            free(paths);
            return;
        }

        path_extension(file, ext, 32);
        if (mode == 1 && _wcsicmp(ext, L"HUF") != 0) {
            app_toast(app, L"这里需要 .huf 归档文件。", 1);
            return;
        }
        if (mode == 2 && _wcsicmp(ext, L"HUF") == 0) {
            app_toast(app, L"这是 HUF 归档，请从“解压归档”区域打开。", 1);
            return;
        }
        app_open_path(app, file);
    }
}

/* 工具栏“打开文件”按钮：不限类型。 */
void app_open_dialog(App *app)
{
    open_file_dialog(app, 0);
}

/* 在资源管理器里定位文件（explorer /select,...），用于“打开所在文件夹”。 */
static void reveal_path(App *app, const wchar_t *path)
{
    wchar_t args[33000];
    if (app->hwnd == NULL || path == NULL || path[0] == 0)
        return;
    swprintf(args, 33000, L"/select,\"%ls\"", path);
    ShellExecuteW(app->hwnd, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
}

/* Interactive mode uses the normal worker; PNG rendering waits here. */
void app_load_demo(App *app)
{
    Loaded doc = {0};
    char err[512] = {0};
    if (app == NULL || app->job_busy)
        return;
    if (!app->headless) {
        app_start_job(app, APP_JOB_DEMO, NULL, NULL, 0);
        return;
    }
    if (load_demo_data(app, &doc, NULL, err, sizeof(err)) == 0)
        commit_demo_data(app, &doc);
    else
        loaded_release(&doc);
}

/* 拖入单个文件：按落点判断属于压缩区还是解压区，类型不符时给出提示；
 * 落点不在任何卡片内时按扩展名自动选择区域。 */
void app_drop_file_at(App *app, const wchar_t *path, float x, float y)
{
    wchar_t ext[32];
    int zone = 0; /* 1 compress, 2 decompress, 0 unknown */
    int archive;
    if (app == NULL || path == NULL || path[0] == 0)
        return;
    if (app->about) {
        app_toast(app, L"请先返回工作台，再把文件拖入压缩或解压区域。", 0);
        return;
    }
    path_extension(path, ext, 32);
    archive = _wcsicmp(ext, L"HUF") == 0;

    if (x >= 0.0f && y >= 0.0f) {
        if (ui_contains(app->r_drop_compress, x, y))
            zone = 1;
        else if (ui_contains(app->r_drop_decompress, x, y))
            zone = 2;
    }

    if (zone == 1 && archive) {
        app_toast(app, L"这是 HUF 归档，请拖入右侧“解压归档”区域。", 1);
        return;
    }
    if (zone == 2 && !archive) {
        app_toast(app, L"这里需要 .huf 归档；普通文件请拖入左侧“压缩文件”区域。", 1);
        return;
    }
    if (zone == 0) {
        /* A drop outside the two cards still behaves predictably. */
        zone = archive ? 2 : 1;
    }
    /* P0-2：先异步打开；打开完成后再由 app_job_done 继续压缩/解压。 */
    app_open_path_ex(app, path, zone);
}

/* 拖入单个文件且没有坐标（例如命令行触发），交给自动判断。 */
void app_drop_file(App *app, const wchar_t *path)
{
    app_drop_file_at(app, path, -1.0f, -1.0f);
}

/* 一次拖入多个文件：单个走普通流程，多个进入批量队列。 */
void app_drop_files_at(App *app, const wchar_t **paths, int count,
                       float x, float y)
{
    int zone = 0;

    if (app == NULL || paths == NULL || count <= 0)
        return;
    if (app->job_busy || app->batch != NULL) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (count == 1) {
        app_drop_file_at(app, paths[0], x, y);
        return;
    }

    if (x >= 0.0f && y >= 0.0f) {
        if (ui_contains(app->r_drop_compress, x, y))
            zone = 1;
        else if (ui_contains(app->r_drop_decompress, x, y))
            zone = 2;
    }
    app_batch_start(app, paths, count, zone);
}

/* 多文件入口（区域已由调用方确定，例如多选对话框）。 */
void app_drop_files(App *app, const wchar_t **paths, int count, int zone)
{
    if (app == NULL || paths == NULL || count <= 0)
        return;
    if (app->job_busy || app->batch != NULL) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (count == 1) {
        app_open_path_ex(app, paths[0], zone);
        return;
    }
    app_batch_start(app, paths, count, zone);
}

/* ------------------------------------------------------------------------- */
/* Save / compress / decompress                                              */
/* ------------------------------------------------------------------------- */

/* 计算保存对话框的默认文件名：
 * 压缩 -> name.huf；解压 -> 去掉 .huf，没有扩展名时加 .out。 */
static void default_output_name(const wchar_t *name, int decompress,
                                wchar_t *out, size_t count)
{
    size_t len;
    if (decompress) {
        len = wcslen(name);
        if (len > 4 && _wcsicmp(name + len - 4, L".huf") == 0) {
            wcsncpy(out, name, count - 1);
            out[count - 1] = 0;
            out[len - 4] = 0;
        } else {
            swprintf(out, count, L"%ls.out", name);
        }
        if (out[0] == 0)
            wcsncpy(out, L"decompressed.bin", count - 1);
    } else {
        swprintf(out, count, L"%ls.huf", name);
    }
    out[count - 1] = 0;
}

/* 通用“另存为”对话框：带覆盖确认，默认目录沿用当前文件所在目录。 */
static int save_dialog(App *app, const wchar_t *default_name,
                       const wchar_t *title, const wchar_t *filter,
                       const wchar_t *ext, wchar_t *path, size_t count)
{
    OPENFILENAMEW ofn;
    wchar_t buffer[32768];
    wcsncpy(buffer, default_name, 32767);
    buffer[32767] = 0;
    if (app->hwnd == NULL)
        return 0;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = app->hwnd;
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = 32768;
    ofn.lpstrTitle = title;
    ofn.lpstrDefExt = ext;
    ofn.lpstrInitialDir = app->dir[0] ? app->dir : NULL;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn))
        return 0;
    wcsncpy(path, buffer, count - 1);
    path[count - 1] = 0;
    return 1;
}

/* 已知输出路径时直接压缩（批量模式用，不弹保存框）。 */
void app_compress_to_path(App *app, const wchar_t *out_path)
{
    if (app == NULL || out_path == NULL || out_path[0] == 0)
        return;
    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (!app->tree_valid || app->is_archive)
        return;
    /*
     * P0-2：编码 + 原子写都放到 worker；UI 只显示进度和取消按钮。
     * 如果 app->archive 已经存在（之前保存过），worker 直接复用它。
     */
    app_start_job(app, APP_JOB_COMPRESS, app->path, out_path, 0);
}

/* 已知输出路径时直接解压（批量模式用，不弹保存框）。 */
void app_decompress_to_path(App *app, const wchar_t *out_path)
{
    if (app == NULL || out_path == NULL || out_path[0] == 0)
        return;
    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (!app->tree_valid || !app->is_archive)
        return;
    /* P0-2：写盘放到 worker，成功后由 app_job_done 弹出完成层。 */
    app_start_job(app, APP_JOB_DECOMPRESS, app->path, out_path, 0);
}

/* “压缩为 .huf”按钮：没有文档时先让用户选文件；
 * 已经是归档时给出提示；否则弹保存框并启动后台编码。 */
void app_compress(App *app)
{
    wchar_t def[640], out[32768];
    static const wchar_t filter[] =
        L"Huffman 压缩文件 (*.huf)\0*.huf\0所有文件\0*.*\0\0";
    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (!app->tree_valid) {
        app_open_dialog(app);
        return;
    }
    if (app->is_archive) {
        app_toast(app, L"当前打开的已经是 HUF 归档，无需再次压缩。", 1);
        return;
    }
    if (app->hwnd == NULL)
        return;
    default_output_name(app->name, 0, def, 640);
    if (!save_dialog(app, def, L"保存压缩文件", filter, L"huf", out, 32768))
        return;
    app_compress_to_path(app, out);
}

/* “解压归档”按钮：没有文档时先选 .huf；
 * 当前是普通文件时提示并弹出归档选择框；否则弹保存框并开始还原。 */
void app_decompress(App *app)
{
    wchar_t def[640], out[32768];
    static const wchar_t filter[] =
        L"还原文件 (*.*)\0*.*\0所有文件\0*.*\0\0";
    if (app->job_busy) {
        app_toast(app, L"正在处理上一个任务，请稍候。", 0);
        return;
    }
    if (!app->tree_valid) {
        open_file_dialog(app, 1);
        return;
    }
    if (!app->is_archive) {
        app_toast(app, L"当前是原始文件，请先打开一个 .huf 归档。", 1);
        open_file_dialog(app, 1);
        return;
    }
    if (app->hwnd == NULL)
        return;
    default_output_name(app->name, 1, def, 640);
    if (!save_dialog(app, def, L"还原文件", filter, L"bin", out, 32768))
        return;
    app_decompress_to_path(app, out);
}

/* ------------------------------------------------------------------------- */
/* Modal, tabs, clipboard and zoom                                           */
/* ------------------------------------------------------------------------- */

/* 打开/关闭弹层。modal=2 是“关于软件”整页（不是遮罩层），
 * 所以走 about 标志；1 是讲解层，3 是“解压完成”层，3 会在 6 秒后自动收起。 */
void app_open_modal(App *app, int modal)
{
    if (modal < 0 || modal > 3)
        return;
    if (modal == 2) {
        app->about = 1;
        app->modal = 0;
        app->modal_close_at = 0;
        app->pressed = 0;
        app->hover = HIT_NONE;
        app_kick(app);
        return;
    }
    app->modal = modal;
    app->modal_t = app->headless ? 1.0f : 0.0f;
    /* 只有“完成”层会自动收起，讲解层和关于层由用户自己关闭。 */
    app->modal_close_at =
        (modal == 3) ? GetTickCount64() + 6000 : 0;
    app->pressed = 0;
    app->hover = HIT_NONE;
    app_kick(app);
}

/* 当前是否有遮罩弹层（关于页不算），输入处理据此拦截底层控件。 */
int app_modal_open(App *app)
{
    return app != NULL && app->modal != 0;
}

/* 切换压缩概览 / 哈夫曼树 / 编码表三个标签页；
 * 有文档时切页会离开欢迎页，切到树页且尚未缩放时默认“适应画布”。 */
void app_set_tab(App *app, int tab)
{
    if (app == NULL || tab < 0 || tab > 2)
        return;
    app->tab = tab;
    if (tab != 1) {
        app->tree_presentation = 0;
        app->tree_orbit = 0;
    }
    app->tree_hover = -1;
    if (app->tree_valid)
        app->workbench = 0;
    if (app->headless)
        app->tab_pos = (float)tab;
    if (tab == 1 && app->tree_scale <= 0)
        app->tree_fit = 1;
    app_kick(app);
}

/* 把整型编码按 MSB-first 展开成 0101 字符串，供编码表和剪贴板使用。 */
void app_code_text(uint64_t code, int length, wchar_t *out, size_t count)
{
    int i;
    if (count == 0)
        return;
    if (length <= 0) {
        wcsncpy(out, L"-", count - 1);
        out[count - 1] = 0;
        return;
    }
    if ((size_t)length + 1 > count)
        length = (int)count - 1;
    for (i = 0; i < length; ++i)
        out[i] = ((code >> (length - 1 - i)) & 1ull) ? L'1' : L'0';
    out[length] = 0;
}

static int clipboard_text(HWND owner, const wchar_t *text)
{
    size_t bytes = (wcslen(text) + 1) * sizeof(*text);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *dst;
    int ok = 0;
    if (mem == NULL)
        return 0;
    dst = GlobalLock(mem);
    if (dst != NULL) {
        memcpy(dst, text, bytes);
        GlobalUnlock(mem);
        if (OpenClipboard(owner)) {
            ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, mem) != NULL;
            CloseClipboard();
        }
    }
    if (!ok)
        GlobalFree(mem);
    return ok;
}

static void app_copy_tree_code(App *app)
{
    int index = app->tree_selected >= 0 ? app->tree_selected : app->tree_hover;
    const HufCode *code;
    wchar_t bits[HUF_MAX_CODE_LEN + 1];
    if (index < 0 || index >= app->tree_node_count)
        return;
    code = &app->tree.codes[app->tree_nodes[index].symbol];
    app_code_text(code->code, code->length, bits, HUF_MAX_CODE_LEN + 1);
    if (app->hwnd) {
        int ok = clipboard_text(app->hwnd, bits);
        app_toast(app, ok ? L"编码已复制。" : L"无法写入剪贴板。", !ok);
    }
}

/* 把整张编码表以 TSV 写进剪贴板（字节/字符/频率/概率/编码/长度），
 * 直接粘到 Excel 或报告里就能用。失败时按阶段给出不同的 toast。 */
void app_clipboard_table(App *app)
{
    size_t capacity, used = 0;
    wchar_t *buffer;
    wchar_t code[80], ch[32], pct[32];
    int i;

    if (app == NULL || !app->tree_valid || app->table_count == 0) {
        app_toast(app, L"当前没有可复制的编码表。", 1);
        return;
    }
    if (app->hwnd == NULL)
        return;
    capacity = (size_t)(app->table_count + 1) * 320;
    buffer = (wchar_t *)malloc(capacity * sizeof(wchar_t));
    if (buffer == NULL) {
        app_toast(app, L"内存不足，无法复制编码表。", 1);
        return;
    }
    used += (size_t)swprintf(buffer + used, capacity - used,
                             L"字节\t字符\t频率\t概率\t编码\t长度\r\n");
    for (i = 0; i < app->table_count; ++i) {
        int sym = app->table_order[i];
        HufCode *hc = &app->tree.codes[sym];
        app_byte_char((unsigned char)sym, ch, 32);
        app_format_pct((double)hc->probability, pct, 32);
        app_code_text(hc->code, hc->length, code, 80);
        used += (size_t)swprintf(buffer + used, capacity - used,
                                 L"0x%02X\t%ls\t%llu\t%ls\t%ls\t%d\r\n",
                                 sym, ch,
                                 (unsigned long long)hc->freq, pct,
                                 code, hc->length);
        if (used + 320 >= capacity)
            break;
    }
    if (clipboard_text(app->hwnd, buffer))
        app_toast(app, L"编码表已复制，可以直接粘贴到表格或报告中。", 0);
    else
        app_toast(app, L"无法写入剪贴板。", 1);
    free(buffer);
}

/* 缩放以鼠标为锚点，并按初始适配比例限制范围。 */
void app_tree_zoom(App *app, float factor, float anchor_x, float anchor_y)
{
    float old, scale, ratio, cx, cy;
    if (app->tree_node_count == 0 || app->tree_scale <= 0 ||
        !ui_contains(app->r_tree_canvas, anchor_x, anchor_y))
        return;
    old = app->tree_scale;
    scale = ui_clamp(old * factor, app->tree_fit_scale * 0.65f,
                     app->tree_fit_scale * 6.0f);
    if (fabsf(scale - old) < 0.0001f)
        return;
    ratio = scale / old;
    cx = anchor_x - app->r_tree_canvas.X - app->r_tree_canvas.Width * 0.5f;
    cy = anchor_y - app->r_tree_canvas.Y - app->r_tree_canvas.Height * APP_TREE_CENTER_Y;
    app->tree_pan_x = cx + (app->tree_pan_x - cx) * ratio;
    app->tree_pan_y = cy + (app->tree_pan_y - cy) * ratio;
    app->tree_pan_target_x = app->tree_pan_x;
    app->tree_pan_target_y = app->tree_pan_y;
    app->tree_scale = scale;
    app->tree_fit = 0;
    app->tree_hover = -1;
    app_kick(app);
}

/* ------------------------------------------------------------------------- */
/* Input                                                                     */
/* ------------------------------------------------------------------------- */

/* Cursor hit and rendered preview are separate. A fly-by need not light a path. */
static void tree_set_hover(App *app, int leaf)
{
    if (leaf == app->tree_hover)
        return;
    app->tree_hover = leaf;
    app->tree_hover_since = GetTickCount64();
    app_start_animation(app);
}

/* 鼠标移动：处理拖动画布、拖表格滚动条、更新悬停高亮与叶子节点吸附。
 * 只有在真的发生变化时才重画，避免无意义的整帧刷新。 */
void app_mouse_move(App *app, float x, float y)
{
    int new_hover, changed = 0;
    float dx = x - app->mouse_x, dy = y - app->mouse_y;
    app->mouse_x = x;
    app->mouse_y = y;

    if (app->job_busy) {
        new_hover = app_hit_at(app, x, y);
        if (new_hover != app->hover) {
            app->hover = new_hover;
            app_invalidate(app);
        }
        return;
    }

    if (app->tree_dragging) {
        if (app->tree_dragging == 1) {
            dx = x - app->tree_drag_x;
            dy = y - app->tree_drag_y;
            if (dx * dx + dy * dy < 16.0f)
                return;
            app->tree_dragging = 2;
            tree_set_hover(app, -1);
        }
        if (app->tree_pan_drag) {
            app->tree_pan_target_x += dx;
            app->tree_pan_target_y += dy;
        } else {
            /* The front of the scene follows the pointer in screen space. */
            app->tree_yaw_target -= dx * 0.0075f;
            app->tree_pitch_target = ui_clamp(app->tree_pitch_target + dy * 0.006f,
                                             -0.35f, 1.34f);
        }
        app->tree_fit = 0;
        app_start_animation(app);
        return;
    }
    if (app->table_dragging) {
        float max_scroll = (float)(app->table_count - app->table_visible);
        if (max_scroll < 0)
            max_scroll = 0;
        if (app->r_table_scrollbar.Height > 8) {
            float frac = (y - app->r_table_scrollbar.Y) /
                         app->r_table_scrollbar.Height;
            frac = ui_clamp(frac, 0, 1);
            app->table_scroll = (int)(frac * max_scroll + 0.5f);
            app_invalidate(app);
        }
        return;
    }

    new_hover = app_hit_at(app, x, y);
    if (new_hover != app->hover) {
        app->hover = new_hover;
        changed = 1;
    }

    {
        int leaf = !app->tree_orbit && app->modal == 0 && !app->about && app->tab == 1
                       ? app_tree_pick(app, x, y) : -1;
        tree_set_hover(app, leaf);
    }
    if (changed)
        app_invalidate(app);
}

/* 鼠标离开窗口：清掉悬停状态和鼠标跟踪标志。 */
void app_mouse_leave(App *app)
{
    int changed = app->hover != HIT_NONE || app->tree_hover != -1;
    app->hover = HIT_NONE;
    tree_set_hover(app, -1);
    app->mouse_tracking = 0;
    if (changed)
        app_invalidate(app);
}

void app_capture_lost(App *app)
{
    if (app->tree_dragging || app->table_dragging) {
        app->tree_dragging = 0;
        app->table_dragging = 0;
        tree_set_hover(app, -1);
        app_invalidate(app);
    }
}

void app_set_tree_presentation(App *app, int enabled)
{
    app->tree_presentation = enabled && app->tree_valid && app->tab == 1;
    app->tree_fit = 1;
    app->tree_hover = -1;
    app_invalidate(app);
}

void app_set_tree_angle(App *app, float degrees)
{
    app->tree_yaw = app->tree_yaw_target =
        remainderf(degrees, 360.0f) * 0.01745329252f;
}

void app_select_tree_byte(App *app, int symbol)
{
    app->tree_selected = app_tree_find(app, symbol);
    app_invalidate(app);
}

/* 把鼠标 y 映射成表格滚动位置（拖动滚动条时用）。 */
static void table_scroll_to(App *app, float y)
{
    float max_scroll = (float)(app->table_count - app->table_visible);
    if (max_scroll < 0)
        max_scroll = 0;
    if (app->r_table_scrollbar.Height > 8) {
        float frac = (y - app->r_table_scrollbar.Y) /
                     app->r_table_scrollbar.Height;
        frac = ui_clamp(frac, 0, 1);
        app->table_scroll = (int)(frac * max_scroll + 0.5f);
        app_invalidate(app);
    }
}

/* 按下鼠标：任务进行中只允许按“取消”；有弹层时只响应弹层内热区；
 * 树图画布和表格滚动条进入拖拽；其余记录 pressed 等抬起时判定点击。 */
void app_mouse_down(App *app, float x, float y)
{
    int hit;
    app->mouse_x = x;
    app->mouse_y = y;

    if (app->job_busy) {
        hit = app_hit_at(app, x, y);
        app->pressed = (hit == HIT_JOB_CANCEL) ? hit : HIT_NONE;
        app_invalidate(app);
        return;
    }

    if (app->modal != 0) {
        hit = app_hit_at(app, x, y);
        if (hit != HIT_NONE) {
            app->pressed = hit;
            app_invalidate(app);
        } else if (!ui_contains(app->r_modal_card, x, y)) {
            app_open_modal(app, 0);
        }
        return;
    }

    if (app->tab == 1 && !app->about && app->tree_node_count > 0 &&
        ui_contains(app->r_tree_canvas, x, y)) {
        app->tree_dragging = 1;
        app->tree_orbit = 0;
        app->tree_pan_drag = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        app->tree_drag_x = x;
        app->tree_drag_y = y;
        app->hover = HIT_NONE;
        if (app->hwnd)
            SetCapture(app->hwnd);
        app_invalidate(app);
        return;
    }
    if (app->tab == 2 && app->table_count > app->table_visible &&
        app->r_table_scrollbar.Width > 0 &&
        x >= app->r_table_scrollbar.X - 8 &&
        x <= app->r_table_scrollbar.X + app->r_table_scrollbar.Width + 8 &&
        y >= app->r_table_scrollbar.Y &&
        y <= app->r_table_scrollbar.Y + app->r_table_scrollbar.Height) {
        app->table_dragging = 1;
        table_scroll_to(app, y);
        if (app->hwnd)
            SetCapture(app->hwnd);
        return;
    }

    hit = app_hit_at(app, x, y);
    app->pressed = hit;
    app_invalidate(app);
}

static void dispatch_hit(App *app, int id);

/* 抬起鼠标：只有“按下与抬起在同一个热区”才算一次点击，
 * 结束拖拽时释放鼠标捕获。 */
void app_mouse_up(App *app, float x, float y)
{
    int hit;
    app->mouse_x = x;
    app->mouse_y = y;

    if (app->job_busy) {
        hit = app_hit_at(app, x, y);
        if (app->pressed == HIT_JOB_CANCEL && hit == HIT_JOB_CANCEL)
            app_cancel_job(app);
        app->pressed = HIT_NONE;
        app_invalidate(app);
        return;
    }

    if (app->tree_dragging) {
        if (app->tree_dragging == 1) {
            int leaf = app_tree_pick(app, x, y);
            app->tree_selected = leaf == app->tree_selected ? -1 : leaf;
            tree_set_hover(app, leaf);
        }
        app->tree_dragging = 0;
        if (app->hwnd)
            ReleaseCapture();
        app_invalidate(app);
        return;
    }
    if (app->table_dragging) {
        app->table_dragging = 0;
        if (app->hwnd)
            ReleaseCapture();
        return;
    }

    hit = app_hit_at(app, x, y);
    if (app->pressed != HIT_NONE && hit == app->pressed)
        dispatch_hit(app, app->pressed);
    app->pressed = HIT_NONE;
    app_invalidate(app);
}

/* 滚轮：树页缩放，表格页滚动 3 行；有任务或弹层时忽略。 */
void app_mouse_wheel(App *app, float x, float y, int delta)
{
    if (app->job_busy || app->modal != 0 || app->about || delta == 0)
        return;
    if (app->tab == 1 && ui_contains(app->r_tree_canvas, x, y)) {
        float factor = powf(1.15f, (float)delta / WHEEL_DELTA);
        app_tree_zoom(app, factor, x, y);
    } else if (app->tab == 2) {
        int step = (int)(delta / WHEEL_DELTA) * 3;
        int max_scroll = app->table_count - app->table_visible;
        if (max_scroll < 0)
            max_scroll = 0;
        app->table_scroll -= step;
        app->table_scroll = (int)ui_clamp((float)app->table_scroll, 0,
                                         (float)max_scroll);
        app_invalidate(app);
    }
}

/* 点击分发表：把热区 id 翻译成具体动作。所有按钮行为都集中在这里，
 * 绘制层只负责登记 id+矩形，两者互不知道对方的细节。 */
static void dispatch_hit(App *app, int id)
{
    if (id >= HIT_TREE_SYMBOL && id < HIT_TREE_SYMBOL + HUF_MAX_SYMBOLS) {
        int node = app_tree_find(app, id - HIT_TREE_SYMBOL);
        app->tree_selected = app->tree_selected == node ? -1 : node;
        app_invalidate(app);
        return;
    }
    switch (id) {
    case HIT_OPEN:
    case HIT_DROP:
        app_open_dialog(app);
        break;
    case HIT_OPEN_COMPRESS:
    case HIT_DROP_COMPRESS:
        open_file_dialog(app, 2);
        break;
    case HIT_OPEN_DECOMPRESS:
    case HIT_DROP_DECOMPRESS:
        open_file_dialog(app, 1);
        break;
    case HIT_COMPRESS:
        app_compress(app);
        break;
    case HIT_DECOMPRESS:
        app_decompress(app);
        break;
    case HIT_SAMPLE:
        app_load_demo(app);
        break;
    case HIT_CLOSE_FILE:
        if (app->job_busy)
            app_cancel_job(app);
        else {
            app_clear_document(app);
            app_kick(app);
        }
        break;
    case HIT_JOB_CANCEL:
        app_cancel_job(app);
        break;
    case HIT_TAB_OVERVIEW:
        app_set_tab(app, 0);
        break;
    case HIT_TAB_TREE:
        app_set_tab(app, 1);
        break;
    case HIT_TAB_TABLE:
        app_set_tab(app, 2);
        break;
    case HIT_TREE_ZOOM_OUT:
        app_tree_zoom(app, 1.0f / 1.2f,
                      app->r_tree_canvas.X + app->r_tree_canvas.Width * 0.5f,
                      app->r_tree_canvas.Y + app->r_tree_canvas.Height * 0.5f);
        break;
    case HIT_TREE_ZOOM_IN:
        app_tree_zoom(app, 1.2f,
                      app->r_tree_canvas.X + app->r_tree_canvas.Width * 0.5f,
                      app->r_tree_canvas.Y + app->r_tree_canvas.Height * 0.5f);
        break;
    case HIT_TREE_FIT:
        app_tree_reset_camera(app);
        app_invalidate(app);
        break;
    case HIT_TREE_ORBIT:
        app->tree_orbit = !app->tree_orbit;
        app->tree_hover = -1;
        app_kick(app);
        break;
    case HIT_TREE_PRESENT:
        app_set_tree_presentation(app, !app->tree_presentation);
        break;
    case HIT_TREE_COPY:
        app_copy_tree_code(app);
        break;
    case HIT_TREE_CLEAR:
        app->tree_selected = -1;
        app_invalidate(app);
        break;
    case HIT_COPY:
        app_clipboard_table(app);
        break;
    case HIT_NAV_ABOUT:
        app->tree_orbit = 0;
        app->about = 1;
        app->modal = 0;
        app->pressed = HIT_NONE;
        app->hover = HIT_NONE;
        app_kick(app);
        break;
    case HIT_ABOUT_CLOSE:
        app->about = 0;
        app->workbench = app->tree_valid ? 0 : 1;
        app->pressed = HIT_NONE;
        app->hover = HIT_NONE;
        app_kick(app);
        break;
    case HIT_NAV_WORKBENCH:
        app->about = 0;
        app->modal = 0;
        if (app->tree_valid) {
            app->workbench = 0;
            app_set_tab(app, 0);
        } else {
            app->workbench = 1;
        }
        break;
    case HIT_MODAL_CLOSE:
    case HIT_MODAL_DONE:
        app_open_modal(app, 0);
        break;
    case HIT_MODAL_FOLDER:
        reveal_path(app, app->modal_out_path);
        app_open_modal(app, 0);
        break;
    case HIT_FILE_FOLDER:
        if (app->is_demo || app->path[0] == 0)
            app_toast(app, L"示例数据没有磁盘路径。", 1);
        else
            reveal_path(app, app->path);
        break;
    default:
        break;
    }
}

/* 键盘：Esc 关闭/取消，F1 打开关于页，Ctrl+O/S/D/C 对应打开/压缩/解压/复制，
 * Ctrl+1/2/3 切换标签页；有任务时只响应 Esc。 */
void app_key_down(App *app, WPARAM key)
{
    int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (app->job_busy) {
        if (key == VK_ESCAPE)
            app_cancel_job(app);
        return;
    }
    if (key == VK_ESCAPE) {
        if (app->about) {
            app->about = 0;
            app->workbench = app->tree_valid ? 0 : 1;
            app_invalidate(app);
            return;
        }
        if (app->modal != 0)
            app_open_modal(app, 0);
        else if (app->tree_presentation)
            app_set_tree_presentation(app, 0);
        else if (app->tab == 1) {
            app->tree_selected = app->tree_hover = -1;
            app_invalidate(app);
        }
        return;
    }
    if (key == VK_F1) {
        app->tree_orbit = 0;
        app->about = 1;
        app->modal = 0;
        app->hover = HIT_NONE;
        app->pressed = HIT_NONE;
        app_invalidate(app);
        return;
    }
    if (app->about || app->modal != 0)
        return;
    if (!ctrl) {
        if (app->tab == 1 && app->tree_valid) {
            if (key == VK_HOME)
                dispatch_hit(app, HIT_TREE_FIT);
            else if (key == VK_F11)
                dispatch_hit(app, HIT_TREE_PRESENT);
            else if (key == VK_SPACE && app->tree_node_count > 0)
                dispatch_hit(app, HIT_TREE_ORBIT);
            else if (key == VK_ADD || key == VK_OEM_PLUS)
                dispatch_hit(app, HIT_TREE_ZOOM_IN);
            else if (key == VK_SUBTRACT || key == VK_OEM_MINUS)
                dispatch_hit(app, HIT_TREE_ZOOM_OUT);
        }
        return;
    }
    switch (key) {
    case 'O':
        app_open_dialog(app);
        break;
    case 'S':
        if (app->is_archive)
            app_decompress(app);
        else
            app_compress(app);
        break;
    case 'D':
        app_decompress(app);
        break;
    case 'C':
        if (app->tab == 2)
            app_clipboard_table(app);
        else if (app->tab == 1)
            app_copy_tree_code(app);
        break;
    case '1':
        app_set_tab(app, 0);
        break;
    case '2':
        app_set_tab(app, 1);
        break;
    case '3':
        app_set_tab(app, 2);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------- */
/* Lifecycle and animation                                                   */
/* ------------------------------------------------------------------------- */

/*
 * P0-2：默认 256 MB；需要处理更大的本地文件时，可设置环境变量
 * HUF_MAX_MB（1..4096）后启动程序。上限仍会在分配内存前检查。
 */
static uint64_t app_read_max_bytes(void)
{
    wchar_t text[32];
    DWORD n = GetEnvironmentVariableW(L"HUF_MAX_MB", text, 32);
    if (n > 0 && n < 32) {
        wchar_t *end = NULL;
        unsigned long mb = wcstoul(text, &end, 10);
        if (end != text && *end == 0 && mb >= 1 && mb <= 4096)
            return (uint64_t)mb * 1024u * 1024u;
    }
    return APP_MAX_BYTES;
}

/* 创建 App：hwnd 为空表示无窗口的渲染模式；dpi 决定逻辑坐标到像素的换算，
 * width/height 是逻辑尺寸。这里还会初始化主题字体并读环境变量里的上限。 */
App *app_create(HWND hwnd, float dpi, int width, int height)
{
    App *app = (App *)calloc(1, sizeof(App));
    if (app == NULL)
        return NULL;
    app->hwnd = hwnd;
    app->headless = (hwnd == NULL);
    app->dpi = dpi > 0 ? dpi : 96.0f;
    app->width = width > 0 ? width : 1240;
    app->height = height > 0 ? height : 800;
    app->max_bytes = app_read_max_bytes();
    app->tab = 0;
    app->tab_pos = 0;
    app->modal = 0;
    app->workbench = 1;
    app->about = 0;
    app->hover = HIT_NONE;
    app->pressed = HIT_NONE;
    app->tree_hover = -1;
    app->tree_selected = -1;
    app->tree_fit = 1;
    app->last_tick = GetTickCount64();
    ui_theme_init(&app->ui);
    return app;
}

/* 销毁 App：先取消并 join 后台线程（worker 只 PostMessage，不会死锁），
 * 再释放任务、批量队列、文档和主题字体。 */
void app_destroy(App *app)
{
    if (app == NULL)
        return;
    if (app->hwnd != NULL && app->timer_on)
        KillTimer(app->hwnd, 1);

    /*
     * P0-2：退出前先取消并 join worker。worker 只 PostMessage、不等 UI，
     * 所以这里不会死锁；join 后才可以安全释放 App。
     */
    if (app->job_cancel != NULL)
        SetEvent(app->job_cancel);
    if (app->job_thread != NULL) {
        WaitForSingleObject(app->job_thread, INFINITE);
        CloseHandle(app->job_thread);
        app->job_thread = NULL;
    }
    if (app->job_cancel != NULL) {
        CloseHandle(app->job_cancel);
        app->job_cancel = NULL;
    }
    if (app->job != NULL) {
        job_release((AppJob *)app->job);
        free(app->job);
        app->job = NULL;
    }
    if (app->batch != NULL) {
        app_batch_free((AppBatch *)app->batch);
        app->batch = NULL;
    }
    app->job_busy = 0;

    app_clear_document(app);
    ui_theme_free(&app->ui);
    free(app);
}

/* 窗口尺寸或 DPI 变化时更新逻辑视口；还没手动缩放的树图继续保持“适应画布”。 */
void app_set_view(App *app, int width, int height, float dpi)
{
    if (app == NULL)
        return;
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (app->width == width && app->height == height &&
        (dpi <= 0 || app->dpi == dpi))
        return;
    app->width = width;
    app->height = height;
    if (dpi > 0)
        app->dpi = dpi;
    if (app->tree_scale <= 0 ||
        (fabsf(app->tree_scale - app->tree_fit_scale) < 0.0001f &&
         app->tree_pan_x == 0 && app->tree_pan_y == 0))
        app->tree_fit = 1;
    app_invalidate(app);
}

static int approach(float *current, float target, float fraction, float tolerance)
{
    float delta = target - *current;
    if (delta == 0.0f)
        return 0;
    *current = fabsf(delta) <= tolerance ? target : *current + delta * fraction;
    return 1;
}

static int tree_tick(App *app, uint64_t now, float dt)
{
    int active = 0;
    int hover = app->tree_selected < 0 && !app->tree_orbit && !app->tree_dragging &&
                now - app->tree_hover_since >= 48 ? app->tree_hover : -1;
    float camera_fraction = 1.0f - expf(-dt / 0.019f);
    float opacity_target;

    if (app->tree_orbit) {
        app->tree_yaw = app->tree_yaw_target =
            remainderf(app->tree_yaw + dt * 0.29f, 6.2831853f);
        active = 1;
    } else {
        active |= approach(&app->tree_yaw, app->tree_yaw_target, camera_fraction, 0.00025f);
        active |= approach(&app->tree_pitch, app->tree_pitch_target, camera_fraction, 0.00025f);
        if (app->tree_yaw == app->tree_yaw_target && fabsf(app->tree_yaw) > 6.2831853f)
            app->tree_yaw_target = app->tree_yaw = remainderf(app->tree_yaw, 6.2831853f);
    }
    active |= approach(&app->tree_pan_x, app->tree_pan_target_x, camera_fraction, 0.06f);
    active |= approach(&app->tree_pan_y, app->tree_pan_target_y, camera_fraction, 0.06f);

    if (app->tree_preview_strength == 0.0f)
        app->tree_preview = hover;
    opacity_target = hover >= 0 && hover == app->tree_preview ? 1.0f : 0.0f;
    active |= approach(&app->tree_preview_strength, opacity_target,
                       1.0f - expf(-dt / (opacity_target > 0 ? 0.11f : 0.047f)), 0.012f);
    if (app->tree_hover >= 0 && hover < 0 && app->tree_selected < 0 &&
        now - app->tree_hover_since < 48)
        active = 1;
    return active;
}

/* 每 15ms 的动画心跳。
 *
 * 推进三类过渡：环形图的 donut_t、标签页滑动 tab_pos、弹层淡入 modal_t；
 * 同时处理 3.6 秒的 toast 过期和“解压完成”层的 6 秒倒计时。
 * 只要还有动画在跑就继续开着定时器，全部静下来就 KillTimer 省电。 */
void app_tick(App *app)
{
    uint64_t now;
    float dt;
    int active = 0;

    if (app == NULL || app->hwnd == NULL)
        return;
    now = GetTickCount64();
    dt = (float)((now - app->last_tick) / 1000.0);
    app->last_tick = now;
    if (dt > 0.1f)
        dt = 0.1f;

    if (app->tab == 1 && !app->about && !app->job_busy &&
        app->modal == 0 && app->tree_node_count > 0)
        active |= tree_tick(app, now, dt);

    if (app->job_busy)
        active = 1; /* 让进度层持续重绘，即使其他动画都结束了 */

    if (app->tree_valid && app->donut_t < 1.0f) {
        app->donut_t += dt * 1.8f;
        if (app->donut_t > 1.0f)
            app->donut_t = 1.0f;
        active = 1;
    }
    if (fabsf((float)app->tab - app->tab_pos) > 0.0015f) {
        app->tab_pos += ((float)app->tab - app->tab_pos) *
                        ui_min(1.0f, dt * 15.0f);
        active = 1;
    } else {
        app->tab_pos = (float)app->tab;
    }
    if (app->modal != 0 && app->modal_t < 1.0f) {
        app->modal_t += dt * 8.0f;
        if (app->modal_t > 1.0f)
            app->modal_t = 1.0f;
        active = 1;
    }
    /* 完成层倒计时：到点自动关闭，同时保证倒计时数字每一帧都在刷新。 */
    if (app->modal == 3 && app->modal_close_at != 0) {
        if (now >= app->modal_close_at)
            app_open_modal(app, 0);
        else
            active = 1;
    }
    if (app->toast_on) {
        uint64_t age = now - app->toast_start;
        if (age > 3600) {
            app->toast_on = 0;
            active = 1;
        } else {
            active = 1; /* fade in / out needs a frame */
        }
    }
    if (active) {
        app_invalidate(app);
    } else if (app->timer_on) {
        KillTimer(app->hwnd, 1);
        app->timer_on = 0;
    }
}
