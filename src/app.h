/*
 * app.h - application state and the small interface used by main.c.
 */
#ifndef HUFFMAN_APP_H
#define HUFFMAN_APP_H

#include <windows.h>
#include <gdiplus/gdiplus.h>

/* App 是黑盒：具体字段在 app_internal.h，main.c 只见原型。 */
typedef struct App App;

/* 创建/销毁应用状态。hwnd 为 NULL 表示无窗口的 --render 模式。 */
App *app_create(HWND hwnd, float dpi, int width, int height);
void app_destroy(App *app);

/* 视口变化 / 整帧绘制 / 动画心跳（15ms 定时器驱动）。 */
void app_set_view(App *app, int width, int height, float dpi);
void app_render(App *app, GpGraphics *g);
void app_tick(App *app);

/* 输入事件，坐标已经是逻辑像素（main.c 负责从物理像素换算）。 */
void app_mouse_move(App *app, float x, float y);
void app_mouse_leave(App *app);
void app_capture_lost(App *app);
void app_mouse_down(App *app, float x, float y);
void app_mouse_up(App *app, float x, float y);
void app_mouse_wheel(App *app, float x, float y, int delta);
void app_key_down(App *app, WPARAM key);
int app_cursor(App *app);

/* 打开一个文件路径（自动区分普通文件和 .huf 归档）。 */
void app_open_path(App *app, const wchar_t *path);
void app_open_dialog(App *app);
/* 载入内置示例文本，供第一次使用时预览界面。 */
void app_load_demo(App *app);
/* “压缩为 .huf” / “解压归档”按钮：没有文档时先弹选择框。 */
void app_compress(App *app);
void app_decompress(App *app);
/* P2-7 批量队列也复用这两个“不弹保存框、直接写指定路径”的入口。 */
void app_compress_to_path(App *app, const wchar_t *out_path);
void app_decompress_to_path(App *app, const wchar_t *out_path);
/* 拖放入口：带坐标的版本会按落点判断压缩区/解压区。 */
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

/* 标签页与弹层。modal: 0 关闭 / 1 原理 / 2 关于 / 3 解压完成。 */
void app_set_tab(App *app, int tab);
void app_select_tree_byte(App *app, int symbol);
void app_set_tree_presentation(App *app, int enabled);
void app_set_tree_angle(App *app, float degrees);
void app_open_modal(App *app, int modal);
int app_modal_open(App *app);

#endif /* HUFFMAN_APP_H */
