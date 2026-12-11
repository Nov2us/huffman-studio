/*
 * app_internal.h - state shared by app.c (behaviour) and app_ui.c (painting).
 *
 * app.h deliberately hides all of this from main.c.  Keeping the structure in
 * one internal header lets the drawing code live in its own translation unit
 * without turning every renderer helper into a public API.
 */
#ifndef HUFFMAN_APP_INTERNAL_H
#define HUFFMAN_APP_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include <wchar.h>

#include "app.h"
#include "huffman.h"
#include "ui.h"

#define APP_MAX_BYTES ((uint64_t)256 * 1024 * 1024)
#define APP_MAX_HITS  96

/* 所有可点击区域的 id。绘制时登记矩形，鼠标抬起时按 id 分发动作。
 * 命名规则：HIT_ 前缀 + 位置/动作，MODAL 系列属于弹层内部。 */
typedef enum {
    HIT_NONE = 0,
    HIT_OPEN,
    HIT_DROP,
    HIT_OPEN_COMPRESS,
    HIT_OPEN_DECOMPRESS,
    HIT_DROP_COMPRESS,
    HIT_DROP_DECOMPRESS,
    HIT_COMPRESS,
    HIT_DECOMPRESS,
    HIT_SAMPLE,
    HIT_CLOSE_FILE,
    HIT_TAB_OVERVIEW,
    HIT_TAB_TREE,
    HIT_TAB_TABLE,
    HIT_TREE_ZOOM_OUT,
    HIT_TREE_ZOOM_IN,
    HIT_TREE_FIT,
    HIT_TREE_ORBIT,
    HIT_TREE_PRESENT,
    HIT_TREE_COPY,
    HIT_TREE_CLEAR,
    HIT_COPY,
    HIT_NAV_WORKBENCH,
    HIT_NAV_PRINCIPLES,
    HIT_NAV_ABOUT,
    HIT_ABOUT_CLOSE,
    HIT_MODAL_CLOSE,
    HIT_MODAL_DONE,
    HIT_MODAL_FOLDER,
    HIT_FILE_FOLDER,
    HIT_JOB_CANCEL,
    HIT_TREE_SYMBOL = 1000 /* 加上字节值 */
} HitId;

/* 一个热区：id + 逻辑像素矩形。每帧清空重登记，最多 APP_MAX_HITS 个。 */
typedef struct {
    int   id;
    RectF rect;
} Hit;

#define APP_TREE_MAX_NODES (2 * HUF_MAX_SYMBOLS - 1)
#define APP_TREE_CENTER_Y 0.455f

typedef struct { float x, y, z; } TreePoint3;

typedef struct {
    TreePoint3 position;
    PointF projected;
    float camera_depth;
    RectF label;
    int parent, child[2];
    int symbol, bit, depth;
} TreeViewNode;

struct App {
    HWND      hwnd;
    UiTheme   ui;
    float     dpi;
    int       width;
    int       height;
    int       headless;

    /* Document ------------------------------------------------------------ */
    uint8_t  *raw;              /* bytes exactly as read from disk          */
    size_t    raw_size;
    uint8_t  *original;         /* uncompressed payload                     */
    size_t    original_size;
    uint8_t  *archive;          /* HUF archive (preview or loaded file)     */
    size_t    archive_size;
    HufTree   tree;
    int       tree_valid;
    HufArchive meta;
    int       is_archive;
    int       is_demo;

    wchar_t   path[32768];
    wchar_t   name[512];
    wchar_t   dir[32768];
    wchar_t   size_text[64];
    wchar_t   modified_text[64];
    wchar_t   type_text[64];
    wchar_t   ext_text[32];
    uint64_t  file_size;
    uint64_t  max_bytes;         /* P0-2: 默认 256 MB，可用 HUF_MAX_MB 覆盖 */

    /* Navigation and animation -------------------------------------------- */
    int       workbench;         /* start / dual-task workspace             */
    int       about;             /* full-window about page                   */
    int       tab;              /* 0 overview, 1 tree, 2 table              */
    float     tab_pos;
    float     donut_t;
    int       modal;            /* 0 none, 1 principles, 2 about, 3 success */
    float     modal_t;
    uint64_t  modal_close_at;    /* 完成层自动收起的时刻；0 表示不自动收起 */
    uint64_t  last_tick;
    int       timer_on;

