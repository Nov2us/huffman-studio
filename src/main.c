/*
 * main.c - window shell, DPI handling, double buffering and the headless
 * --render mode used to produce documentation screenshots.
 *
 *   huffman_studio.exe
 *   huffman_studio.exe --render out.png [--demo] [--open file]
 *                       [--tab 0|1|2] [--modal N]
 *                      [--width 1240] [--height 800]
 */
#include <windows.h>
#include <gdiplus/gdiplus.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "app.h"

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

typedef UINT(WINAPI *GetDpiForSystemFn)(void);
typedef UINT(WINAPI *GetDpiForWindowFn)(HWND);
typedef BOOL(WINAPI *AdjustWindowRectExForDpiFn)(LPRECT, DWORD, BOOL, DWORD, UINT);
typedef BOOL(WINAPI *SetProcessDpiAwarenessContextFn)(DPI_AWARENESS_CONTEXT);

static GetDpiForSystemFn p_get_dpi_for_system;
static GetDpiForWindowFn p_get_dpi_for_window;
static AdjustWindowRectExForDpiFn p_adjust_for_dpi;
static ULONG_PTR g_gdiplus;
static App *g_app;
static HDC g_memdc;
static HBITMAP g_membmp;
static HGDIOBJ g_oldbmp;
static int g_bmp_w;
static int g_bmp_h;

static UINT system_dpi(void)
{
    if (p_get_dpi_for_system != NULL)
        return p_get_dpi_for_system();
    return 96;
}

static UINT window_dpi(HWND hwnd)
{
    if (p_get_dpi_for_window != NULL)
        return p_get_dpi_for_window(hwnd);
    return system_dpi();
}

static void adjust_window_rect(HWND hwnd, RECT *rc)
{
    UINT dpi = hwnd ? window_dpi(hwnd) : system_dpi();
    if (p_adjust_for_dpi != NULL) {
        p_adjust_for_dpi(rc, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    } else {
        AdjustWindowRectEx(rc, WS_OVERLAPPEDWINDOW, FALSE, 0);
    }
}

static void load_dpi_functions(void)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    (void)shcore;
    if (user32 != NULL) {
        p_get_dpi_for_system = (GetDpiForSystemFn)(void *)GetProcAddress(
            user32, "GetDpiForSystem");
        p_get_dpi_for_window = (GetDpiForWindowFn)(void *)GetProcAddress(
            user32, "GetDpiForWindow");
        p_adjust_for_dpi = (AdjustWindowRectExForDpiFn)(void *)GetProcAddress(
            user32, "AdjustWindowRectExForDpi");
    }
}

static void enable_dpi_awareness(void)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != NULL) {
        SetProcessDpiAwarenessContextFn fn =
            (SetProcessDpiAwarenessContextFn)(void *)GetProcAddress(
                user32, "SetProcessDpiAwarenessContext");
        if (fn != NULL)
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
}

static void set_dark_frame(HWND hwnd)
{
    BOOL dark = TRUE;
    COLORREF caption = RGB(17, 22, 38);
    COLORREF border = RGB(17, 22, 38);
    int corner = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark,
                          sizeof(dark));
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE - 1, &dark,
                          sizeof(dark));
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner,
                          sizeof(corner));
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
}

static void initial_client_size(int *out_w, int *out_h)
{
    RECT work;
    UINT dpi = system_dpi();
    float scale = (float)dpi / 96.0f;
    float max_w, max_h, w = 1120.0f, h = 720.0f;

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    max_w = (float)(work.right - work.left) / scale - 28.0f;
    max_h = (float)(work.bottom - work.top) / scale - 46.0f;
    if (max_w < 900.0f) max_w = 900.0f;
    if (max_h < 560.0f) max_h = 560.0f;
    if (w > max_w) w = max_w;
    if (h > max_h) h = max_h;
    *out_w = (int)(w + 0.5f);
    *out_h = (int)(h + 0.5f);
}

static void erase_backbuffer(void)
{
    if (g_membmp != NULL) {
        SelectObject(g_memdc, g_oldbmp);
        DeleteObject(g_membmp);
        g_membmp = NULL;
        g_oldbmp = NULL;
        g_bmp_w = g_bmp_h = 0;
    }
}

