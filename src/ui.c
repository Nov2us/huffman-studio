/*
 * ui.c - GDI+ flat-API drawing helpers.
 *
 * Keeping all primitives here means the application code reads like a layout
 * description instead of a wall of GDI+ calls.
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

static GpFont *make_font(GpFontFamily *family, float size, INT style)
{
    GpFont *font = NULL;
    if (family == NULL)
        return NULL;
    if (GdipCreateFont(family, size, style, UnitPixel, &font) != Ok)
        return NULL;
    return font;
}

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

    t->f9b = make_font(t->ui_family, 9.5f, FontStyleBold);
    t->f10 = make_font(t->ui_family, 10.0f, FontStyleRegular);
    t->f10b = make_font(t->ui_family, 10.0f, FontStyleBold);
    t->f11 = make_font(t->ui_family, 11.0f, FontStyleRegular);
    t->f12 = make_font(t->ui_family, 12.0f, FontStyleRegular);
    t->f13 = make_font(t->ui_family, 13.0f, FontStyleRegular);
    t->f13b = make_font(t->ui_family, 13.0f, FontStyleBold);
    t->f15b = make_font(t->ui_family, 15.0f, FontStyleBold);
    t->f17b = make_font(t->ui_family, 17.0f, FontStyleBold);
    t->f20b = make_font(t->ui_family, 20.0f, FontStyleBold);
    t->f24b = make_font(t->ui_family, 24.0f, FontStyleBold);
    t->f27b = make_font(t->ui_family, 27.0f, FontStyleBold);
    t->f30b = make_font(t->ui_family, 30.0f, FontStyleBold);
    t->mono10 = make_font(t->mono_family, 10.0f, FontStyleRegular);
    t->mono11 = make_font(t->mono_family, 11.0f, FontStyleRegular);
    t->mono12 = make_font(t->mono_family, 12.0f, FontStyleRegular);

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

void ui_clip_round(GpGraphics *g, RectF r, float radius)
{
    GpPath *path = ui_round_path(r, radius);
    if (path == NULL)
        return;
    GdipSetClipPath(g, path, CombineModeReplace);
    GdipDeletePath(path);
}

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

void ui_shadow(GpGraphics *g, RectF r, float radius, int alpha, float dy)
{
    RectF s = r;
    s.Y += dy;
    s.X -= 1.0f;
    s.Width += 2.0f;
    s.Height += 2.0f;
    ui_fill_round(g, s, radius + 1.0f, ui_rgba(17, 20, 45, alpha));
}

void ui_card(GpGraphics *g, RectF r, float radius)
{
    ui_shadow(g, r, radius, 8, 3.0f);
    ui_fill_round(g, r, radius, UI_RGB(255, 255, 255));
    ui_stroke_round(g, r, radius, UI_RGB(233, 236, 244), 1.0f);
}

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

static void icon_pen(GpGraphics *g, GpPen **pen, ARGB color, float width)
{
    (void)g;
    if (GdipCreatePen1(color, width, UnitPixel, pen) == Ok) {
        GdipSetPenStartCap(*pen, LineCapRound);
        GdipSetPenEndCap(*pen, LineCapRound);
        GdipSetPenLineJoin(*pen, LineJoinRound);
    }
}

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
