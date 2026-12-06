/*
 * ui.c - GDI+ 绘图基元的薄封装（圆角矩形、渐变、阴影、文本、图标）。
 *
 * 设计约定：
 *   - 所有矩形都是 RectF，坐标与尺寸一律按 96 DPI 的逻辑像素给出；
 *     缩放由 main.c 的 ScaleWorldTransform 统一处理，这一层不再关心 DPI。
 *   - 颜色统一用 ARGB 打包，借助 ui_rgba()/UI_RGB() 生成，方便整体换主题。
 *   - 每个函数都自建自删 GDI+ 对象（brush/pen/path），不缓存句柄，
 *     因此调用点可以随便画，不会泄漏；代价是一帧里会重复创建少量对象，
 *     对 60fps 的桌面界面完全够用。
 *   - 圆角矩形统一走 ui_round_path()，先夹紧半径再拼四段圆弧，
 *     半径大于短边一半时退化成胶囊形，避免自交路径渲染出错。
 */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef UI_PI
#define UI_PI 3.14159265358979323846f
#endif

/* ------------------------------------------------------------------------- */
/* Theme                                                                     */
/* ------------------------------------------------------------------------- */

/* 创建一个以“像素”为单位的字体；family 为空或创建失败时返回 NULL，
 * 调用方（ui_theme_init）随后按名称回退，因此这里不做兜底。 */
static GpFont *make_font(GpFontFamily *family, float size, INT style)
{
    GpFont *font = NULL;
    if (family == NULL)
        return NULL;
    if (GdipCreateFont(family, size, style, UnitPixel, &font) != Ok)
        return NULL;
    return font;
}

/* 预先构造好 StringFormat：对齐方式 + 垂直位置 + 是否换行。
 * top=1 时文本贴顶（列表项、表格单元格），否则在矩形内垂直居中；
 * wrap=0 时禁止换行并用省略号截断，保证按钮文字不会撑破布局。 */
static GpStringFormat *make_format(UiAlign align, int top, int wrap)
{
    GpStringFormat *fmt = NULL;
    if (GdipCreateStringFormat(0, MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
                               &fmt) != Ok)
        return NULL;
    GdipSetStringFormatAlign(fmt, align == UI_ALIGN_CENTER ? StringAlignmentCenter
                              : align == UI_ALIGN_RIGHT ? StringAlignmentFar
                                                        : StringAlignmentNear);
    GdipSetStringFormatLineAlign(fmt, top ? StringAlignmentNear : StringAlignmentCenter);
    GdipSetStringFormatHotkeyPrefix(fmt, 0);
    if (wrap) {
        GdipSetStringFormatFlags(fmt, 0);
        GdipSetStringFormatTrimming(fmt, StringTrimmingNone);
    } else {
        GdipSetStringFormatFlags(fmt, StringFormatFlagsNoWrap);
        GdipSetStringFormatTrimming(fmt, StringTrimmingEllipsisCharacter);
    }
    return fmt;
}

/* 建立整套主题：两套字体家族（界面/等宽）、13 档字号、7 个排版对象。
 *
 * 字体家族按优先级探测，第一个装得上的胜出；都失败时退到 GDI+ 的
 * 通用无衬线/等宽家族，保证在任何 Windows 上都有字可画。
 * 字号是 96 DPI 下的逻辑像素，界面整体缩放时由世界变换统一放大。 */