static int prepare_backbuffer(HDC hdc, int width, int height)
{
    if (g_memdc == NULL)
        g_memdc = CreateCompatibleDC(hdc);
    if (g_memdc == NULL)
        return 0;
    if (g_membmp == NULL || g_bmp_w != width || g_bmp_h != height) {
        if (g_membmp != NULL) {
            SelectObject(g_memdc, g_oldbmp);
            DeleteObject(g_membmp);
            g_membmp = NULL;
        }
        g_membmp = CreateCompatibleBitmap(hdc, width, height);
        if (g_membmp == NULL)
            return 0;
        g_oldbmp = SelectObject(g_memdc, g_membmp);
        g_bmp_w = width;
        g_bmp_h = height;
    }
    return 1;
}

static void render_window(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    UINT dpi;
    int pw, ph, lw, lh;
    GpGraphics *g = NULL;

    GetClientRect(hwnd, &rc);
    pw = rc.right - rc.left;
    ph = rc.bottom - rc.top;
    if (pw <= 0 || ph <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    dpi = window_dpi(hwnd);
    lw = (int)((float)pw * 96.0f / (float)dpi + 0.5f);
    lh = (int)((float)ph * 96.0f / (float)dpi + 0.5f);
    if (g_app == NULL)
        g_app = app_create(hwnd, (float)dpi, lw, lh);
    else
        app_set_view(g_app, lw, lh, (float)dpi);

    if (!prepare_backbuffer(hdc, pw, ph)) {
        FillRect(hdc, &rc, (HBRUSH)(COLOR_WINDOW + 1));
        EndPaint(hwnd, &ps);
        return;
    }
    if (GdipCreateFromHDC(g_memdc, &g) != Ok) {
        EndPaint(hwnd, &ps);
        return;
    }
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAlias);
    GdipSetInterpolationMode(g, InterpolationModeHighQualityBicubic);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetCompositingQuality(g, CompositingQualityHighSpeed);
    GdipScaleWorldTransform(g, (REAL)dpi / 96.0f, (REAL)dpi / 96.0f,
                            MatrixOrderPrepend);

    app_render(g_app, g);

    GdipDeleteGraphics(g);
    BitBlt(hdc, 0, 0, pw, ph, g_memdc, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        render_window(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (g_app != NULL && wp != SIZE_MINIMIZED) {
            UINT dpi = window_dpi(hwnd);
            int lw = (int)((float)LOWORD(lp) * 96.0f / (float)dpi + 0.5f);
            int lh = (int)((float)HIWORD(lp) * 96.0f / (float)dpi + 0.5f);
            app_set_view(g_app, lw, lh, (float)dpi);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_DPICHANGED: {
        RECT *suggested = (RECT *)lp;
        SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        UINT dpi = window_dpi(hwnd);
        float x = (float)(short)LOWORD(lp) * 96.0f / (float)dpi;
        float y = (float)(short)HIWORD(lp) * 96.0f / (float)dpi;
        if (g_app != NULL) {
            TRACKMOUSEEVENT tme;
            app_mouse_move(g_app, x, y);
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_app != NULL)
            app_mouse_leave(g_app);
        return 0;
    case WM_LBUTTONDOWN: {
        UINT dpi = window_dpi(hwnd);
        if (g_app != NULL)
            app_mouse_down(g_app,
                           (float)(short)LOWORD(lp) * 96.0f / (float)dpi,
                           (float)(short)HIWORD(lp) * 96.0f / (float)dpi);
        SetFocus(hwnd);
        return 0;
    }
    case WM_LBUTTONUP: {
        UINT dpi = window_dpi(hwnd);
        if (g_app != NULL)
            app_mouse_up(g_app,
                         (float)(short)LOWORD(lp) * 96.0f / (float)dpi,
                         (float)(short)HIWORD(lp) * 96.0f / (float)dpi);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt;
        UINT dpi = window_dpi(hwnd);
        pt.x = (short)LOWORD(lp);
        pt.y = (short)HIWORD(lp);
        ScreenToClient(hwnd, &pt);
        if (g_app != NULL)
            app_mouse_wheel(g_app, (float)pt.x * 96.0f / (float)dpi,
                            (float)pt.y * 96.0f / (float)dpi,
                            GET_WHEEL_DELTA_WPARAM(wp));
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g_app != NULL) {
            int id = app_cursor(g_app);
            SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(id)));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (g_app != NULL)
            app_key_down(g_app, wp);
        return 0;
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
        POINT pt;
        UINT dpi = window_dpi(hwnd);

        if (count > 0 && g_app != NULL) {
            wchar_t **paths = (wchar_t **)calloc(count, sizeof(wchar_t *));
            UINT i;
            int built = 0;

            if (paths != NULL) {
                for (i = 0; i < count; ++i) {
                    paths[i] = (wchar_t *)malloc(32768 * sizeof(wchar_t));
                    if (paths[i] == NULL)
                        break;
                    if (DragQueryFileW(drop, i, paths[i], 32768) == 0)
                        break;
                    ++built;
                }
            }

            if (built > 0) {
                DragQueryPoint(drop, &pt);
                app_drop_files_at(g_app, (const wchar_t **)paths, built,
                                  (float)pt.x * 96.0f / (float)dpi,
                                  (float)pt.y * 96.0f / (float)dpi);
                SetForegroundWindow(hwnd);
            }

            if (paths != NULL) {
                for (i = 0; i < count; ++i)
                    free(paths[i]);
                free(paths);
            }
        }
        DragFinish(drop);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        UINT dpi = window_dpi(hwnd);
        RECT rc;
        rc.left = 0;
        rc.top = 0;
        rc.right = (LONG)(1000.0f * dpi / 96.0f);
        rc.bottom = (LONG)(620.0f * dpi / 96.0f);
        adjust_window_rect(hwnd, &rc);
        mmi->ptMinTrackSize.x = rc.right - rc.left;
        mmi->ptMinTrackSize.y = rc.bottom - rc.top;
        return 0;
    }
    case WM_APP_JOB_PROGRESS:
        if (g_app != NULL)
            app_job_progress(g_app);
        return 0;
    case WM_APP_JOB_DONE:
        if (g_app != NULL)
            app_job_done(g_app);
        return 0;
    case WM_TIMER:
        if (wp == 1 && g_app != NULL)
            app_tick(g_app);
        return 0;
    case WM_DESTROY:
        if (g_app != NULL) {
            app_destroy(g_app);
            g_app = NULL;
        }
        erase_backbuffer();
        if (g_memdc != NULL) {
            DeleteDC(g_memdc);
            g_memdc = NULL;
        }
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void render_log(const char *stage)
{
    FILE *f = fopen("dist\\render.log", "ab");
    if (f != NULL) {
        fprintf(f, "%s\n", stage);
        fclose(f);
    }
}

static int get_encoder_clsid(const wchar_t *mime, CLSID *clsid)
{
    UINT count = 0, size = 0, i;
    ImageCodecInfo *info;
    int found = 0;
    GetImageEncodersSize(&count, &size);
    if (size == 0)
        return -1;
    info = (ImageCodecInfo *)malloc(size);
    if (info == NULL)
        return -1;
    GetImageEncoders(count, size, info);
    for (i = 0; i < count; ++i) {
        if (wcscmp(info[i].MimeType, mime) == 0) {
            *clsid = info[i].Clsid;
            found = 1;
            break;
        }
    }
    free(info);
    return found ? 0 : -1;
}

static int render_to_png(const wchar_t *path, int demo,
                         const wchar_t *open_path, int tab, int modal,
                         int width, int height)
{
    GpBitmap *bitmap = NULL;
    GpGraphics *g = NULL;
    CLSID png;
    App *app;
    int ok = 0;

    render_log("start");
    if (GdipCreateBitmapFromScan0(width, height, 0, PixelFormat32bppPARGB, NULL,
                                  &bitmap) != Ok)
        return -1;
    if (GdipGetImageGraphicsContext(bitmap, &g) != Ok) {
        GdipDisposeImage((GpImage *)bitmap);
        return -1;
    }
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAlias);
    GdipSetInterpolationMode(g, InterpolationModeHighQualityBicubic);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHighQuality);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);

    render_log("graphics");
    app = app_create(NULL, 96.0f, width, height);
    if (app == NULL) {
        GdipDeleteGraphics(g);
        GdipDisposeImage((GpImage *)bitmap);
        return -1;
    }
    render_log("app");
    if (demo)
        app_load_demo(app);
    render_log("demo");
    if (open_path != NULL) {
        app_open_path(app, open_path);
        render_log("opened");
    }
    app_set_tab(app, tab);
    if (modal > 0)
        app_open_modal(app, modal);
    render_log("render");
    app_render(app, g);
    render_log("rendered");
    app_destroy(app);
    render_log("destroyed");
    GdipDeleteGraphics(g);
    render_log("gfx-deleted");

    if (get_encoder_clsid(L"image/png", &png) == 0) {
        render_log("encoder");
        if (GdipSaveImageToFile((GpImage *)bitmap, path, &png, NULL) == Ok)
            ok = 1;
        render_log("saved");
    }
    GdipDisposeImage((GpImage *)bitmap);
    render_log("image-deleted");
    return ok ? 0 : -1;
}