    /* Background job (P0-2) ------------------------------------------------ */
    int       job_busy;
    int       job_kind;              /* 1 open, 2 compress, 3 decompress     */
    volatile LONG job_progress;      /* 0..100, written by worker             */
    volatile LONG job_cancelled;     /* set by UI, polled by worker           */
    int       job_pending_action;    /* 1 compress / 2 decompress after open  */
    wchar_t   job_title[64];
    wchar_t   job_detail[160];
    RectF     r_job_cancel;
    HANDLE    job_thread;
    HANDLE    job_cancel;
    void     *job;                   /* AppJob*, owned by app.c               */
    void     *batch;                 /* AppBatch*, owned by app.c (P2-7)      */

    /* Interaction --------------------------------------------------------- */
    int       hover;
    int       pressed;
    float     mouse_x;
    float     mouse_y;
    int       mouse_tracking;
    Hit       hits[APP_MAX_HITS];
    int       hit_count;

    RectF     r_sidebar;
    RectF     r_file_card;
    RectF     r_tabs;
    RectF     r_content;
    RectF     r_tree_canvas;
    RectF     r_table_area;
    RectF     r_table_scrollbar;
    RectF     r_modal_card;
    RectF     r_drop_compress;
    RectF     r_drop_decompress;

    /* Tree view ----------------------------------------------------------- */
    TreeViewNode tree_nodes[APP_TREE_MAX_NODES];
    int       tree_node_count;
    float     tree_scale;
    float     tree_fit_scale;
    float     tree_pan_x;
    float     tree_pan_y;
    int       tree_fit;
    float     tree_yaw;
    float     tree_pitch;
    float     tree_yaw_target;
    float     tree_pitch_target;
    float     tree_pan_target_x;
    float     tree_pan_target_y;
    int       tree_orbit;
    int       tree_presentation;
    int       tree_pan_drag;
    int       tree_hover;
    int       tree_preview;
    float     tree_preview_strength;
    uint64_t  tree_hover_since;
    int       tree_selected;
    int       tree_dragging;    /* 0 idle, 1 pressed, 2 dragging */
    float     tree_drag_x;
    float     tree_drag_y;

    /* Table view ---------------------------------------------------------- */
    int       table_order[256];
    int       table_count;
    int       table_scroll;
    int       table_visible;
    int       table_dragging;
    float     table_drag_y;

    /* Success dialog ------------------------------------------------------ */
    wchar_t   modal_out_path[32768];
    uint64_t  modal_out_size;

    /* Status toast -------------------------------------------------------- */
    wchar_t   toast_text[256];
    int       toast_error;
    int       toast_on;
    uint64_t  toast_start;
};

/* app.c 提供给绘制层和 main.c 的内部工具：
 * 重绘调度、toast、UTF-8 转换、数字格式化、字节显示、树/表布局、剪贴板。 */
void app_invalidate(App *app);
void app_kick(App *app);
void app_toast(App *app, const wchar_t *text, int error);
void app_utf8_to_wide(const char *utf8, wchar_t *out, size_t out_count);
void app_format_bytes(uint64_t bytes, wchar_t *out, size_t out_count);
void app_format_count(uint64_t value, wchar_t *out, size_t out_count);
void app_format_pct(double fraction, wchar_t *out, size_t out_count);
const wchar_t *app_byte_short(unsigned char byte, wchar_t *buf, size_t count);
const wchar_t *app_byte_char(unsigned char byte, wchar_t *buf, size_t count);
void app_tree_zoom(App *app, float factor, float anchor_x, float anchor_y);
void app_clipboard_table(App *app);
void app_tree_layout_build(App *app);
void app_tree_draw(App *app, GpGraphics *g, RectF area);
void app_tree_reset_camera(App *app);
int  app_tree_pick(const App *app, float x, float y);
int  app_tree_find(const App *app, int symbol);
void app_code_text(uint64_t code, int length, wchar_t *out, size_t count);
void app_table_order_build(App *app);

/* 热区登记与命中查询（app_ui.c 画的时候登记，app.c 收鼠标时查询）。 */
void app_hit_clear(App *app);
void app_hit_add(App *app, int id, RectF rect);
int  app_hit_at(App *app, float x, float y);

/* 绘制层入口：整帧渲染、鼠标指针形状、对勾图元。 */
void app_ui_render(App *app, GpGraphics *g);
int  app_ui_cursor(App *app);
void app_ui_draw_checkmark(GpGraphics *g, float cx, float cy, float size,
                           ARGB color, float width);

#endif /* HUFFMAN_APP_INTERNAL_H */