void ui_theme_init(UiTheme *t)
{
    static const wchar_t *ui_names[] = {
        L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI", L"Arial"
    };
    static const wchar_t *mono_names[] = {
        L"Cascadia Mono", L"Consolas", L"Courier New"
    };
    size_t i;

    memset(t, 0, sizeof(*t));
    for (i = 0; i < sizeof(ui_names) / sizeof(ui_names[0]); ++i) {
        if (GdipCreateFontFamilyFromName(ui_names[i], NULL, &t->ui_family) == Ok)
            break;
    }
    for (i = 0; i < sizeof(mono_names) / sizeof(mono_names[0]); ++i) {
        if (GdipCreateFontFamilyFromName(mono_names[i], NULL, &t->mono_family) == Ok)
            break;
    }
    if (t->ui_family == NULL)
        GdipGetGenericFontFamilySansSerif(&t->ui_family);
    if (t->mono_family == NULL)
        GdipGetGenericFontFamilyMonospace(&t->mono_family);

    t->f9b = make_font(t->ui_family, 10.5f, FontStyleBold);
    t->f10 = make_font(t->ui_family, 11.0f, FontStyleRegular);
    t->f10b = make_font(t->ui_family, 11.0f, FontStyleBold);
    t->f11 = make_font(t->ui_family, 12.0f, FontStyleRegular);
    t->f12 = make_font(t->ui_family, 13.0f, FontStyleRegular);
    t->f13 = make_font(t->ui_family, 14.0f, FontStyleRegular);
    t->f13b = make_font(t->ui_family, 14.0f, FontStyleBold);
    t->f15b = make_font(t->ui_family, 16.5f, FontStyleBold);
    t->f17b = make_font(t->ui_family, 18.5f, FontStyleBold);
    t->f20b = make_font(t->ui_family, 22.0f, FontStyleBold);
    t->f24b = make_font(t->ui_family, 26.0f, FontStyleBold);
    t->f27b = make_font(t->ui_family, 29.0f, FontStyleBold);
    t->f30b = make_font(t->ui_family, 33.0f, FontStyleBold);
    t->mono10 = make_font(t->mono_family, 11.0f, FontStyleRegular);
    t->mono11 = make_font(t->mono_family, 12.0f, FontStyleRegular);
    t->mono12 = make_font(t->mono_family, 13.0f, FontStyleRegular);

    t->left = make_format(UI_ALIGN_LEFT, 0, 0);
    t->center = make_format(UI_ALIGN_CENTER, 0, 0);
    t->right = make_format(UI_ALIGN_RIGHT, 0, 0);
    t->left_top = make_format(UI_ALIGN_LEFT, 1, 0);
    t->center_top = make_format(UI_ALIGN_CENTER, 1, 0);
    t->wrap = make_format(UI_ALIGN_LEFT, 1, 1);
    t->wrap_center = make_format(UI_ALIGN_CENTER, 1, 1);
}

#define UI_DELETE_FONT(f) do { if (f) { GdipDeleteFont(f); (f) = NULL; } } while (0)
#define UI_DELETE_FMT(f)  do { if (f) { GdipDeleteStringFormat(f); (f) = NULL; } } while (0)

/* 释放 ui_theme_init 创建的全部字体与排版对象。
 * 用宏统一判空，重复调用是安全的（进程退出时也会兜底调用一次）。 */
void ui_theme_free(UiTheme *t)
{
    if (t == NULL)
        return;
    UI_DELETE_FONT(t->f9b);
    UI_DELETE_FONT(t->f10);
    UI_DELETE_FONT(t->f10b);
    UI_DELETE_FONT(t->f11);
    UI_DELETE_FONT(t->f12);
    UI_DELETE_FONT(t->f13);
    UI_DELETE_FONT(t->f13b);
    UI_DELETE_FONT(t->f15b);
    UI_DELETE_FONT(t->f17b);
    UI_DELETE_FONT(t->f20b);
    UI_DELETE_FONT(t->f24b);
    UI_DELETE_FONT(t->f27b);
    UI_DELETE_FONT(t->f30b);
    UI_DELETE_FONT(t->mono10);
    UI_DELETE_FONT(t->mono11);
    UI_DELETE_FONT(t->mono12);
    UI_DELETE_FMT(t->left);
    UI_DELETE_FMT(t->center);
    UI_DELETE_FMT(t->right);
    UI_DELETE_FMT(t->left_top);
    UI_DELETE_FMT(t->center_top);
    UI_DELETE_FMT(t->wrap);
    UI_DELETE_FMT(t->wrap_center);
    if (t->ui_family) {
        GdipDeleteFontFamily(t->ui_family);
        t->ui_family = NULL;
    }
    if (t->mono_family) {
        GdipDeleteFontFamily(t->mono_family);
        t->mono_family = NULL;
    }
}

/* 整帧绘制前的全局质量设置：抗锯齿、半像素偏移、高质量插值与字体渲染。
 * 半像素偏移让 1px 描边落在像素中心，避免发虚；每帧只需调用一次。 */
void ui_prepare(GpGraphics *g)
{
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);
    GdipSetCompositingQuality(g, CompositingQualityHighQuality);
    GdipSetInterpolationMode(g, InterpolationModeHighQualityBicubic);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAliasGridFit);
}

/* ------------------------------------------------------------------------- */
/* Shapes                                                                    */
/* ------------------------------------------------------------------------- */