static int parse_render_args(int argc, wchar_t **argv, const wchar_t **out,
                             int *demo, const wchar_t **open_path, int *tab,
                             int *modal, int *width, int *height)
{
    int i;
    *out = NULL;
    *demo = 0;
    *open_path = NULL;
    *tab = 0;
    *modal = 0;
    *width = 1240;
    *height = 800;
    for (i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--render") == 0 && i + 1 < argc) {
            *out = argv[++i];
        } else if (wcscmp(argv[i], L"--demo") == 0) {
            *demo = 1;
        } else if (wcscmp(argv[i], L"--open") == 0 && i + 1 < argc) {
            *open_path = argv[++i];
        } else if (wcscmp(argv[i], L"--tab") == 0 && i + 1 < argc) {
            *tab = _wtoi(argv[++i]);
        } else if (wcscmp(argv[i], L"--modal") == 0 && i + 1 < argc) {
            *modal = _wtoi(argv[++i]);
        } else if (wcscmp(argv[i], L"--width") == 0 && i + 1 < argc) {
            *width = _wtoi(argv[++i]);
        } else if (wcscmp(argv[i], L"--height") == 0 && i + 1 < argc) {
            *height = _wtoi(argv[++i]);
        }
    }
    if (*tab < 0 || *tab > 2)
        *tab = 0;
    if (*width < 900) *width = 900;
    if (*height < 600) *height = 600;
    return *out != NULL;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev, PWSTR cmdline,
                    int show)
{
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    int argc = 0;
    wchar_t **argv;
    const wchar_t *render_path = NULL;
    const wchar_t *open_path = NULL;
    int demo = 0, tab = 0, modal = 0, rw = 1240, rh = 800;
    WNDCLASSEXW wc;
    HWND hwnd;
    MSG msg;
    RECT work, wr;
    int cw, ch, scale, win_w, win_h, x, y;
    UINT dpi;
    HICON icon;
    (void)prev;
    (void)cmdline;

    enable_dpi_awareness();
    load_dpi_functions();

    if (GdiplusStartup(&g_gdiplus, &input, NULL) != Ok)
        return 1;

    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL &&
        parse_render_args(argc, argv, &render_path, &demo, &open_path, &tab,
                          &modal, &rw, &rh)) {
        int rc = render_to_png(render_path, demo, open_path, tab, modal, rw, rh);
        LocalFree(argv);
        render_log(rc == 0 ? "done" : "failed");
        /* GDI+ teardown can deadlock in a windowless render process. */
        ExitProcess(rc == 0 ? 0 : 2);
    }
    if (argv != NULL)
        LocalFree(argv);

    initial_client_size(&cw, &ch);
    dpi = system_dpi();
    scale = (int)dpi;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    wr.left = 0;
    wr.top = 0;
    wr.right = (LONG)((float)cw * (float)dpi / 96.0f);
    wr.bottom = (LONG)((float)ch * (float)dpi / 96.0f);
    adjust_window_rect(NULL, &wr);
    win_w = wr.right - wr.left;
    win_h = wr.bottom - wr.top;
    x = work.left + ((work.right - work.left) - win_w) / 2;
    y = work.top + ((work.bottom - work.top) - win_h) / 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"HuffmanStudioWindow";
    icon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    if (icon == NULL)
        icon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    wc.hIcon = icon;
    wc.hIconSm = icon;
    if (!RegisterClassExW(&wc)) {
        GdiplusShutdown(g_gdiplus);
        return 1;
    }

    hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName,
                           L"Huffman Studio · 哈夫曼压缩",
                           WS_OVERLAPPEDWINDOW, x, y, win_w, win_h, NULL, NULL,
                           instance, NULL);
    if (hwnd == NULL) {
        GdiplusShutdown(g_gdiplus);
        return 1;
    }
    set_dark_frame(hwnd);
    DragAcceptFiles(hwnd, TRUE);

    g_app = app_create(hwnd, (float)window_dpi(hwnd), cw, ch);
    ShowWindow(hwnd, show == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_app != NULL) {
        app_destroy(g_app);
        g_app = NULL;
    }
    GdiplusShutdown(g_gdiplus);
    (void)scale;
    return (int)msg.wParam;
}
