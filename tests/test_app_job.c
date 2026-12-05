/*
 * test_app_job.c - P0-2 background job smoke test.
 *
 * 创建一个隐藏窗口，让 app_open_path / app_compress_to_path /
 * app_decompress_to_path 走真正的 worker 线程；用消息循环接收
 * WM_APP_JOB_PROGRESS / WM_APP_JOB_DONE，检查：
 *   - 打开普通文件成功，进度到过 100；
 *   - 后台压缩生成 .huf；
 *   - 后台打开 .huf 并解压，输出与原始文件逐字节一致；
 *   - job_busy 每次都复位。
 */
#include "../src/app_internal.h"

#include <windows.h>
#include <gdiplus/gdiplus.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static App *g_app;
static int g_max_progress;

static LRESULT CALLBACK test_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_APP_JOB_PROGRESS:
        if ((int)wp > g_max_progress)
            g_max_progress = (int)wp;
        if (g_app != NULL)
            app_job_progress(g_app);
        return 0;
    case WM_APP_JOB_DONE:
        if (g_app != NULL)
            app_job_done(g_app);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int pump_until_idle(App *app, int timeout_ms)
{
    DWORD start = GetTickCount();
    while (app->job_busy && GetTickCount() - start < (DWORD)timeout_ms) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    return app->job_busy ? -1 : 0;
}

static int files_equal(const wchar_t *a, const wchar_t *b)
{
    FILE *fa = _wfopen(a, L"rb");
    FILE *fb = _wfopen(b, L"rb");
    int equal = 1;

    if (fa == NULL || fb == NULL) {
        if (fa != NULL) fclose(fa);
        if (fb != NULL) fclose(fb);
        return 0;
    }
    for (;;) {
        int ca = fgetc(fa);
        int cb = fgetc(fb);
        if (ca != cb) {
            equal = 0;
            break;
        }
        if (ca == EOF)
            break;
    }
    fclose(fa);
    fclose(fb);
    return equal;
}

static long file_size(const wchar_t *path)
{
    FILE *f = _wfopen(path, L"rb");
    long size;
    if (f == NULL)
        return -1;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fclose(f);
    return size;
}

int main(void)
{
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token = 0;
    WNDCLASSEXW wc;
    HWND hwnd;
    int ok = 1;

    if (GdiplusStartup(&token, &input, NULL) != Ok) {
        printf("GDI+ startup failed\n");
        return 1;
    }

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = test_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"HuffmanJobTestWindow";
    if (!RegisterClassExW(&wc)) {
        printf("RegisterClass failed: %lu\n", (unsigned long)GetLastError());
        GdiplusShutdown(token);
        return 1;
    }
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"job-test", WS_OVERLAPPED,
                           0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    if (hwnd == NULL) {
        printf("CreateWindow failed: %lu\n", (unsigned long)GetLastError());
        GdiplusShutdown(token);
        return 1;
    }

    g_app = app_create(hwnd, 96.0f, 1240, 800);
    if (g_app == NULL) {
        printf("app_create failed\n");
        DestroyWindow(hwnd);
        GdiplusShutdown(token);
        return 1;
    }

    DeleteFileW(L"build\\job_test.huf");
    DeleteFileW(L"build\\job_test.out");

    /* 1) 后台打开普通文件。 */
    g_max_progress = 0;
    app_open_path(g_app, L"samples\\random.bin");
    if (pump_until_idle(g_app, 10000) != 0) {
        printf("open timed out\n");
        ok = 0;
    }
    printf("open  : busy=%d max=%d tree=%d archive=%p\n",
           g_app->job_busy, g_max_progress, g_app->tree_valid,
           (void *)g_app->archive);
    if (g_max_progress < 100 || !g_app->tree_valid || g_app->archive != NULL)
        ok = 0;

    /* 2) 后台压缩到 build\job_test.huf。 */
    g_max_progress = 0;
    app_compress_to_path(g_app, L"build\\job_test.huf");
    if (pump_until_idle(g_app, 10000) != 0) {
        printf("compress timed out\n");
        ok = 0;
    }
    printf("zip   : busy=%d max=%d size=%ld\n", g_app->job_busy,
           g_max_progress, file_size(L"build\\job_test.huf"));
    if (g_max_progress < 100 || file_size(L"build\\job_test.huf") != 33300)
        ok = 0;

    /* 3) 后台打开归档并解压。 */
    g_max_progress = 0;
    app_open_path(g_app, L"build\\job_test.huf");
    if (pump_until_idle(g_app, 10000) != 0) {
        printf("open archive timed out\n");
        ok = 0;
    }
    printf("unzip-open: busy=%d max=%d is_archive=%d original=%llu\n",
           g_app->job_busy, g_max_progress, g_app->is_archive,
           (unsigned long long)g_app->original_size);
    if (!g_app->is_archive || g_app->original_size != 32768)
        ok = 0;

    g_max_progress = 0;
    app_decompress_to_path(g_app, L"build\\job_test.out");
    if (pump_until_idle(g_app, 10000) != 0) {
        printf("decompress timed out\n");
        ok = 0;
    }
    printf("out   : busy=%d max=%d equal=%d\n", g_app->job_busy,
           g_max_progress,
           files_equal(L"samples\\random.bin", L"build\\job_test.out"));
    if (g_max_progress < 100 ||
        !files_equal(L"samples\\random.bin", L"build\\job_test.out"))
        ok = 0;

    app_destroy(g_app);
    g_app = NULL;
    DestroyWindow(hwnd);
    GdiplusShutdown(token);

    DeleteFileW(L"build\\job_test.huf");
    DeleteFileW(L"build\\job_test.out");
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