/* 构造圆角矩形路径。半径会被夹到 [0, min(w,h)/2]：
 * 夹紧后半径为 0 时直接返回直角矩形，省掉四条圆弧。 */
GpPath *ui_round_path(RectF r, float radius)
{
    GpPath *path = NULL;
    float d;
    float x = r.X;
    float y = r.Y;
    float w = r.Width;
    float h = r.Height;

    if (w <= 0.0f || h <= 0.0f)
        return NULL;
    if (radius > w * 0.5f)
        radius = w * 0.5f;
    if (radius > h * 0.5f)
        radius = h * 0.5f;
    if (radius < 0.0f)
        radius = 0.0f;

    if (GdipCreatePath(FillModeWinding, &path) != Ok)
        return NULL;
    if (radius <= 0.1f) {
        GdipAddPathRectangle(path, x, y, w, h);
        return path;
    }
    d = radius * 2.0f;
    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
    return path;
}

/* 把当前裁剪区替换成圆角矩形（CombineModeReplace，不是叠加）。
 * 调用方画完内容后必须自己 GdipResetClip，否则后续绘制会被裁掉。 */
void ui_clip_round(GpGraphics *g, RectF r, float radius)
{
    GpPath *path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    GdipSetClipPath(g, path, CombineModeReplace);
    GdipDeletePath(path);
}

/* 用纯色填充圆角矩形；宽高非正或半径非法时静默跳过。 */
void ui_fill_round(GpGraphics *g, RectF r, float radius, ARGB color)
{
    GpPath *path;
    GpSolidFill *brush = NULL;

    if (r.Width <= 0.0f || r.Height <= 0.0f)
        return;
    path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    if (GdipCreateSolidFill(color, &brush) == Ok) {
        GdipFillPath(g, brush, path);
        GdipDeleteBrush((GpBrush *)brush);
    }
    GdipDeletePath(path);
}

/* 用线性渐变填充圆角矩形：vertical 从上到下，diagonal 沿对角线。
 * WrapModeTileFlipXY 保证渐变溢出时颜色连续，不会出现硬边。 */
void ui_fill_gradient(GpGraphics *g, RectF r, float radius,
                      ARGB top, ARGB bottom, int diagonal)
{
    GpPath *path;
    GpLineGradient *brush = NULL;

    if (r.Width <= 0.0f || r.Height <= 0.0f)
        return;
    path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    if (GdipCreateLineBrushFromRect(&r, top, bottom,
                                    diagonal ? LinearGradientModeForwardDiagonal
                                             : LinearGradientModeVertical,
                                    WrapModeTileFlipXY, &brush) == Ok) {
        GdipFillPath(g, (GpBrush *)brush, path);
        GdipDeleteBrush((GpBrush *)brush);
    }
    GdipDeletePath(path);
}

void ui_stroke_round(GpGraphics *g, RectF r, float radius, ARGB color,
                     float width)
{
    GpPath *path;
    GpPen *pen = NULL;

    if (r.Width <= 0.0f || r.Height <= 0.0f)
        return;
    path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    if (GdipCreatePen1(color, width, UnitPixel, &pen) == Ok) {
        GdipSetPenLineJoin(pen, LineJoinRound);
        GdipDrawPath(g, pen, path);
        GdipDeletePen(pen);
    }
    GdipDeletePath(path);
}

/* 圆角矩形描边。圆角连接用 LineJoinRound，1px 细线才不会出现尖角。 */

/* 虚线圆角描边，用于拖放区的点状边框（DashStyleDot）。 */
void ui_stroke_round_dashed(GpGraphics *g, RectF r, float radius, ARGB color,
                            float width)
{
    GpPath *path;
    GpPen *pen = NULL;

    if (r.Width <= 0.0f || r.Height <= 0.0f)
        return;
    path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    if (GdipCreatePen1(color, width, UnitPixel, &pen) == Ok) {
        GdipSetPenLineJoin(pen, LineJoinRound);
        GdipSetPenDashStyle(pen, DashStyleDot);
        GdipDrawPath(g, pen, path);
        GdipDeletePen(pen);
    }
    GdipDeletePath(path);
}

/* 卡片阴影：把圆角矩形下移 dy、左右各扩 1px 后填一层半透明深色。
 * 这是“假阴影”，只画一圈柔和的底色，比真正的模糊便宜得多。 */
