/*
 * app.h - application state and the small interface used by main.c.
 */
#ifndef HUFFMAN_APP_H
#define HUFFMAN_APP_H

#include <windows.h>
#include <gdiplus/gdiplus.h>

typedef struct App App;

App *app_create(HWND hwnd, float dpi, int width, int height);
void app_destroy(App *app);

void app_set_view(App *app, int width, int height, float dpi);
void app_render(App *app, GpGraphics *g);
void app_tick(App *app);

void app_mouse_move(App *app, float x, float y);
void app_mouse_leave(App *app);
void app_mouse_down(App *app, float x, float y);
void app_mouse_up(App *app, float x, float y);
void app_mouse_wheel(App *app, float x, float y, int delta);
void app_key_down(App *app, WPARAM key);
int app_cursor(App *app);

void app_open_path(App *app, const wchar_t *path);
void app_open_dialog(App *app);
void app_load_demo(App *app);
void app_compress(App *app);
void app_decompress(App *app);
/* P2-7 批量队列也复用这两个“不弹保存框、直接写指定路径”的入口。 */
void app_compress_to_path(App *app, const wchar_t *out_path);
void app_decompress_to_path(App *app, const wchar_t *out_path);
void app_drop_file(App *app, const wchar_t *path);
void app_drop_file_at(App *app, const wchar_t *path, float x, float y);
/* P2-7：批量拖放/多选。zone: 0 自动判断，1 压缩，2 解压。 */
void app_drop_files_at(App *app, const wchar_t **paths, int count,
                       float x, float y);
void app_drop_files(App *app, const wchar_t **paths, int count, int zone);

/*
 * P0-2：后台任务消息。worker 只 PostMessage 数值，不直接碰 UI。
 * main.c 收到后转交给下面两个 app_* 函数。
 */
#define WM_APP_JOB_PROGRESS (WM_APP + 10)
#define WM_APP_JOB_DONE     (WM_APP + 11)
void app_job_progress(App *app);
void app_job_done(App *app);
void app_cancel_job(App *app);

void app_set_tab(App *app, int tab);
void app_open_modal(App *app, int modal);
int app_modal_open(App *app);

#endif /* HUFFMAN_APP_H */
