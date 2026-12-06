/*
 * ui.h - tiny drawing toolkit on top of the GDI+ flat C API.
 *
 * Everything is expressed in logical pixels.  The caller scales the GDI+
 * world transform once for the monitor DPI, so every widget below stays
 * resolution independent.
 */
#ifndef HUFFMAN_UI_H
#define HUFFMAN_UI_H

#include <windows.h>
#include <gdiplus/gdiplus.h>

/* 文本水平对齐方式。 */
typedef enum {
    UI_ALIGN_LEFT = 0,
    UI_ALIGN_CENTER = 1,
    UI_ALIGN_RIGHT = 2
} UiAlign;

/* 图标枚举：每个值对应 ui_icon 里的一段手绘路径（24x24 网格）。 */
typedef enum {
    ICON_OPEN,
    ICON_COMPRESS,
    ICON_EXPAND,
    ICON_CLOSE,
    ICON_FILE,
    ICON_ARCHIVE,
    ICON_CHART,
    ICON_TREE,
    ICON_TABLE,
    ICON_CHECK,
    ICON_COPY,
    ICON_MINUS,
    ICON_PLUS,
    ICON_FIT,
    ICON_INFO,
    ICON_SHIELD,
    ICON_SPARK,
    ICON_FOLDER,
    ICON_ALERT,
    ICON_LEAF
} UiIcon;

/* 主题资源：字体族、13 个字号（f9b..f30b，都是逻辑像素）和 7 种排版格式。
 * 由 ui_theme_init 一次性创建，ui_theme_free 释放。 */
typedef struct {
    GpFontFamily  *ui_family;
    GpFontFamily  *mono_family;
    GpFont        *f9b;
    GpFont        *f10;
    GpFont        *f10b;
    GpFont        *f11;
    GpFont        *f12;
    GpFont        *f13;
    GpFont        *f13b;
    GpFont        *f15b;
    GpFont        *f17b;
    GpFont        *f20b;
    GpFont        *f24b;
    GpFont        *f27b;
    GpFont        *f30b;
    GpFont        *mono10;
    GpFont        *mono11;
    GpFont        *mono12;
    GpStringFormat *left;
    GpStringFormat *center;
    GpStringFormat *right;
    GpStringFormat *left_top;
    GpStringFormat *center_top;
    GpStringFormat *wrap;
    GpStringFormat *wrap_center;
} UiTheme;

static __inline ARGB ui_rgba(int r, int g, int b, int a)
{
    return (ARGB)(((DWORD)(a & 0xFF) << 24) | ((DWORD)(r & 0xFF) << 16) |
                  ((DWORD)(g & 0xFF) << 8) | (DWORD)(b & 0xFF));
}

#define UI_RGB(r, g, b) ui_rgba((r), (g), (b), 255)

static __inline RectF ui_rect(float x, float y, float w, float h)
{
    RectF r;
    r.X = x;
    r.Y = y;
    r.Width = w;
    r.Height = h;
    return r;
}

static __inline int ui_contains(RectF r, float x, float y)
{
    return x >= r.X && y >= r.Y && x < r.X + r.Width && y < r.Y + r.Height;
}

static __inline float ui_min(float a, float b) { return a < b ? a : b; }
static __inline float ui_max(float a, float b) { return a > b ? a : b; }
static __inline float ui_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* 主题生命周期 + 每帧绘制前的画质设置（抗锯齿、像素对齐）。 */
void ui_theme_init(UiTheme *theme);
void ui_theme_free(UiTheme *theme);
void ui_prepare(GpGraphics *g);

/* 圆角矩形路径与裁剪：ui_clip_round 之后调用方必须 GdipResetClip。 */
GpPath *ui_round_path(RectF r, float radius);
void ui_clip_round(GpGraphics *g, RectF r, float radius);

/* 基础图元：填充 / 渐变填充 / 描边 / 虚线描边 / 阴影 / 卡片。 */
void ui_fill_round(GpGraphics *g, RectF r, float radius, ARGB color);
void ui_fill_gradient(GpGraphics *g, RectF r, float radius,
                      ARGB top, ARGB bottom, int diagonal);
void ui_stroke_round(GpGraphics *g, RectF r, float radius, ARGB color,
                     float width);
void ui_stroke_round_dashed(GpGraphics *g, RectF r, float radius, ARGB color,
                            float width);
void ui_shadow(GpGraphics *g, RectF r, float radius, int alpha, float dy);
void ui_card(GpGraphics *g, RectF r, float radius);
/* 直线、实心圆、圆环、进度条、环形图。 */
void ui_line(GpGraphics *g, float x1, float y1, float x2, float y2,
             ARGB color, float width);
void ui_circle(GpGraphics *g, float cx, float cy, float radius, ARGB color);
void ui_circle_stroke(GpGraphics *g, float cx, float cy, float radius,
                      ARGB color, float width);
void ui_bar(GpGraphics *g, RectF r, float fraction, ARGB track, ARGB fill);
void ui_donut(GpGraphics *g, RectF r, float thickness, float fraction,
              ARGB track, ARGB start, ARGB end);

/* 文本：居中对齐 / 顶对齐 / 自动换行 / 测量宽度（用于布局时算胶囊尺寸）。 */
void ui_text(UiTheme *theme, GpGraphics *g, const wchar_t *text, RectF r,
             GpFont *font, ARGB color, UiAlign align);
void ui_text_top(UiTheme *theme, GpGraphics *g, const wchar_t *text, RectF r,
                 GpFont *font, ARGB color, UiAlign align);
void ui_text_wrap(UiTheme *theme, GpGraphics *g, const wchar_t *text, RectF r,
                  GpFont *font, ARGB color, int center);
float ui_text_width(UiTheme *theme, GpGraphics *g, const wchar_t *text,
                    GpFont *font);

/* 画图标：按 box 等比缩放，stroke 是线宽（逻辑像素）。 */
void ui_icon(UiTheme *theme, GpGraphics *g, UiIcon icon, RectF box, ARGB color,
             float stroke);

#endif /* HUFFMAN_UI_H */