void ui_shadow(GpGraphics *g, RectF r, float radius, int alpha, float dy)
{
    RectF s = r;
    s.Y += dy;
    s.X -= 1.0f;
    s.Width += 2.0f;
    s.Height += 2.0f;
    ui_fill_round(g, s, radius + 1.0f, ui_rgba(33, 28, 25, alpha));
}

/* 标准卡片 = 阴影 + 白底 + 1px 描边，全应用统一走这里，保证圆角与
 * 描边颜色一致。 */
void ui_card(GpGraphics *g, RectF r, float radius)
{
    ui_shadow(g, r, radius, 8, 3.0f);
    ui_fill_round(g, r, radius, UI_RGB(254, 254, 254));
    ui_stroke_round(g, r, radius, UI_RGB(233, 230, 226), 1.0f);
}

/* 画一条圆头直线，用于分隔线、树图连线等。 */
void ui_line(GpGraphics *g, float x1, float y1, float x2, float y2,
             ARGB color, float width)
{
    GpPen *pen = NULL;
    if (GdipCreatePen1(color, width, UnitPixel, &pen) == Ok) {
        GdipSetPenStartCap(pen, LineCapRound);
        GdipSetPenEndCap(pen, LineCapRound);
        GdipDrawLine(g, pen, x1, y1, x2, y2);
        GdipDeletePen(pen);
    }
}

/* 实心圆（圆心 + 半径）。半径 <= 0 时直接返回，避免画退化的椭圆。 */
void ui_circle(GpGraphics *g, float cx, float cy, float radius, ARGB color)
{
    GpSolidFill *brush = NULL;
    if (radius <= 0.0f)
        return;
    if (GdipCreateSolidFill(color, &brush) == Ok) {
        GdipFillEllipse(g, brush, cx - radius, cy - radius, radius * 2.0f,
                        radius * 2.0f);
        GdipDeleteBrush((GpBrush *)brush);
    }
}

/* 空心圆环，用于背景装饰与环形进度条的轨道。 */
void ui_circle_stroke(GpGraphics *g, float cx, float cy, float radius,
                      ARGB color, float width)
{
    GpPen *pen = NULL;
    if (radius <= 0.0f)
        return;
    if (GdipCreatePen1(color, width, UnitPixel, &pen) == Ok) {
        GdipDrawEllipse(g, pen, cx - radius, cy - radius, radius * 2.0f,
                        radius * 2.0f);
        GdipDeletePen(pen);
    }
}

/* 水平进度条：先铺整条轨道，再按比例画填充段。
 * fraction 会被夹到 [0,1]；填充宽度不足一个圆角高度时按最小胶囊绘制，
 * 这样 1% 的进度看起来也是一个圆点而不是尖刺。 */
void ui_bar(GpGraphics *g, RectF r, float fraction, ARGB track, ARGB fill)
{
    float w;
    ui_fill_round(g, r, r.Height * 0.5f, track);
    if (fraction <= 0.0f)
        return;
    fraction = ui_clamp(fraction, 0.0f, 1.0f);
    w = r.Width * fraction;
    if (w < r.Height)
        w = r.Height;
    if (w > r.Width)
        w = r.Width;
    ui_fill_round(g, ui_rect(r.X, r.Y, w, r.Height), r.Height * 0.5f, fill);
}

/* 环形进度图（甜甜圈）：先画整圈轨道，再沿 -90° 起点顺时针画渐变弧。
 * thickness 是环宽，弧的矩形向内收缩半个环宽以免超出外框；
 * 接近 100% 时直接画整圆，避免圆弧首尾出现接缝。 */
void ui_donut(GpGraphics *g, RectF r, float thickness, float fraction,
              ARGB track, ARGB start, ARGB end)
{
    GpPen *pen = NULL;
    GpLineGradient *brush = NULL;
    RectF arc;
    float sweep;

    fraction = ui_clamp(fraction, 0.0f, 1.0f);
    arc = ui_rect(r.X + thickness * 0.5f, r.Y + thickness * 0.5f,
                  r.Width - thickness, r.Height - thickness);

    if (GdipCreatePen1(track, thickness, UnitPixel, &pen) == Ok) {
        GdipDrawEllipse(g, pen, arc.X, arc.Y, arc.Width, arc.Height);
        GdipDeletePen(pen);
    }
    if (fraction <= 0.001f)
        return;

    if (GdipCreateLineBrushFromRect(&r, start, end,
                                    LinearGradientModeForwardDiagonal,
                                    WrapModeTileFlipXY, &brush) != Ok)
        return;
    if (GdipCreatePen2((GpBrush *)brush, thickness, UnitPixel, &pen) == Ok) {
        GdipSetPenStartCap(pen, LineCapRound);
        GdipSetPenEndCap(pen, LineCapRound);
        if (fraction >= 0.999f) {
            GdipDrawEllipse(g, pen, arc.X, arc.Y, arc.Width, arc.Height);
        } else {
            sweep = 360.0f * fraction;
            if (sweep < 0.5f)
                sweep = 0.5f;
            GdipDrawArc(g, pen, arc.X, arc.Y, arc.Width, arc.Height,
                        -90.0f, sweep);
        }
        GdipDeletePen(pen);
    }
    GdipDeleteBrush((GpBrush *)brush);
}

