/*
 * test_app_batch.c - P2-7 batch queue smoke test.
 *
 * 在 build\batch_input 下造 3 个小文本，调用 app_drop_files(..., zone=1)
 * 走真正的批量队列：逐个打开 -> 编码 -> 原子写。最后检查 3 个 .huf 都存在、
 * 队列已结束。整个过程不弹保存对话框。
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
    while ((app->job_busy || app->batch != NULL) &&
           GetTickCount() - start < (DWORD)timeout_ms) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    return (app->job_busy || app->batch != NULL) ? -1 : 0;
}

static int make_input(const wchar_t *path, const char *text)
{
    FILE *f = _wfopen(path, L"wb");
    size_t len = strlen(text);
    if (f == NULL)
        return -1;
    if (fwrite(text, 1, len, f) != len) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

int main(void)
{
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token = 0;
    WNDCLASSEXW wc;
    HWND hwnd;
    const wchar_t *paths[3];
    int ok = 1;

    if (GdiplusStartup(&token, &input, NULL) != Ok) {
        printf("GDI+ startup failed\n");
        return 1;
    }

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = test_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"HuffmanBatchTestWindow";
    if (!RegisterClassExW(&wc)) {
        printf("RegisterClass failed: %lu\n", (unsigned long)GetLastError());
        GdiplusShutdown(token);
        return 1;
    }
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"batch-test", WS_OVERLAPPED,
                           0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    if (hwnd == NULL) {
        printf("CreateWindow failed: %lu\n", (unsigned long)GetLastError());
        GdiplusShutdown(token);
        return 1;
    }

    CreateDirectoryW(L"build\\batch_input", NULL);
    DeleteFileW(L"build\\batch_input\\a.txt.huf");
    DeleteFileW(L"build\\batch_input\\b.txt.huf");
    DeleteFileW(L"build\\batch_input\\c.txt.huf");
    make_input(L"build\\batch_input\\a.txt",
               "alpha alpha alpha huffman huffman\n");
    make_input(L"build\\batch_input\\b.txt",
               "beta beta beta beta compression compression\n");
    make_input(L"build\\batch_input\\c.txt",
               "gamma gamma gamma gamma gamma gamma coding\n");

    g_app = app_create(hwnd, 96.0f, 1240, 800);
    if (g_app == NULL) {
        printf("app_create failed\n");
        DestroyWindow(hwnd);
        GdiplusShutdown(token);
        return 1;
    }

    paths[0] = L"build\\batch_input\\a.txt";
    paths[1] = L"build\\batch_input\\b.txt";
    paths[2] = L"build\\batch_input\\c.txt";

    g_max_progress = 0;
    app_drop_files(g_app, paths, 3, 1);
    if (pump_until_idle(g_app, 15000) != 0) {
        printf("batch timed out\n");
        ok = 0;
    }

    printf("batch: busy=%d batch=%p max=%d\n", g_app->job_busy, g_app->batch,
           g_max_progress);
    if (g_app->batch != NULL || g_app->job_busy)
        ok = 0;

    {
        int i;
        const wchar_t *outs[3] = {
            L"build\\batch_input\\a.txt.huf",
            L"build\\batch_input\\b.txt.huf",
            L"build\\batch_input\\c.txt.huf"
        };
        for (i = 0; i < 3; ++i) {
            FILE *f = _wfopen(outs[i], L"rb");
            long size = -1;
            if (f != NULL) {
                fseek(f, 0, SEEK_END);
                size = ftell(f);
                fclose(f);
            }
            printf("  out[%d] size=%ld\n", i, size);
            if (size < 20)
                ok = 0;
            DeleteFileW(outs[i]);
        }
    }

    app_destroy(g_app);
    g_app = NULL;
    DestroyWindow(hwnd);
    GdiplusShutdown(token);

    DeleteFileW(L"build\\batch_input\\a.txt");
    DeleteFileW(L"build\\batch_input\\b.txt");
    DeleteFileW(L"build\\batch_input\\c.txt");
    RemoveDirectoryW(L"build\\batch_input");
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