/* ------------------------------------------------------------------------- */
/* Text                                                                      */
/* ------------------------------------------------------------------------- */

/* 按“对齐方式 + 是否贴顶”挑一个预建好的 StringFormat。 */
static GpStringFormat *pick_format(UiTheme *t, UiAlign align, int top)
{
    if (top)
        return align == UI_ALIGN_CENTER ? t->center_top : t->left_top;
    if (align == UI_ALIGN_CENTER)
        return t->center;
    if (align == UI_ALIGN_RIGHT)
        return t->right;
    return t->left;
}

/* 单行文本，垂直居中；超出宽度时省略号截断（见 make_format）。 */
void ui_text(UiTheme *t, GpGraphics *g, const wchar_t *text, RectF r,
             GpFont *font, ARGB color, UiAlign align)
{
    GpSolidFill *brush = NULL;
    GpStringFormat *fmt;

    if (t == NULL || text == NULL || text[0] == L'\0' || font == NULL)
        return;
    if (r.Width <= 1.0f || r.Height <= 1.0f)
        return;
    fmt = pick_format(t, align, 0);
    if (fmt == NULL)
        return;
    if (GdipCreateSolidFill(color, &brush) != Ok)
        return;
    GdipDrawString(g, text, -1, font, &r, fmt, (GpBrush *)brush);
    GdipDeleteBrush((GpBrush *)brush);
}

/* 单行文本，贴矩形顶部；表格、列表行用它来对齐第一行基线。 */
void ui_text_top(UiTheme *t, GpGraphics *g, const wchar_t *text, RectF r,
                 GpFont *font, ARGB color, UiAlign align)
{
    GpSolidFill *brush = NULL;
    GpStringFormat *fmt;

    if (t == NULL || text == NULL || text[0] == L'\0' || font == NULL)
        return;
    if (r.Width <= 1.0f || r.Height <= 1.0f)
        return;
    fmt = pick_format(t, align, 1);
    if (fmt == NULL)
        return;
    if (GdipCreateSolidFill(color, &brush) != Ok)
        return;
    GdipDrawString(g, text, -1, font, &r, fmt, (GpBrush *)brush);
    GdipDeleteBrush((GpBrush *)brush);
}

/* 多行文本：按矩形宽度自动换行，center 控制每行是否居中。 */
void ui_text_wrap(UiTheme *t, GpGraphics *g, const wchar_t *text, RectF r,
                  GpFont *font, ARGB color, int center)
{
    GpSolidFill *brush = NULL;
    GpStringFormat *fmt;

    if (t == NULL || text == NULL || text[0] == L'\0' || font == NULL)
        return;
    if (r.Width <= 1.0f || r.Height <= 1.0f)
        return;
    fmt = center ? t->wrap_center : t->wrap;
    if (fmt == NULL)
        return;
    if (GdipCreateSolidFill(color, &brush) != Ok)
        return;
    GdipDrawString(g, text, -1, font, &r, fmt, (GpBrush *)brush);
    GdipDeleteBrush((GpBrush *)brush);
}

/* 量一段文本的实际宽度，用于让胶囊标签、按钮按内容自适应。
 * 布局矩形给得足够大（4096x200），避免测量时被换行影响结果。 */
float ui_text_width(UiTheme *t, GpGraphics *g, const wchar_t *text, GpFont *font)
{
    RectF layout;
    RectF bounds;
    if (t == NULL || text == NULL || font == NULL)
        return 0.0f;
    layout = ui_rect(0.0f, 0.0f, 4096.0f, 200.0f);
    memset(&bounds, 0, sizeof(bounds));
    if (GdipMeasureString(g, text, -1, font, &layout, t->left, &bounds, NULL,
                          NULL) != Ok)
        return 0.0f;
    return bounds.Width;
}

/* ------------------------------------------------------------------------- */
/* Icons                                                                     */
/* ------------------------------------------------------------------------- */

/* 图标专用画笔：圆头圆角，保证折线的拐点不出现缺口。 */
static void icon_pen(GpGraphics *g, GpPen **pen, ARGB color, float width)
{
    (void)g;
    if (GdipCreatePen1(color, width, UnitPixel, pen) == Ok) {
        GdipSetPenStartCap(*pen, LineCapRound);
        GdipSetPenEndCap(*pen, LineCapRound);
        GdipSetPenLineJoin(*pen, LineJoinRound);
    }
}

/* 线性图标。所有图形都按 24x24 的网格设计，再用 IX/IY/IW/IH 四个宏
 * 等比缩放到 box 里，因此同一个图标在 16px 和 108px 下形状一致。
 *
 * 图标的语义：
 *   ICON_OPEN/COMPRESS/EXPAND  打开文件、压缩（向下箭头）、解压（向上箭头）
 *   ICON_FILE/ARCHIVE          普通文件、归档文件（带拉链的盒子）
 *   ICON_TREE/TABLE/CHART      哈夫曼树、编码表、统计视图
 *   ICON_CHECK/ALERT/INFO      成功、警告、说明
 *   ICON_COPY/FOLDER/SHIELD    复制、打开所在文件夹、隐私保护
 *   ICON_MINUS/PLUS/FIT        树图缩放控制
 *   ICON_SPARK/LEAF            装饰性的星芒与叶子
 */
void ui_icon(UiTheme *t, GpGraphics *g, UiIcon icon, RectF box, ARGB color,
             float stroke)
{
    float sx, sy;
    GpPen *pen = NULL;

    (void)t;
    if (box.Width <= 0.0f || box.Height <= 0.0f)
        return;
    sx = box.Width / 24.0f;
    sy = box.Height / 24.0f;
#define IX(v) (box.X + (v) * sx)
#define IY(v) (box.Y + (v) * sy)
#define IW(v) ((v) * sx)
#define IH(v) ((v) * sy)
    icon_pen(g, &pen, color, stroke);
    if (pen == NULL)
        return;

    switch (icon) {
    case ICON_OPEN:
        GdipDrawLine(g, pen, IX(3), IY(8), IX(9), IY(8));
        GdipDrawLine(g, pen, IX(3), IY(8), IX(5), IY(5));
        GdipDrawLine(g, pen, IX(5), IY(5), IX(10), IY(5));
        GdipDrawLine(g, pen, IX(10), IY(5), IX(12), IY(8));
        GdipDrawLine(g, pen, IX(3), IY(8), IX(3), IY(20));
        GdipDrawLine(g, pen, IX(3), IY(20), IX(21), IY(20));
        GdipDrawLine(g, pen, IX(21), IY(20), IX(21), IY(8));
        GdipDrawLine(g, pen, IX(21), IY(8), IX(9), IY(8));
        break;
    case ICON_COMPRESS:
        GdipDrawLine(g, pen, IX(5), IY(15), IX(5), IY(20));
        GdipDrawLine(g, pen, IX(5), IY(20), IX(19), IY(20));
        GdipDrawLine(g, pen, IX(19), IY(20), IX(19), IY(15));
        GdipDrawLine(g, pen, IX(12), IY(4), IX(12), IY(14));
        GdipDrawLine(g, pen, IX(8), IY(10), IX(12), IY(14));
        GdipDrawLine(g, pen, IX(12), IY(14), IX(16), IY(10));
        break;
    case ICON_EXPAND:
        GdipDrawLine(g, pen, IX(5), IY(20), IX(5), IY(15));
        GdipDrawLine(g, pen, IX(5), IY(20), IX(19), IY(20));
        GdipDrawLine(g, pen, IX(19), IY(20), IX(19), IY(15));
        GdipDrawLine(g, pen, IX(12), IY(20), IX(12), IY(7));
        GdipDrawLine(g, pen, IX(8), IY(11), IX(12), IY(7));
        GdipDrawLine(g, pen, IX(12), IY(7), IX(16), IY(11));
        break;
    case ICON_CLOSE:
        GdipDrawLine(g, pen, IX(7), IY(7), IX(17), IY(17));
        GdipDrawLine(g, pen, IX(17), IY(7), IX(7), IY(17));
        break;
    case ICON_FILE: {
        /* 文件轮廓用一个五点多边形 + 右上角折角，再补两条文字线。 */
        GpPath *p = NULL;
        GpPointF pts[5];
        pts[0].X = IX(6);  pts[0].Y = IY(3);
        pts[1].X = IX(14); pts[1].Y = IY(3);
        pts[2].X = IX(19); pts[2].Y = IY(8);
        pts[3].X = IX(19); pts[3].Y = IY(21);
        pts[4].X = IX(6);  pts[4].Y = IY(21);
        if (GdipCreatePath(FillModeWinding, &p) == Ok) {
            GdipAddPathLine2(p, pts, 5);
            GdipClosePathFigure(p);
            GdipDrawPath(g, pen, p);
            GdipDeletePath(p);
        }
        GdipDrawLine(g, pen, IX(14), IY(3), IX(14), IY(8));
        GdipDrawLine(g, pen, IX(14), IY(8), IX(19), IY(8));
        GdipDrawLine(g, pen, IX(9), IY(12), IX(16), IY(12));
        GdipDrawLine(g, pen, IX(9), IY(16), IX(16), IY(16));
        break;
    }
    case ICON_ARCHIVE:
        GdipDrawRectangle(g, pen, IX(3), IY(7), IW(18), IH(14));
        GdipDrawRectangle(g, pen, IX(2), IY(3.5f), IW(20), IH(4.5f));
        GdipDrawLine(g, pen, IX(9), IY(14), IX(15), IY(14));
        GdipDrawLine(g, pen, IX(11), IY(17), IX(13), IY(17));
        break;
    case ICON_CHART:
        GdipDrawArc(g, pen, IX(3), IY(3), IW(18), IH(18), -90.0f, 290.0f);
        GdipDrawLine(g, pen, IX(12), IY(12), IX(12), IY(3));
        GdipDrawLine(g, pen, IX(12), IY(12), IX(20), IY(12));
        break;
    case ICON_TREE:
        GdipDrawEllipse(g, pen, IX(9), IY(2), IW(6), IH(6));
        GdipDrawEllipse(g, pen, IX(2), IY(16), IW(6), IH(6));
        GdipDrawEllipse(g, pen, IX(16), IY(16), IW(6), IH(6));
        GdipDrawLine(g, pen, IX(12), IY(8), IX(5), IY(16));
        GdipDrawLine(g, pen, IX(12), IY(8), IX(19), IY(16));
        break;
    case ICON_TABLE:
        GdipDrawRectangle(g, pen, IX(3), IY(4), IW(18), IH(16));
        GdipDrawLine(g, pen, IX(3), IY(9), IX(21), IY(9));
        GdipDrawLine(g, pen, IX(3), IY(15), IX(21), IY(15));
        GdipDrawLine(g, pen, IX(9), IY(4), IX(9), IY(20));
        GdipDrawLine(g, pen, IX(15), IY(4), IX(15), IY(20));
        break;
    case ICON_CHECK:
        GdipDrawLine(g, pen, IX(4), IY(12), IX(9), IY(17));
        GdipDrawLine(g, pen, IX(9), IY(17), IX(20), IY(6));
        break;
    case ICON_COPY:
        ui_stroke_round(g, ui_rect(IX(8), IY(8), IW(12), IH(12)),
                        2.0f * sx, color, stroke);
        ui_stroke_round(g, ui_rect(IX(4), IY(4), IW(12), IH(12)),
                        2.0f * sx, color, stroke);
        break;
    case ICON_MINUS:
        GdipDrawLine(g, pen, IX(5), IY(12), IX(19), IY(12));
        break;
    case ICON_PLUS:
        GdipDrawLine(g, pen, IX(5), IY(12), IX(19), IY(12));
        GdipDrawLine(g, pen, IX(12), IY(5), IX(12), IY(19));
        break;
    case ICON_FIT:
        GdipDrawLine(g, pen, IX(4), IY(9), IX(4), IY(4));
        GdipDrawLine(g, pen, IX(4), IY(4), IX(9), IY(4));
        GdipDrawLine(g, pen, IX(15), IY(4), IX(20), IY(4));
        GdipDrawLine(g, pen, IX(20), IY(4), IX(20), IY(9));
        GdipDrawLine(g, pen, IX(4), IY(15), IX(4), IY(20));
        GdipDrawLine(g, pen, IX(4), IY(20), IX(9), IY(20));
        GdipDrawLine(g, pen, IX(15), IY(20), IX(20), IY(20));
        GdipDrawLine(g, pen, IX(20), IY(20), IX(20), IY(15));
        break;
    case ICON_INFO:
        GdipDrawEllipse(g, pen, IX(3), IY(3), IW(18), IH(18));
        ui_circle(g, IX(12), IY(8), 1.25f * sx, color);
        GdipDrawLine(g, pen, IX(12), IY(11), IX(12), IY(17));
        break;
    case ICON_SHIELD: {
        /* 盾牌：顶部直线 + 两侧贝塞尔曲线收到底部尖角，中间一个对勾。 */
        GpPath *p = NULL;
        if (GdipCreatePath(FillModeWinding, &p) == Ok) {
            GdipAddPathLine(p, IX(12), IY(3), IX(20), IY(6));
            GdipAddPathLine(p, IX(20), IY(6), IX(20), IY(12));
            GdipAddPathBezier(p, IX(20), IY(12), IX(20), IY(17), IX(16), IY(20),
                              IX(12), IY(21));
            GdipAddPathBezier(p, IX(12), IY(21), IX(8), IY(20), IX(4), IY(17),
                              IX(4), IY(12));
            GdipAddPathLine(p, IX(4), IY(12), IX(4), IY(6));
            GdipAddPathLine(p, IX(4), IY(6), IX(12), IY(3));
            GdipClosePathFigure(p);
            GdipDrawPath(g, pen, p);
            GdipDeletePath(p);
        }
        GdipDrawLine(g, pen, IX(8), IY(12), IX(11), IY(15));
        GdipDrawLine(g, pen, IX(11), IY(15), IX(16), IY(9));
        break;
    }
    case ICON_SPARK: {
        /* 八角星芒：八个顶点交替内外，用填充路径画成实心。 */
        GpPath *p = NULL;
        GpSolidFill *brush = NULL;
        if (GdipCreatePath(FillModeWinding, &p) == Ok) {
            GdipAddPathLine(p, IX(12), IY(2), IX(14), IY(10));
            GdipAddPathLine(p, IX(14), IY(10), IX(22), IY(12));
            GdipAddPathLine(p, IX(22), IY(12), IX(14), IY(14));
            GdipAddPathLine(p, IX(14), IY(14), IX(12), IY(22));
            GdipAddPathLine(p, IX(12), IY(22), IX(10), IY(14));
            GdipAddPathLine(p, IX(10), IY(14), IX(2), IY(12));
            GdipAddPathLine(p, IX(2), IY(12), IX(10), IY(10));
            GdipAddPathLine(p, IX(10), IY(10), IX(12), IY(2));
            GdipClosePathFigure(p);
            if (GdipCreateSolidFill(color, &brush) == Ok) {
                GdipFillPath(g, (GpBrush *)brush, p);
                GdipDeleteBrush((GpBrush *)brush);
            }
            GdipDeletePath(p);
        }
        break;
    }
    case ICON_FOLDER:
        GdipDrawLine(g, pen, IX(3), IY(7), IX(9), IY(7));
        GdipDrawLine(g, pen, IX(9), IY(7), IX(11), IY(9));
        GdipDrawLine(g, pen, IX(11), IY(9), IX(21), IY(9));
        GdipDrawLine(g, pen, IX(21), IY(9), IX(21), IY(20));
        GdipDrawLine(g, pen, IX(21), IY(20), IX(3), IY(20));
        GdipDrawLine(g, pen, IX(3), IY(20), IX(3), IY(7));
        break;
    case ICON_ALERT:
        GdipDrawLine(g, pen, IX(12), IY(3), IX(22), IY(21));
        GdipDrawLine(g, pen, IX(22), IY(21), IX(2), IY(21));
        GdipDrawLine(g, pen, IX(2), IY(21), IX(12), IY(3));
        GdipDrawLine(g, pen, IX(12), IY(9), IX(12), IY(15));
        ui_circle(g, IX(12), IY(18), 1.2f * sx, color);
        break;
    case ICON_LEAF:
        ui_circle(g, IX(12), IY(12), 5.0f * sx, color);
        break;
    default:
        break;
    }
    GdipDeletePen(pen);
#undef IX
#undef IY
#undef IW
#undef IH
}
