/*
 * app_ui.c - the painted half of Huffman Studio.
 *
 * Layout is expressed in logical pixels.  main.c scales the GDI+ world
 * transform for DPI, so every coordinate here is resolution independent.
 */
#include "app_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ------------------------------------------------------------------------- */
/* Palette                                                                   */
/* ------------------------------------------------------------------------- */

#define C_BG          UI_RGB(248, 244, 238)
#define C_SURFACE     UI_RGB(255, 255, 255)
#define C_INK         UI_RGB(43, 38, 34)
#define C_INK_SOFT    UI_RGB(74, 66, 58)
#define C_MUTED       UI_RGB(122, 111, 100)
#define C_FAINT       UI_RGB(162, 150, 138)
#define C_BORDER      UI_RGB(233, 223, 211)
#define C_BORDER_SOFT UI_RGB(244, 237, 228)
#define C_PRIMARY     UI_RGB(181, 82, 57)
#define C_PRIMARY_2   UI_RGB(199, 124, 58)
#define C_PRIMARY_3   UI_RGB(154, 70, 49)
#define C_PRIMARY_SOFT UI_RGB(249, 233, 225)
#define C_CYAN        UI_RGB(224, 164, 88)
#define C_GREEN       UI_RGB(62, 124, 92)
#define C_GREEN_SOFT  UI_RGB(234, 242, 236)
#define C_AMBER       UI_RGB(184, 118, 47)
#define C_AMBER_SOFT  UI_RGB(251, 241, 226)
#define C_RED         UI_RGB(176, 74, 56)
#define C_RED_SOFT    UI_RGB(250, 233, 228)
#define C_NAVY_TOP    UI_RGB(251, 243, 233)
#define C_NAVY_BOTTOM UI_RGB(248, 244, 238)
#define C_NAV_TEXT    UI_RGB(92, 85, 78)
#define C_NAV_MUTED   UI_RGB(150, 137, 124)
#define C_TECH_BG     UI_RGB(252, 246, 238)
#define C_TECH_BG_2   UI_RGB(247, 235, 222)
#define C_TECH_EDGE   UI_RGB(232, 216, 199)
#define C_TECH_CYAN   UI_RGB(181, 82, 57)
#define C_TECH_INDIGO UI_RGB(199, 124, 58)
#define C_TECH_TEXT   UI_RGB(58, 50, 43)
#define C_TECH_MUTED  UI_RGB(140, 128, 116)

#define CARD_RADIUS 16.0f

typedef enum {
    BTN_PRIMARY,
    BTN_SECONDARY,
    BTN_GHOST
} BtnStyle;

typedef struct {
    float side_w;
    float content_x;
    float content_w;
    float content_right;
    int   compact;
    float eyebrow_y;
    float title_y;
    float subtitle_y;
    float button_y;
    float file_y;
    float file_h;
    float tabs_y;
    float tabs_h;
    float content_y;
    float content_bottom;
} Layout;

/* 缓出曲线：t*t*(3-2t) 的 smoothstep，用于标签页滑动和弹层淡入。 */
static float ease_out(float t)
{
    float inv;
    t = ui_clamp(t, 0.0f, 1.0f);
    inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

/* 只替换 ARGB 的 alpha 通道，保留原色。 */
static ARGB with_alpha(ARGB color, int alpha)
{
    return (color & 0x00FFFFFFu) | ((ARGB)(alpha & 0xFF) << 24);
}

/* 计算整页布局：侧栏宽度、内容区、标题栏、文件卡、标签栏和面板的位置。
 *
 * 宽度 < 940 时进入紧凑模式（侧栏更窄、标题更小、文件卡信息折叠），
 * 高度不足时同样压缩纵向间距。所有坐标都是 96 DPI 逻辑像素，
 * 由 main.c 统一缩放到物理像素。 */
static void compute_layout(App *app, Layout *l)
{
    l->side_w = app->width < 1120 ? 224.0f : 236.0f;
    l->content_x = l->side_w + (app->width < 1120 ? 22.0f : 28.0f);
    l->content_w = (float)app->width - l->content_x -
                   (app->width < 1120 ? 22.0f : 28.0f);
    if (l->content_w < 600)
        l->content_w = 600;
    l->content_right = l->content_x + l->content_w;
    l->compact = app->height < 740;
    if (l->compact) {
        l->eyebrow_y = 6.0f;
        l->title_y = 24.0f;
        l->subtitle_y = 60.0f;
        l->button_y = 10.0f;
        l->file_y = 78.0f;
        l->file_h = 80.0f;
        l->tabs_h = 36.0f;
    } else {
        l->eyebrow_y = 10.0f;
        l->title_y = 27.0f;
        l->subtitle_y = 68.0f;
        l->button_y = 22.0f;
        l->file_y = 92.0f;
        l->file_h = 88.0f;
        l->tabs_h = 38.0f;
    }
    l->tabs_y = l->file_y + l->file_h + 12.0f;
    l->content_y = l->tabs_y + l->tabs_h + 14.0f;
    l->content_bottom = (float)app->height - 20.0f;
}

/* 把字节数格式化成 "35.4 KB" 这类短文本（1024 进制，保留一位小数）。 */
static void format_compact(uint64_t value, wchar_t *out, size_t count)
{
    if (value >= 1000000)
        swprintf(out, count, L"%.1fM", (double)value / 1000000.0);
    else if (value >= 1000)
        swprintf(out, count, L"%.1fK", (double)value / 1000.0);
    else
        swprintf(out, count, L"%llu", (unsigned long long)value);
}

/* ------------------------------------------------------------------------- */
/* Building blocks                                                           */
/* ------------------------------------------------------------------------- */

/* 画一个胶囊标签：底色浅、字色同色系，用于“原始文件”“无损压缩”等状态。 */
static void draw_pill(UiTheme *t, GpGraphics *g, RectF r, const wchar_t *text,
                      GpFont *font, ARGB bg, ARGB fg)
{
    ui_fill_round(g, r, r.Height * 0.5f, bg);
    ui_text(t, g, text, r, font, fg, UI_ALIGN_CENTER);
}

/* 画主按钮。variant 决定外观：
 * 0 主色实心（陶土红）、1 白底细边、2 浅底无边框；
 * 悬停时整体提亮/加深，按下时轻微下沉，禁用时降低对比度。 */
static void draw_button(App *app, GpGraphics *g, RectF r, const wchar_t *text,
                        UiIcon icon, BtnStyle style, int enabled, int id)
{
    int hover = enabled && app->hover == id;
    int pressed = enabled && app->pressed == id;
    float tw, total, content_x;
    ARGB fg, icon_color;
    GpFont *font = app->ui.f13b;

    if (hover)
        r.Y -= 1.0f;
    if (pressed)
        r.Y += 1.0f;

    if (!enabled) {
        ui_fill_round(g, r, 10.0f, UI_RGB(246, 245, 244));
        ui_stroke_round(g, r, 10.0f, UI_RGB(231, 227, 223), 1.0f);
        fg = UI_RGB(176, 170, 163);
        icon_color = fg;
    } else if (style == BTN_PRIMARY) {
        ui_shadow(g, r, 10.0f, pressed ? 18 : 34, 3.0f);
        ui_fill_gradient(g, r, 10.0f,
                         pressed ? C_PRIMARY_3 : (hover ? UI_RGB(193, 102, 68)
                                                       : UI_RGB(176, 96, 72)),
                         pressed ? UI_RGB(150, 66, 46) : C_PRIMARY, 0);
        fg = UI_RGB(255, 255, 255);
        icon_color = fg;
    } else if (style == BTN_SECONDARY) {
        ui_fill_round(g, r, 10.0f, hover ? UI_RGB(252, 251, 251) : C_SURFACE);
        ui_stroke_round(g, r, 10.0f,
                        hover ? UI_RGB(216, 212, 207) : C_BORDER, 1.0f);
        fg = UI_RGB(57, 50, 45);
        icon_color = UI_RGB(121, 115, 109);
    } else {
        ui_fill_round(g, r, 10.0f, hover ? UI_RGB(246, 246, 245)
                                          : ui_rgba(214, 163, 98, 255));
        fg = UI_RGB(92, 87, 82);
        icon_color = UI_RGB(127, 121, 116);
    }

    tw = ui_text_width(&app->ui, g, text, font);
    total = 17.0f + 7.0f + tw;
    content_x = r.X + (r.Width - total) * 0.5f;
    if (icon != ICON_FILE || tw > 0.0f) {
        ui_icon(&app->ui, g, icon,
                ui_rect(content_x, r.Y + (r.Height - 16.0f) * 0.5f, 16.0f, 16.0f),
                icon_color, 1.6f);
    }
    ui_text(&app->ui, g, text,
            ui_rect(content_x + 24.0f, r.Y, tw + 3.0f, r.Height),
            font, fg, UI_ALIGN_LEFT);
    if (enabled && id != HIT_NONE)
        app_hit_add(app, id, r);
}

/* 方形图标按钮（树页的 −/+/适应 和表格页的复制），同样带悬停/按下/禁用态。 */
static void draw_icon_button(App *app, GpGraphics *g, RectF r, UiIcon icon,
                             int id, int danger)
{
    int hover = app->hover == id;
    int pressed = app->pressed == id;
    if (hover)
        ui_fill_round(g, r, 8.0f,
                      danger ? C_RED_SOFT : UI_RGB(247, 247, 246));
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + (r.Width - 16.0f) * 0.5f,
                    r.Y + (r.Height - 16.0f) * 0.5f + (pressed ? 1.0f : 0.0f),
                    16.0f, 16.0f),
            hover ? (danger ? C_RED : C_INK_SOFT) : UI_RGB(146, 140, 133),
            1.6f);
    app_hit_add(app, id, r);
}

/* 纯文字按钮（返回工作台、完成等），只画文字与很小的底色反馈。 */
static void draw_text_button(App *app, GpGraphics *g, RectF r,
                             const wchar_t *text, int id)
{
    int hover = app->hover == id;
    if (hover)
        ui_fill_round(g, r, 8.0f, UI_RGB(247, 247, 246));
    ui_text(&app->ui, g, text, r, app->ui.f10b,
            hover ? C_INK_SOFT : UI_RGB(110, 104, 98), UI_ALIGN_CENTER);
    app_hit_add(app, id, r);
}

/* ------------------------------------------------------------------------- */
/* Sidebar                                                                   */
/* ------------------------------------------------------------------------- */

/* 侧栏导航项：左侧 3px 竖条 + 小图标 + 文字。
 * 选中时是白色浮起胶囊 + 主色竖条，未选中时透明，悬停时浅色底。 */
static void draw_nav_item(App *app, GpGraphics *g, RectF r, UiIcon icon,
                          const wchar_t *text, int active, int id)
{
    int hover = app->hover == id;
    if (active) {
        ui_shadow(g, r, 10.0f, 26, 4.0f);
        ui_fill_round(g, r, 10.0f, UI_RGB(255, 254, 251));
        ui_stroke_round(g, r, 10.0f, UI_RGB(238, 230, 219), 1.0f);
        ui_fill_round(g, ui_rect(r.X, r.Y + 12.0f, 3.0f, r.Height - 24.0f),
                      1.5f, C_PRIMARY);
    } else if (hover) {
        ui_fill_round(g, r, 10.0f, ui_rgba(255, 253, 249, 190));
    }
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + 16.0f, r.Y + (r.Height - 16.0f) * 0.5f, 16.0f, 16.0f),
            active ? C_PRIMARY : C_NAV_MUTED, 1.6f);
    ui_text(&app->ui, g, text,
            ui_rect(r.X + 43.0f, r.Y, r.Width - 52.0f, r.Height),
            active ? app->ui.f13b : app->ui.f12,
            active ? C_INK : C_NAV_TEXT, UI_ALIGN_LEFT);
    app_hit_add(app, id, r);
}

/* 侧栏底部的小快捷卡片（当前未调用，保留给后续版本）。 */
static void draw_side_quick(App *app, GpGraphics *g, RectF r, UiIcon icon,
                            const wchar_t *text, int id)
{
    int hover = app->hover == id;
    if (hover)
        ui_fill_round(g, r, 9.0f, ui_rgba(255, 255, 255, 7));
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + 16.0f, r.Y + (r.Height - 15.0f) * 0.5f, 15.0f, 15.0f),
            hover ? UI_RGB(246, 226, 205) : C_NAV_MUTED, 1.6f);
    ui_text(&app->ui, g, text,
            ui_rect(r.X + 43.0f, r.Y, r.Width - 50.0f, r.Height),
            app->ui.f11, hover ? UI_RGB(233, 229, 225) : C_NAV_TEXT,
            UI_ALIGN_LEFT);
    app_hit_add(app, id, r);
}

/* 画整个左侧栏：品牌区（图标 + 名称 + 副标题）、导航列表、底部“本地处理”卡片，
 * 最右侧一条 1px 分隔线把侧栏和内容区分开。
 * 导航项由 draw_nav_item 绘制并登记热区 HIT_NAV_1/2。 */
static void draw_sidebar(App *app, GpGraphics *g, const Layout *l)
{
    RectF side = ui_rect(0, 0, l->side_w, (float)app->height);
    RectF logo, bottom_card;
    float nav_x = 12.0f;
    float nav_w = l->side_w - 24.0f;
    wchar_t version[96];

    app->r_sidebar = side;
    GdipSetClipRect(g, 0, 0, side.Width, side.Height, CombineModeReplace);
    ui_fill_gradient(g, side, 0, C_NAVY_TOP, C_NAVY_BOTTOM, 0);
    ui_circle(g, side.Width * 0.15f, (float)app->height - 40.0f, 120.0f,
              ui_rgba(199, 124, 58, 9));
    ui_circle_stroke(g, side.Width * 0.45f, (float)app->height - 10.0f, 150.0f,
                     ui_rgba(199, 124, 58, 26), 1.2f);
    ui_circle_stroke(g, side.Width * 0.45f, (float)app->height - 10.0f, 112.0f,
                     ui_rgba(224, 164, 88, 18), 1.0f);
    ui_line(g, side.Width - 0.5f, 0.0f, side.Width - 0.5f,
            (float)app->height, ui_rgba(120, 100, 80, 34), 1.0f);
    GdipResetClip(g);

    logo = ui_rect(20.0f, 20.0f, 40.0f, 40.0f);
    ui_shadow(g, logo, 12.0f, 55, 4.0f);
    ui_fill_gradient(g, logo, 12.0f, UI_RGB(191, 92, 62), UI_RGB(163, 71, 50), 1);
    ui_icon(&app->ui, g, ICON_TREE, ui_rect(30.0f, 30.0f, 20.0f, 20.0f),
            UI_RGB(255, 255, 255), 1.7f);
    ui_text(&app->ui, g, L"Huffman", ui_rect(70.0f, 23.0f, 140.0f, 22.0f),
            app->ui.f15b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"STUDIO", ui_rect(71.0f, 44.0f, 140.0f, 14.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
    ui_line(g, 20.0f, 82.0f, l->side_w - 20.0f, 82.0f,
            ui_rgba(70, 55, 45, 22), 1.0f);

    ui_text(&app->ui, g, L"导航", ui_rect(20.0f, 100.0f, 120.0f, 14.0f),
            app->ui.f9b, C_NAV_MUTED, UI_ALIGN_LEFT);
    draw_nav_item(app, g, ui_rect(nav_x, 120.0f, nav_w, 42.0f), ICON_CHART,
                  L"压缩工作台", 1, HIT_NAV_WORKBENCH);
    draw_nav_item(app, g, ui_rect(nav_x, 166.0f, nav_w, 42.0f), ICON_INFO,
                  L"关于软件", 0, HIT_NAV_ABOUT);

    bottom_card = ui_rect(12.0f, (float)app->height - 126.0f,
                          l->side_w - 24.0f, 78.0f);
    ui_fill_round(g, bottom_card, 12.0f, UI_RGB(255, 253, 249));
    ui_stroke_round(g, bottom_card, 12.0f, UI_RGB(238, 230, 219), 1.0f);
    ui_circle(g, bottom_card.X + 22.0f, bottom_card.Y + 23.0f, 11.0f,
              C_GREEN_SOFT);
    ui_icon(&app->ui, g, ICON_SHIELD,
            ui_rect(bottom_card.X + 15.0f, bottom_card.Y + 16.0f, 14.0f, 14.0f),
            C_GREEN, 1.5f);
    ui_text(&app->ui, g, L"本地处理",
            ui_rect(bottom_card.X + 40.0f, bottom_card.Y + 13.0f,
                    bottom_card.Width - 48.0f, 18.0f),
            app->ui.f10b, C_INK_SOFT, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g, L"文件不会离开这台电脑",
                 ui_rect(bottom_card.X + 14.0f, bottom_card.Y + 36.0f,
                         bottom_card.Width - 26.0f, 30.0f),
                 app->ui.f9b, C_MUTED, 0);

    swprintf(version, 96, L"v1.0  ·  LOCAL-FIRST");
    ui_text(&app->ui, g, version,
            ui_rect(16.0f, (float)app->height - 30.0f, l->side_w - 32.0f, 16.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
}

/* ------------------------------------------------------------------------- */
/* Header                                                                    */
/* ------------------------------------------------------------------------- */

/* 画顶部标题区：小号 eyebrow（HUFFMAN STUDIO）、大标题、说明文字，
 * 右上角是“本地处理 · 无上传”状态胶囊。
 * 文件卡出现后说明文字会换成统计摘要（符号数、平均码长）。 */
static void draw_header(App *app, GpGraphics *g, const Layout *l)
{
    wchar_t info[192];
    float max_text_w;
    RectF status;

    ui_line(g, l->content_x, l->eyebrow_y + 7.0f, l->content_x + 14.0f,
            l->eyebrow_y + 7.0f, C_PRIMARY, 2.0f);
    ui_text(&app->ui, g, L"HUFFMAN STUDIO",
            ui_rect(l->content_x + 22.0f, l->eyebrow_y, 240.0f, 14.0f),
            app->ui.f9b, UI_RGB(152, 146, 140), UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"压缩工作台",
            ui_rect(l->content_x, l->title_y, 280.0f, 40.0f),
            app->ui.f27b, C_INK, UI_ALIGN_LEFT);

    if (app->workbench) {
        wcsncpy(info, L"选择压缩或解压任务，或将文件拖入对应区域。", 191);
    } else if (app->tree_valid) {
        swprintf(info, 192, L"%d 种符号 · 平均码长 %.2f bit · 全程无损",
                 app->tree.used_count, (double)app->tree.avg_code_len);
    } else {
        wcsncpy(info, L"把文件压缩得更小，同时保证每一个字节都能原样还原。", 191);
    }
    max_text_w = l->content_right - l->content_x - 250.0f;
    if (max_text_w < 200.0f)
        max_text_w = 200.0f;
    ui_text(&app->ui, g, info,
            ui_rect(l->content_x, l->subtitle_y, max_text_w, 18.0f),
            app->ui.f11, C_MUTED, UI_ALIGN_LEFT);

    status = ui_rect(l->content_right - 184.0f,
                     l->title_y + (l->compact ? 2.0f : 8.0f), 184.0f, 30.0f);
    ui_fill_round(g, status, 15.0f, C_GREEN_SOFT);
    ui_stroke_round(g, status, 15.0f, with_alpha(C_GREEN, 40), 1.0f);
    ui_circle(g, status.X + 16.0f, status.Y + 15.0f, 4.0f, C_GREEN);
    ui_text(&app->ui, g, L"本地处理 · 无上传",
            ui_rect(status.X + 28.0f, status.Y, status.Width - 36.0f,
                    status.Height),
            app->ui.f10b, UI_RGB(45, 118, 86), UI_ALIGN_LEFT);
}

/* ------------------------------------------------------------------------- */
/* File card                                                                 */
/* ------------------------------------------------------------------------- */

/* 文件信息卡：类型图标、文件名、状态徽标、完整路径、大小、修改时间、
 * 右上角关闭按钮和“打开所在文件夹”按钮。
 * 窄窗口下会隐藏路径行和部分统计，只保留名字和大小。 */
static void draw_file_card(App *app, GpGraphics *g, const Layout *l)
{
    RectF card = ui_rect(l->content_x, l->file_y, l->content_w, l->file_h);
    RectF icon_box, close_box, folder_box, name_r, path_r;
    float text_x, stats_x, name_max, name_w;
    wchar_t badge[32];
    ARGB tint, icon_color, badge_bg, badge_fg;
    int show_badge = 0;

    app->r_file_card = card;
    ui_card(g, card, CARD_RADIUS);

    icon_box = ui_rect(card.X + 18.0f, card.Y + (card.Height - 50.0f) * 0.5f,
                       50.0f, 50.0f);
    if (app->is_archive) {
        tint = C_AMBER_SOFT;
        icon_color = C_AMBER;
        wcsncpy(badge, L"HUF 归档", 31);
        badge_bg = C_AMBER_SOFT;
        badge_fg = C_AMBER;
    } else {
        tint = C_PRIMARY_SOFT;
        icon_color = C_PRIMARY;
        wcsncpy(badge, L"原始文件", 31);
        badge_bg = C_GREEN_SOFT;
        badge_fg = UI_RGB(45, 118, 86);
    }
    ui_fill_round(g, icon_box, 14.0f, tint);
    ui_icon(&app->ui, g, app->is_archive ? ICON_ARCHIVE : ICON_FILE,
            ui_rect(icon_box.X + 13.0f, icon_box.Y + 13.0f, 24.0f, 24.0f),
            icon_color, 1.7f);

    text_x = icon_box.X + icon_box.Width + 14.0f;
    close_box = ui_rect(card.X + card.Width - 42.0f, card.Y + 10.0f, 28.0f, 28.0f);
    folder_box = ui_rect(card.X + card.Width - 42.0f,
                         card.Y + card.Height - 38.0f, 28.0f, 28.0f);
    stats_x = close_box.X - 222.0f;
    if (card.Width < 720.0f)
        stats_x += 108.0f;

    name_max = stats_x - 16.0f - text_x;
    if (name_max < 120.0f)
        name_max = 120.0f;
    name_w = ui_text_width(&app->ui, g, app->name, app->ui.f15b);
    if (text_x + name_w + 12.0f + 74.0f <= stats_x - 12.0f)
        show_badge = 1;

    name_r = ui_rect(text_x, card.Y + 14.0f,
                     show_badge ? name_max - 84.0f : name_max, 24.0f);
    ui_text(&app->ui, g, app->name, name_r, app->ui.f15b, C_INK, UI_ALIGN_LEFT);
    if (show_badge) {
        draw_pill(&app->ui, g,
                  ui_rect(text_x + name_w + 10.0f, card.Y + 17.0f, 74.0f, 20.0f),
                  badge, app->ui.f9b, badge_bg, badge_fg);
    }

    if (app->is_demo)
        wcsncpy(badge, L"内置演示数据 · 可随时重新载入", 31);
    else
        wcsncpy(badge, app->path, 31);
    path_r = ui_rect(text_x, card.Y + card.Height - 31.0f,
                     stats_x - 14.0f - text_x, 17.0f);
    ui_text(&app->ui, g, badge, path_r, app->ui.f10, C_MUTED, UI_ALIGN_LEFT);

    /* right-hand statistics */
    if (stats_x > text_x) {
        wchar_t label[32], modified[64], size_value[64];
        float col_w = card.Width < 720.0f ? 190.0f : 104.0f;
        RectF div = ui_rect(stats_x - 16.0f, card.Y + 18.0f, 1.0f,
                            card.Height - 36.0f);
        ui_line(g, div.X, div.Y, div.X, div.Y + div.Height,
                UI_RGB(246, 245, 244), 1.0f);
        wcsncpy(label, app->is_archive ? L"归档大小" : L"文件大小", 31);
        ui_text(&app->ui, g, label,
                ui_rect(stats_x, card.Y + 17.0f, 96.0f, 14.0f),
                app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
        wcsncpy(size_value, app->size_text, 63);
        ui_text(&app->ui, g, size_value,
                ui_rect(stats_x, card.Y + 34.0f, 100.0f, 22.0f),
                app->ui.f13b, C_INK_SOFT, UI_ALIGN_LEFT);

        if (card.Width >= 720.0f) {
            wchar_t mt[64];
            wcsncpy(mt, app->modified_text[0] ? app->modified_text : L"—", 63);
            ui_text(&app->ui, g, L"修改时间",
                    ui_rect(stats_x + 112.0f, card.Y + 17.0f, 100.0f, 14.0f),
                    app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
            ui_text(&app->ui, g, mt,
                    ui_rect(stats_x + 112.0f, card.Y + 34.0f, 100.0f, 22.0f),
                    app->ui.f11, C_INK_SOFT, UI_ALIGN_LEFT);
            (void)modified;
        }
        (void)col_w;
    }

    draw_icon_button(app, g, close_box, ICON_CLOSE, HIT_CLOSE_FILE, 1);
    draw_icon_button(app, g, folder_box, ICON_FOLDER, HIT_FILE_FOLDER, 0);
}

/* ------------------------------------------------------------------------- */
/* Tabs                                                                      */
/* ------------------------------------------------------------------------- */

/* 三个标签页（压缩概览 / 哈夫曼树 / 编码表）+ 右侧主操作按钮。
 * tab_pos 是当前滑动位置（0/1/2），用于选中胶囊的平滑移动。 */
static void draw_tabs(App *app, GpGraphics *g, const Layout *l)
{
    RectF track = ui_rect(l->content_x, l->tabs_y, 324.0f, l->tabs_h);
    RectF indicator;
    static const wchar_t *labels[3] = { L"压缩概览", L"哈夫曼树", L"编码表" };
    static const UiIcon icons[3] = { ICON_CHART, ICON_TREE, ICON_TABLE };
    float cell_w = 106.0f;
    int i;

    app->r_tabs = track;
    ui_fill_round(g, track, 11.0f, UI_RGB(233, 230, 226));
    indicator = ui_rect(track.X + 3.0f + app->tab_pos * cell_w,
                        track.Y + 3.0f, cell_w, track.Height - 6.0f);
    ui_shadow(g, indicator, 8.0f, 18, 2.0f);
    ui_fill_round(g, indicator, 8.0f, C_SURFACE);

    for (i = 0; i < 3; ++i) {
        RectF cell = ui_rect(track.X + 3.0f + (float)i * cell_w, track.Y,
                             cell_w, track.Height);
        int active = app->tab == i;
        float tw = ui_text_width(&app->ui, g, labels[i], app->ui.f12);
        float total = 15.0f + 6.0f + tw;
        float tx = cell.X + (cell.Width - total) * 0.5f;
        ARGB fg = active ? C_PRIMARY_3 : UI_RGB(126, 120, 115);
        ui_icon(&app->ui, g, icons[i],
                ui_rect(tx, cell.Y + (cell.Height - 15.0f) * 0.5f, 15.0f, 15.0f),
                fg, 1.6f);
        ui_text(&app->ui, g, labels[i],
                ui_rect(tx + 21.0f, cell.Y, tw + 3.0f, cell.Height),
                app->ui.f12, fg, UI_ALIGN_LEFT);
        app_hit_add(app, HIT_TAB_OVERVIEW + i, cell);
    }

    if (l->content_w > 620.0f) {
        RectF action = ui_rect(l->content_right - 152.0f, track.Y, 152.0f,
                               track.Height);
        if (app->is_archive)
            draw_button(app, g, action, L"解压文件", ICON_EXPAND, BTN_PRIMARY,
                        1, HIT_DECOMPRESS);
        else
            draw_button(app, g, action, L"压缩为 .huf", ICON_COMPRESS,
                        BTN_PRIMARY, 1, HIT_COMPRESS);
    }
}

/* ------------------------------------------------------------------------- */
/* Welcome                                                                   */
/* ------------------------------------------------------------------------- */

/* 四角星装饰，用在欢迎页和分析卡片里，纯装饰不参与布局。 */
static void draw_sparkle(GpGraphics *g, float x, float y, float size, ARGB color)
{
    ui_line(g, x - size, y, x + size, y, color, 1.5f);
    ui_line(g, x, y - size, x, y + size, color, 1.5f);
}

/* 欢迎页右侧插画：同心圆 + 哈夫曼树示意 + 少量节点，全部用 GDI+ 现画，
 * 不依赖任何图片资源，所以复制文件夹即可运行。 */
static void draw_welcome_art(App *app, GpGraphics *g, RectF card)
{
    float cx = card.X + card.Width * 0.5f;
    float top = card.Y + 54.0f;
    float stage_w = 300.0f;
    float sx = cx - stage_w * 0.5f;
    RectF doc, code;
    int i;

    ui_circle(g, cx, top + 72.0f, 76.0f, ui_rgba(172, 87, 66, 10));
    ui_circle_stroke(g, cx, top + 72.0f, 96.0f, ui_rgba(172, 87, 66, 9), 1.0f);
    draw_sparkle(g, sx + 22.0f, top + 34.0f, 4.0f, ui_rgba(189, 125, 68, 120));
    draw_sparkle(g, sx + stage_w - 18.0f, top + 96.0f, 3.5f,
                 ui_rgba(214, 163, 98, 120));

    ui_fill_round(g, ui_rect(sx + 56.0f, top + 36.0f, 84.0f, 100.0f), 13.0f,
                  UI_RGB(246, 245, 244));
    ui_fill_round(g, ui_rect(sx + 62.0f, top + 31.0f, 84.0f, 100.0f), 13.0f,
                  UI_RGB(249, 248, 247));
    doc = ui_rect(sx + 68.0f, top + 25.0f, 84.0f, 102.0f);
    ui_shadow(g, doc, 12.0f, 20, 5.0f);
    ui_fill_round(g, doc, 12.0f, C_SURFACE);
    ui_stroke_round(g, doc, 12.0f, UI_RGB(224, 220, 216), 1.0f);
    ui_fill_round(g, ui_rect(doc.X + 13.0f, doc.Y + 13.0f, 22.0f, 22.0f), 7.0f,
                  C_PRIMARY_SOFT);
    ui_icon(&app->ui, g, ICON_FILE,
            ui_rect(doc.X + 17.0f, doc.Y + 17.0f, 14.0f, 14.0f), C_PRIMARY, 1.4f);
    for (i = 0; i < 4; ++i) {
        float w = i == 3 ? 30.0f : (i == 1 ? 46.0f : 54.0f);
        ui_fill_round(g, ui_rect(doc.X + 14.0f, doc.Y + 48.0f + i * 11.0f, w, 4.0f),
                      2.0f, UI_RGB(226, 222, 217));
    }
    ui_fill_round(g, ui_rect(doc.X + 14.0f, doc.Y + 86.0f, 24.0f, 4.0f), 2.0f,
                  UI_RGB(238, 205, 184));

    code = ui_rect(sx + 208.0f, top + 34.0f, 74.0f, 82.0f);
    ui_shadow(g, code, 16.0f, 40, 6.0f);
    ui_fill_gradient(g, code, 16.0f, UI_RGB(189, 125, 68), UI_RGB(150, 66, 46), 1);
    ui_icon(&app->ui, g, ICON_TREE,
            ui_rect(code.X + 22.0f, code.Y + 17.0f, 30.0f, 30.0f),
            UI_RGB(255, 255, 255), 1.7f);
    ui_text(&app->ui, g, L"HUF",
            ui_rect(code.X, code.Y + 54.0f, code.Width, 16.0f),
            app->ui.f9b, ui_rgba(248, 247, 247, 210), UI_ALIGN_CENTER);
    ui_circle(g, code.X + code.Width - 8.0f, code.Y + 8.0f, 10.0f,
              ui_rgba(58, 124, 92, 220));
    app_ui_draw_checkmark(g, code.X + code.Width - 8.0f, code.Y + 8.0f,
                          9.0f, UI_RGB(255, 255, 255), 1.5f);

    for (i = 0; i < 3; ++i) {
        RectF bit = ui_rect(sx + 157.0f + i * 17.0f, top + 68.0f, 14.0f, 16.0f);
        ui_shadow(g, bit, 5.0f, 14, 2.0f);
        ui_fill_round(g, bit, 5.0f, C_SURFACE);
        ui_text(&app->ui, g, i == 1 ? L"1" : L"0", bit, app->ui.mono10,
                C_PRIMARY, UI_ALIGN_CENTER);
    }
}

/* 欢迎页的特性小胶囊，x 是游标，画完把 x 往后推，实现自动换行排布。 */
static void draw_feature_chip(App *app, GpGraphics *g, float *x, float y,
                              const wchar_t *text)
{
    float tw = ui_text_width(&app->ui, g, text, app->ui.f10);
    float w = tw + 34.0f;
    RectF r = ui_rect(*x, y, w, 26.0f);
    ui_fill_round(g, r, 13.0f, UI_RGB(250, 250, 249));
    ui_stroke_round(g, r, 13.0f, UI_RGB(246, 245, 244), 1.0f);
    ui_circle(g, r.X + 13.0f, r.Y + 13.0f, 6.0f, C_GREEN_SOFT);
    app_ui_draw_checkmark(g, r.X + 13.0f, r.Y + 13.0f, 7.0f, C_GREEN, 1.2f);
    ui_text(&app->ui, g, text,
            ui_rect(r.X + 23.0f, r.Y, tw + 4.0f, r.Height),
            app->ui.f10, UI_RGB(99, 93, 87), UI_ALIGN_LEFT);
    *x += w + 10.0f;
}

/* 旧版欢迎卡片（当前未调用，保留）。 */
static void draw_welcome(App *app, GpGraphics *g, const Layout *l)
{
    RectF card = ui_rect(l->content_x, l->file_y, l->content_w,
                         (float)app->height - l->file_y - 20.0f);
    float cx = card.X + card.Width * 0.5f;
    float start = card.Y + (card.Height - 386.0f) * 0.5f;
    float title_y, sub_y, btn_y, hint_y, chip_y;
    RectF btn;
    float chip_x;

    if (start < card.Y + 22.0f)
        start = card.Y + 22.0f;
    ui_card(g, card, 20.0f);
    draw_welcome_art(app, g, ui_rect(card.X, start - 40.0f, card.Width, 170.0f));

    title_y = start + 170.0f;
    sub_y = title_y + 43.0f;
    btn_y = sub_y + 58.0f;
    hint_y = btn_y + 54.0f;
    chip_y = hint_y + 64.0f;

    ui_text(&app->ui, g, L"把文件交给哈夫曼",
            ui_rect(cx - 300.0f, title_y, 600.0f, 38.0f),
            app->ui.f24b, C_INK, UI_ALIGN_CENTER);
    ui_text_wrap(&app->ui, g,
                 L"统计每个字节出现的频率，构建带权路径最短的二叉树，"
                 L"用更短的编码表示更常见的数据。",
                 ui_rect(cx - 260.0f, sub_y, 520.0f, 44.0f),
                 app->ui.f11, UI_RGB(127, 121, 116), 1);

    btn = ui_rect(cx - 145.0f, btn_y, 140.0f, 42.0f);
    draw_button(app, g, btn, L"选择文件", ICON_FOLDER, BTN_PRIMARY, 1, HIT_OPEN);
    btn = ui_rect(cx + 5.0f, btn_y, 132.0f, 42.0f);
    draw_button(app, g, btn, L"载入示例", ICON_SPARK, BTN_SECONDARY, 1,
                HIT_SAMPLE);
    {
        int dh = app->hover == HIT_DROP;
        RectF drop = ui_rect(cx - 220.0f, hint_y, 440.0f, 50.0f);
        ARGB edge = dh ? C_PRIMARY : ui_rgba(203, 128, 92, 170);
        ui_fill_round(g, drop, 12.0f,
                      dh ? C_PRIMARY_SOFT : ui_rgba(172, 87, 66, 7));
        ui_stroke_round_dashed(g, drop, 12.0f, edge, 1.3f);
        ui_icon(&app->ui, g, ICON_FOLDER,
                ui_rect(drop.X + 18.0f, drop.Y + 15.0f, 20.0f, 20.0f),
                C_PRIMARY, 1.7f);
        ui_text(&app->ui, g, L"拖入文件到这里",
                ui_rect(drop.X + 50.0f, drop.Y + 7.0f, 280.0f, 18.0f),
                app->ui.f10b, dh ? C_PRIMARY : C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"也可拖到窗口任意位置，支持 .huf 与任意文件",
                ui_rect(drop.X + 50.0f, drop.Y + 25.0f, 370.0f, 16.0f),
                app->ui.f10, C_FAINT, UI_ALIGN_LEFT);
        app_hit_add(app, HIT_DROP, drop);
    }

    if (card.Height > 540.0f) {
        chip_x = cx - 176.0f;
        draw_feature_chip(app, g, &chip_x, chip_y, L"完全离线");
        draw_feature_chip(app, g, &chip_x, chip_y, L"CRC32 校验");
        draw_feature_chip(app, g, &chip_x, chip_y, L"树与码表可视化");
    }

    ui_text(&app->ui, g,
            L"支持任意文件 · 单文件最大 256 MB · 输出 .huf 归档",
            ui_rect(cx - 300.0f, card.Y + card.Height - 38.0f, 600.0f, 16.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);
}

/* ------------------------------------------------------------------------- */
/* Workbench: two explicit drop tasks                                        */
/* ------------------------------------------------------------------------- */

/* 任务卡里的步骤行：圆形序号 + 说明文字。 */
static void draw_task_step(App *app, GpGraphics *g, float x, float y,
                           float width, int number, const wchar_t *text,
                           ARGB accent)
{
    wchar_t num[8];
    RectF dot = ui_rect(x, y, 22.0f, 22.0f);
    swprintf(num, 8, L"%d", number);
    ui_circle(g, dot.X + 11.0f, dot.Y + 11.0f, 11.0f, with_alpha(accent, 18));
    ui_circle_stroke(g, dot.X + 11.0f, dot.Y + 11.0f, 10.5f,
                     with_alpha(accent, 90), 1.0f);
    ui_text(&app->ui, g, num, dot, app->ui.f9b, accent, UI_ALIGN_CENTER);
    ui_text(&app->ui, g, text,
            ui_rect(x + 32.0f, y - 1.0f, width - 32.0f, 24.0f),
            app->ui.f10b, C_INK_SOFT, UI_ALIGN_LEFT);
}

/* 工作台左右两张大卡：压缩 / 解压。
 * 内容依次是编号与英文名、渐变色图标、标题、说明、分隔线、3 条步骤、
 * 虚线拖放区、主按钮和底部提示；拖放区登记 HIT_DROP_ZONE，按钮登记 HIT_PICK。 */
static void draw_task_card(App *app, GpGraphics *g, RectF card, int decompress)
{
    int drop_hit = decompress ? HIT_DROP_DECOMPRESS : HIT_DROP_COMPRESS;
    int open_hit = decompress ? HIT_OPEN_DECOMPRESS : HIT_OPEN_COMPRESS;
    int hover = app->hover == drop_hit || app->hover == open_hit;
    int pressed = app->pressed == drop_hit || app->pressed == open_hit;
    ARGB accent = decompress ? UI_RGB(170, 104, 43) : C_PRIMARY;
    RectF icon_box, btn;
    wchar_t code[24];
    const wchar_t *title = decompress ? L"解压归档" : L"压缩文件";
    const wchar_t *subtitle =
        decompress ? L"还原 .huf 文件，校验 CRC32 后保存原始数据。"
                   : L"把任意文件压成更小的 .huf 归档，逐字节无损还原。";
    const wchar_t *cta = decompress ? L"选择归档" : L"选择文件";

    app->r_drop_compress = decompress ? app->r_drop_compress : card;
    app->r_drop_decompress = decompress ? card : app->r_drop_decompress;

    ui_shadow(g, card, 18.0f, hover ? 52 : 34, hover ? 10.0f : 7.0f);
    ui_fill_round(g, card, 18.0f,
                  hover ? (decompress ? UI_RGB(254, 254, 254) : UI_RGB(254, 254, 254))
                        : C_SURFACE);
    ui_stroke_round(g, card, 18.0f,
                    hover ? with_alpha(accent, 150) : UI_RGB(233, 229, 225),
                    hover ? 1.5f : 1.0f);
    if (pressed)
        ui_fill_round(g, card, 18.0f, ui_rgba(172, 87, 66, 6));

    swprintf(code, 24, L"%02d / %ls", decompress ? 2 : 1,
             decompress ? L"UNPACK" : L"COMPRESS");
    ui_text(&app->ui, g, code,
            ui_rect(card.X + 24.0f, card.Y + 22.0f, 180.0f, 16.0f),
            app->ui.mono10, accent, UI_ALIGN_LEFT);

    icon_box = ui_rect(card.X + 24.0f, card.Y + 54.0f, 56.0f, 56.0f);
    ui_fill_gradient(g, icon_box, 16.0f,
                     decompress ? UI_RGB(214, 163, 98) : UI_RGB(203, 128, 92),
                     decompress ? UI_RGB(170, 104, 43) : C_PRIMARY_3, 1);
    ui_icon(&app->ui, g, decompress ? ICON_EXPAND : ICON_COMPRESS,
            ui_rect(icon_box.X + 15.0f, icon_box.Y + 15.0f, 26.0f, 26.0f),
            UI_RGB(255, 255, 255), 1.8f);

    ui_text(&app->ui, g, title,
            ui_rect(card.X + 24.0f, card.Y + 126.0f, card.Width - 48.0f, 34.0f),
            app->ui.f24b, C_INK, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g, subtitle,
                 ui_rect(card.X + 24.0f, card.Y + 166.0f,
                         card.Width - 48.0f, 48.0f),
                 app->ui.f11, C_MUTED, 0);

    ui_line(g, card.X + 24.0f, card.Y + 232.0f,
            card.X + card.Width - 24.0f, card.Y + 232.0f,
            UI_RGB(247, 246, 245), 1.0f);
    draw_task_step(app, g, card.X + 24.0f, card.Y + 250.0f,
                   card.Width - 48.0f, 1,
                   decompress ? L"拖入或选择 .huf 归档" : L"拖入或选择任意文件",
                   accent);
    draw_task_step(app, g, card.X + 24.0f, card.Y + 286.0f,
                   card.Width - 48.0f, 2,
                   decompress ? L"校验格式、补位与 CRC32" : L"实时预览哈夫曼树与编码",
                   accent);
    draw_task_step(app, g, card.X + 24.0f, card.Y + 322.0f,
                   card.Width - 48.0f, 3,
                   decompress ? L"还原并保存原始文件" : L"保存 .huf 并对比压缩效果",
                   accent);

    {
        float cta_y = card.Y + card.Height - 112.0f;
        float drop_top = card.Y + 350.0f;
        float drop_h = cta_y - drop_top - 14.0f;
        if (drop_h > 40.0f) {
            RectF drop = ui_rect(card.X + 24.0f, drop_top,
                                 card.Width - 48.0f, drop_h);
            float cy = drop.Y + drop.Height * 0.5f;
            int compact_drop = drop_h < 86.0f;
            ui_fill_round(g, drop, 12.0f, with_alpha(accent, 7));
            ui_stroke_round_dashed(g, drop, 12.0f, with_alpha(accent, 170),
                                   1.4f);
            if (compact_drop) {
                ui_icon(&app->ui, g, ICON_FOLDER,
                        ui_rect(drop.X + 16.0f, cy - 9.0f, 18.0f, 18.0f),
                        with_alpha(accent, 215), 1.6f);
                ui_text(&app->ui, g,
                        decompress ? L"拖入 .huf，松开即解压"
                                   : L"拖入文件，松开即压缩",
                        ui_rect(drop.X + 42.0f, cy - 9.0f,
                                drop.Width - 56.0f, 18.0f),
                        app->ui.f10b, C_INK_SOFT, UI_ALIGN_LEFT);
            } else {
                ui_icon(&app->ui, g, ICON_FOLDER,
                        ui_rect(drop.X + (drop.Width - 22.0f) * 0.5f,
                                cy - 42.0f, 22.0f, 22.0f),
                        with_alpha(accent, 215), 1.6f);
                ui_text(&app->ui, g,
                        decompress ? L"拖入 .huf 归档，松开即解压"
                                   : L"拖入文件，松开即压缩",
                        ui_rect(drop.X, cy - 10.0f, drop.Width, 20.0f),
                        app->ui.f10b, C_INK_SOFT, UI_ALIGN_CENTER);
                ui_text(&app->ui, g,
                        decompress ? L"完整校验后再写入磁盘"
                                   : L"任意格式 · 最大 256 MB",
                        ui_rect(drop.X, cy + 12.0f, drop.Width, 16.0f),
                        app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);
            }
        }
        btn = ui_rect(card.X + (card.Width - 164.0f) * 0.5f, cta_y, 164.0f,
                      42.0f);
    }
    /* The whole card is one large drop/open target; the CTA is added after it
     * so the button wins hit-testing and gets its own hover state. */
    app_hit_add(app, drop_hit, card);
    draw_button(app, g, btn, cta, decompress ? ICON_ARCHIVE : ICON_FOLDER,
                BTN_PRIMARY, 1, open_hit);
    ui_text(&app->ui, g, L"或将文件拖入此卡片",
            ui_rect(card.X + 20.0f, card.Y + card.Height - 66.0f,
                    card.Width - 40.0f, 18.0f),
            app->ui.f10, C_FAINT, UI_ALIGN_CENTER);
    ui_text(&app->ui, g,
            decompress ? L".huf · 完整校验 · 只在本机处理"
                       : L"任意格式 · 单文件 ≤ 256 MB · 只在本机处理",
            ui_rect(card.X + 20.0f, card.Y + card.Height - 42.0f,
                    card.Width - 40.0f, 16.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);
}

/* 没有文件时的欢迎页：左侧文案 + 特性胶囊 + 右侧插画 + 两张任务卡。 */
static void draw_workbench(App *app, GpGraphics *g, const Layout *l)
{
    RectF area = ui_rect(l->content_x, l->file_y + 6.0f, l->content_w,
                         l->content_bottom - l->file_y - 6.0f);
    float gap = 18.0f;
    float card_w = (area.Width - gap) * 0.5f;
    RectF left = ui_rect(area.X, area.Y, card_w, area.Height);
    RectF right = ui_rect(area.X + card_w + gap, area.Y, card_w, area.Height);

    app->r_file_card = ui_rect(0, 0, 0, 0);
    app->r_tabs = ui_rect(0, 0, 0, 0);
    app->r_content = area;
    draw_task_card(app, g, left, 0);
    draw_task_card(app, g, right, 1);
}

/* ------------------------------------------------------------------------- */
/* Overview                                                                  */
/* ------------------------------------------------------------------------- */

/* 一个“标签 + 数值”指标块（原始大小、压缩后、压缩比、编码效率）。 */
static void draw_metric(App *app, GpGraphics *g, RectF area, const wchar_t *label,
                        const wchar_t *value, ARGB value_color)
{
    ui_text(&app->ui, g, label, ui_rect(area.X, area.Y, area.Width, 14.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, value, ui_rect(area.X, area.Y + 17.0f, area.Width, 24.0f),
            app->ui.f17b, value_color, UI_ALIGN_LEFT);
}

/* 编码长度对比：固定 8 bit / Huffman 平均 / 香农熵下界三条横条，
 * 用来直观说明“为什么能压小”。 */
static void draw_length_compare(App *app, GpGraphics *g, RectF r)
{
    static const wchar_t *labels[3] = {
        L"固定 8 bit", L"Huffman 平均", L"香农熵下界"
    };
    wchar_t values[3][32];
    float bar_x, bar_w, value_w = 62.0f;
    float row_h, y, row_start;
    double avg = (double)app->tree.avg_code_len;
    double entropy = (double)app->tree.entropy;
    int i, compact;
    GpFont *label_font;

    if (r.Height < 84.0f || app->tree.used_count == 0)
        return;
    compact = r.Height < 140.0f;
    label_font = compact ? app->ui.f9b : app->ui.f10;
    ui_text(&app->ui, g, L"编码长度对比",
            ui_rect(r.X, r.Y, 220.0f, 20.0f), app->ui.f13b, C_INK,
            UI_ALIGN_LEFT);
    if (!compact)
        ui_text(&app->ui, g, L"每个字节平均占用的位数，越短越省空间",
                ui_rect(r.X, r.Y + 21.0f, r.Width, 16.0f), app->ui.f9b,
                C_FAINT, UI_ALIGN_LEFT);

    swprintf(values[0], 32, L"8.00 bit");
    swprintf(values[1], 32, L"%.2f bit", avg);
    swprintf(values[2], 32, L"%.2f bit", entropy);
    bar_x = r.X + (compact ? 84.0f : 100.0f);
    bar_w = r.Width - (bar_x - r.X) - value_w - 8.0f;
    if (bar_w < 60.0f)
        return;
    row_start = r.Y + (compact ? 26.0f : 46.0f);
    row_h = (r.Height - (compact ? 28.0f : 48.0f)) / 3.0f;
    if (row_h > 34.0f)
        row_h = 34.0f;
    for (i = 0; i < 3; ++i) {
        double bits = i == 0 ? 8.0 : (i == 1 ? avg : entropy);
        float frac = (float)(bits / 8.0);
        ARGB color = i == 0 ? UI_RGB(210, 205, 200)
                            : (i == 1 ? C_PRIMARY : C_CYAN);
        y = row_start + (float)i * row_h;
        ui_text(&app->ui, g, labels[i],
                ui_rect(r.X, y - 1.0f, compact ? 80.0f : 96.0f, 16.0f),
                label_font, C_MUTED, UI_ALIGN_LEFT);
        ui_fill_round(g, ui_rect(bar_x, y + 4.0f, bar_w, 7.0f), 3.5f,
                      UI_RGB(247, 246, 245));
        if (frac > 0.0f)
            ui_fill_round(g, ui_rect(bar_x, y + 4.0f, bar_w * frac, 7.0f),
                          3.5f, color);
        ui_text(&app->ui, g, values[i],
                ui_rect(r.X + r.Width - value_w, y - 1.0f, value_w, 16.0f),
                app->ui.mono10, i == 1 ? C_PRIMARY_3 : C_INK_SOFT,
                UI_ALIGN_RIGHT);
    }
    if (r.Height >= 166.0f) {
        wchar_t foot[96];
        swprintf(foot, 96, L"平均每字节比固定 8 bit 少用 %.2f bit",
                 8.0 - avg);
        ui_text(&app->ui, g, foot,
                ui_rect(r.X, r.Y + r.Height - 18.0f, r.Width, 16.0f),
                app->ui.f9b, UI_RGB(45, 118, 86), UI_ALIGN_LEFT);
    }
}

/* 压缩概览页：左侧环形图 + 四个指标 + 编码长度对比 + 底部结论文本，
 * 右侧“编码分析”和“高频字节 TOP 5”。环形图按 donut_t 做生长动画。 */
static void draw_overview(App *app, GpGraphics *g, const Layout *l)
{
    RectF content = ui_rect(l->content_x, l->content_y, l->content_w,
                            l->content_bottom - l->content_y);
    float ch = content.Height;
    float left_w = content.Width * 0.575f;
    float gap = 14.0f;
    float right_w = content.Width - left_w - gap;
    RectF left = ui_rect(content.X, content.Y, left_w, ch);
    RectF right = ui_rect(content.X + left_w + gap, content.Y, right_w, ch);
    float donut_size, donut_y;
    RectF donut;
    float metrics_x, metrics_w;
    float saved, ratio, efficiency;
    wchar_t value[64], line1[256], line2[256], packed[64], orig[64];
    RectF insight;
    float analysis_h;
    RectF analysis, freq;
    int i;

    app->r_content = content;
    ui_card(g, left, CARD_RADIUS);
    ui_card(g, right, CARD_RADIUS);

    ui_text(&app->ui, g, L"压缩概览",
            ui_rect(left.X + 20.0f, left.Y + 17.0f, 200.0f, 24.0f),
            app->ui.f17b, C_INK, UI_ALIGN_LEFT);
    draw_pill(&app->ui, g,
              ui_rect(left.X + left.Width - 102.0f, left.Y + 18.0f, 82.0f, 22.0f),
              L"无损压缩", app->ui.f9b, C_GREEN_SOFT, UI_RGB(45, 118, 86));

    if (app->original_size > 0)
        saved = 1.0 - (double)app->archive_size / (double)app->original_size;
    else
        saved = 0.0;
    if (saved < 0)
        saved = 0;
    ratio = app->archive_size > 0
                ? (double)app->original_size / (double)app->archive_size
                : 0.0;
    efficiency = (double)app->tree.efficiency;

    donut_size = ui_clamp(ch * 0.34f, 108.0f, 146.0f);
    donut_y = left.Y + 66.0f;
    donut = ui_rect(left.X + 26.0f, donut_y, donut_size, donut_size);
    ui_donut(g, donut, 15.0f, (float)(saved * (double)app->donut_t),
             UI_RGB(246, 245, 244), UI_RGB(189, 125, 68), UI_RGB(214, 163, 98));
    swprintf(value, 64, L"%.1f%%", saved * 100.0);
    ui_text(&app->ui, g, value,
            ui_rect(donut.X, donut.Y + donut.Height * 0.5f - 24.0f,
                    donut.Width, 32.0f),
            app->ui.f24b, C_INK, UI_ALIGN_CENTER);
    ui_text(&app->ui, g, L"空间节省",
            ui_rect(donut.X, donut.Y + donut.Height * 0.5f + 9.0f,
                    donut.Width, 16.0f),
            app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);

    metrics_x = donut.X + donut.Width + 20.0f;
    metrics_w = left.X + left.Width - 20.0f - metrics_x;
    if (metrics_w < 150.0f) {
        metrics_w = 150.0f;
        metrics_x = left.X + left.Width - 20.0f - metrics_w;
    }
    app_format_bytes((uint64_t)app->original_size, orig, 64);
    app_format_bytes((uint64_t)app->archive_size, packed, 64);
    draw_metric(app, g, ui_rect(metrics_x, left.Y + 72.0f, metrics_w * 0.5f, 46.0f),
                L"原始大小", orig, C_INK);
    draw_metric(app, g,
                ui_rect(metrics_x + metrics_w * 0.5f, left.Y + 72.0f,
                        metrics_w * 0.5f, 46.0f),
                app->is_archive ? L"归档大小" : L"压缩后", packed, C_PRIMARY);
    swprintf(value, 64, ratio > 0 ? L"%.2f×" : L"—", ratio);
    draw_metric(app, g, ui_rect(metrics_x, left.Y + 134.0f, metrics_w * 0.5f, 46.0f),
                L"压缩比", value, C_INK);
    swprintf(value, 64, L"%.1f%%", efficiency * 100.0);
    draw_metric(app, g,
                ui_rect(metrics_x + metrics_w * 0.5f, left.Y + 134.0f,
                        metrics_w * 0.5f, 46.0f),
                L"编码效率", value, UI_RGB(45, 118, 86));

    insight = ui_rect(left.X + 18.0f, left.Y + left.Height - 82.0f,
                      left.Width - 36.0f, 64.0f);
    draw_length_compare(app, g,
                        ui_rect(left.X + 20.0f,
                                donut.Y + donut.Height + 22.0f,
                                left.Width - 40.0f,
                                insight.Y - 14.0f -
                                (donut.Y + donut.Height + 22.0f)));
    ui_fill_round(g, insight, 12.0f, UI_RGB(253, 253, 252));
    ui_stroke_round(g, insight, 12.0f, UI_RGB(246, 245, 244), 1.0f);
    ui_circle(g, insight.X + 24.0f, insight.Y + 24.0f, 12.0f, C_PRIMARY_SOFT);
    ui_icon(&app->ui, g, ICON_SPARK,
            ui_rect(insight.X + 17.0f, insight.Y + 17.0f, 14.0f, 14.0f),
            C_PRIMARY, 1.4f);

    if (app->original_size == 0) {
        wcsncpy(line1, L"空文件也会生成 20 字节的归档，用来保存格式信息。", 255);
    } else if (saved >= 0.02) {
        swprintf(line1, 256,
                 L"高频字节拿到了更短的编码，整体节省了 %.1f%% 的存储空间。",
                 saved * 100.0);
    } else if (saved > 0.0) {
        wcsncpy(line1,
                L"收益不大：这份数据的分布比较均匀，Huffman 只能省下一点点。",
                255);
    } else {
        wcsncpy(line1,
                L"压缩后反而更大：数据接近随机，固定文件头抵消了编码收益。",
                255);
    }
    /*
     * P3-11：普通文件只是计算了 CRC32，并没有和任何“原始数据”比对，
     * 不能写成“校验通过”。归档文件才是真的校验过。
     */
    swprintf(line2, 256,
             app->is_archive
                 ? L"平均每个字节 %.2f bit · 文件头 %llu B · CRC32 已校验"
                 : L"平均每个字节 %.2f bit · 文件头 %llu B · CRC32 已计算",
             (double)app->tree.avg_code_len,
             (unsigned long long)app->tree.header_bytes);
    ui_text(&app->ui, g, line1,
            ui_rect(insight.X + 44.0f, insight.Y + 11.0f,
                    insight.Width - 58.0f, 17.0f),
            app->ui.f10b, UI_RGB(57, 51, 45), UI_ALIGN_LEFT);
    ui_text(&app->ui, g, line2,
            ui_rect(insight.X + 44.0f, insight.Y + 33.0f,
                    insight.Width - 58.0f, 16.0f),
            app->ui.f9b, UI_RGB(140, 134, 128), UI_ALIGN_LEFT);

    /* analysis card */
    analysis_h = ui_clamp(ch * 0.46f, 170.0f, 226.0f);
    analysis = ui_rect(right.X, right.Y, right.Width, analysis_h);
    freq = ui_rect(right.X, right.Y + analysis_h + 14.0f, right.Width,
                   ch - analysis_h - 14.0f);
    ui_card(g, analysis, CARD_RADIUS);
    ui_card(g, freq, CARD_RADIUS);

    ui_text(&app->ui, g, L"编码分析",
            ui_rect(analysis.X + 16.0f, analysis.Y + 14.0f, 150.0f, 22.0f),
            app->ui.f15b, C_INK, UI_ALIGN_LEFT);
    draw_pill(&app->ui, g,
              ui_rect(analysis.X + analysis.Width - 62.0f, analysis.Y + 15.0f,
                      46.0f, 20.0f),
              L"统计", app->ui.f9b, UI_RGB(249, 248, 247), C_MUTED);

    {
        float row_y = analysis.Y + 48.0f;
        float row_h = (analysis_h - 60.0f) / 4.0f;
        wchar_t vals[4][48];
        static const wchar_t *labels[4] = {
            L"符号种类", L"香农熵 H", L"平均码长 L̄", L"编码效率 η"
        };
        swprintf(vals[0], 48, L"%d 种", app->tree.used_count);
        swprintf(vals[1], 48, L"%.2f bit", (double)app->tree.entropy);
        swprintf(vals[2], 48, L"%.2f bit", (double)app->tree.avg_code_len);
        swprintf(vals[3], 48, L"%.1f%%", efficiency * 100.0);
        for (i = 0; i < 4; ++i) {
            float ry = row_y + (float)i * row_h;
            ui_text(&app->ui, g, labels[i],
                    ui_rect(analysis.X + 16.0f, ry, analysis.Width - 32.0f, row_h),
                    app->ui.f10, C_MUTED, UI_ALIGN_LEFT);
            ui_text(&app->ui, g, vals[i],
                    ui_rect(analysis.X, ry, analysis.Width - 16.0f, row_h),
                    app->ui.f13b,
                    i == 3 ? UI_RGB(45, 118, 86) : C_INK_SOFT,
                    UI_ALIGN_RIGHT);
        }
        if (analysis_h > 205.0f) {
            ui_line(g, analysis.X + 16.0f, analysis.Y + analysis_h - 22.0f,
                    analysis.X + analysis.Width - 16.0f,
                    analysis.Y + analysis_h - 22.0f,
                    UI_RGB(247, 246, 245), 1.0f);
            ui_text(&app->ui, g, L"η = H / L̄，越接近 100% 越接近理论极限",
                    ui_rect(analysis.X + 16.0f, analysis.Y + analysis_h - 19.0f,
                            analysis.Width - 32.0f, 14.0f),
                    app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
        }
    }

    ui_text(&app->ui, g, L"高频字节",
            ui_rect(freq.X + 16.0f, freq.Y + 14.0f, 150.0f, 22.0f),
            app->ui.f15b, C_INK, UI_ALIGN_LEFT);
    {
        wchar_t top_text[32];
        int max_rows, rows, topn;
        float row_h = 24.0f;
        uint64_t max_freq = 0;
        swprintf(top_text, 32, L"TOP %d", app->table_count < 5 ? app->table_count : 5);
        draw_pill(&app->ui, g,
                  ui_rect(freq.X + freq.Width - 64.0f, freq.Y + 15.0f, 48.0f,
                          20.0f),
                  top_text, app->ui.f9b, UI_RGB(249, 248, 247), C_MUTED);
        max_rows = (int)((freq.Height - 48.0f) / row_h);
        if (max_rows < 2) max_rows = 2;
        if (max_rows > 6) max_rows = 6;
        topn = app->table_count < max_rows ? app->table_count : max_rows;
        for (i = 0; i < app->table_count; ++i) {
            if (app->tree.freq[app->table_order[i]] > max_freq)
                max_freq = app->tree.freq[app->table_order[i]];
        }
        rows = topn;
        for (i = 0; i < rows; ++i) {
            int sym = app->table_order[i];
            uint64_t f = app->tree.freq[sym];
            wchar_t byte_label[24], count_text[24];
            float ry = freq.Y + 45.0f + (float)i * row_h;
            RectF chip = ui_rect(freq.X + 16.0f, ry, 38.0f, 18.0f);
            float bar_x = chip.X + chip.Width + 10.0f;
            float bar_end = freq.X + freq.Width - 62.0f;
            app_byte_short((unsigned char)sym, byte_label, 24);
            format_compact(f, count_text, 24);
            ui_fill_round(g, chip, 5.0f, UI_RGB(249, 248, 247));
            ui_text(&app->ui, g, byte_label, chip, app->ui.mono10,
                    UI_RGB(56, 50, 46), UI_ALIGN_CENTER);
            if (bar_end > bar_x + 20.0f) {
                ui_bar(g, ui_rect(bar_x, ry + 6.0f, bar_end - bar_x, 6.0f),
                       max_freq ? (float)((double)f / (double)max_freq) : 0.0f,
                       UI_RGB(247, 246, 245),
                       ui_rgba(181, 82, 57, 238 - i * 12));
            }
            ui_text(&app->ui, g, count_text,
                    ui_rect(freq.X, ry, freq.Width - 16.0f, 18.0f),
                    app->ui.f9b, UI_RGB(133, 127, 121), UI_ALIGN_RIGHT);
        }
        if (app->table_count == 0) {
            ui_text(&app->ui, g, L"空文件没有字节需要编码",
                    ui_rect(freq.X + 16.0f, freq.Y + 52.0f,
                            freq.Width - 32.0f, 30.0f),
                    app->ui.f10, C_FAINT, UI_ALIGN_LEFT);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Tree and table (implemented below)                                        */
/* ------------------------------------------------------------------------- */

static void draw_tree_tab(App *app, GpGraphics *g, const Layout *l);
static void draw_table_tab(App *app, GpGraphics *g, const Layout *l);

/* ------------------------------------------------------------------------- */
/* Modal and toast                                                           */
/* ------------------------------------------------------------------------- */

static void draw_modal(App *app, GpGraphics *g);
static void draw_toast(App *app, GpGraphics *g);
static void draw_about_page(App *app, GpGraphics *g);

/*
 * P0-2：后台任务进度层。
 *
 * 它画在所有内容之上，并清空底层命中区；这样任务运行时用户只能点“取消”，
 * 不会在 worker 读 App 状态时又打开/关闭文档。
 */
static void draw_job_overlay(App *app, GpGraphics *g)
{
    GpSolidFill *dim = NULL;
    RectF card, bar, fill, cancel;
    wchar_t percent_text[32];
    int percent;

    if (!app->job_busy)
        return;

    if (GdipCreateSolidFill((ARGB)0x99000000u, &dim) == Ok) {
        GdipFillRectangleI(g, dim, 0, 0, app->width, app->height);
        GdipDeleteBrush(dim);
    }

    card = ui_rect(((float)app->width - 460.0f) * 0.5f,
                   ((float)app->height - 214.0f) * 0.5f, 460.0f, 214.0f);
    ui_fill_round(g, card, 18.0f, C_SURFACE);
    ui_stroke_round(g, card, 18.0f, C_BORDER, 1.0f);

    ui_text(&app->ui, g, app->job_title,
            ui_rect(card.X + 28.0f, card.Y + 24.0f,
                    card.Width - 56.0f, 28.0f),
            app->ui.f20b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, app->job_detail,
            ui_rect(card.X + 28.0f, card.Y + 60.0f,
                    card.Width - 56.0f, 20.0f),
            app->ui.f11, C_MUTED, UI_ALIGN_LEFT);

    bar = ui_rect(card.X + 28.0f, card.Y + 102.0f,
                  card.Width - 56.0f, 10.0f);
    ui_fill_round(g, bar, 5.0f, C_BORDER_SOFT);
    percent = (int)app->job_progress;
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    if (percent > 0) {
        fill = bar;
        fill.Width = bar.Width * (float)percent / 100.0f;
        if (fill.Width < 6.0f)
            fill.Width = 6.0f;
        ui_fill_round(g, fill, 5.0f, C_PRIMARY);
    }

    swprintf(percent_text, 32, L"%d%%", percent);
    ui_text(&app->ui, g, percent_text,
            ui_rect(card.X + 28.0f, card.Y + 120.0f,
                    card.Width - 56.0f, 18.0f),
            app->ui.f10b, C_MUTED, UI_ALIGN_RIGHT);

    cancel = ui_rect(card.X + card.Width - 28.0f - 88.0f,
                     card.Y + card.Height - 52.0f, 88.0f, 32.0f);
    ui_fill_round(g, cancel, 10.0f,
                  app->hover == HIT_JOB_CANCEL ? C_PRIMARY : C_PRIMARY_SOFT);
    ui_text(&app->ui, g, L"取消", cancel, app->ui.f11,
            app->hover == HIT_JOB_CANCEL ? C_SURFACE : C_PRIMARY,
            UI_ALIGN_CENTER);
    app->r_job_cancel = cancel;
    app_hit_add(app, HIT_JOB_CANCEL, cancel);
}

/* ------------------------------------------------------------------------- */
/* Root                                                                      */
/* ------------------------------------------------------------------------- */

/* 画对勾，成功状态和“完成”按钮共用。 */
void app_ui_draw_checkmark(GpGraphics *g, float cx, float cy, float size,
                           ARGB color, float width)
{
    float s = size * 0.5f;
    ui_line(g, cx - s * 0.75f, cy + s * 0.02f, cx - s * 0.18f, cy + s * 0.52f,
            color, width);
    ui_line(g, cx - s * 0.18f, cy + s * 0.52f, cx + s * 0.78f, cy - s * 0.48f,
            color, width);
}

/* 一帧的顶层绘制：先铺背景，再按顺序画侧栏、标题、文件卡、标签栏，
 * 然后按当前页面（欢迎页/概览/树/表）分支，最后叠加任务层、弹层和 toast。
 * 所有热区在绘制过程中登记到 app->hits[]，鼠标事件据此反查。 */
void app_ui_render(App *app, GpGraphics *g)
{
    Layout l;
    compute_layout(app, &l);

    GdipGraphicsClear(g, C_BG);

    app_hit_clear(app);
    if (app->about) {
        draw_about_page(app, g);
        if (app->toast_on && app->modal == 0)
            draw_toast(app, g);
        return;
    }

    draw_sidebar(app, g, &l);
    draw_header(app, g, &l);

    if (app->workbench || !app->tree_valid) {
        draw_workbench(app, g, &l);
    } else {
        app->r_content = ui_rect(l.content_x, l.content_y, l.content_w,
                                 l.content_bottom - l.content_y);
        draw_file_card(app, g, &l);
        draw_tabs(app, g, &l);
        if (app->tab == 0)
            draw_overview(app, g, &l);
        else if (app->tab == 1)
            draw_tree_tab(app, g, &l);
        else
            draw_table_tab(app, g, &l);
    }

    if (app->toast_on && app->modal == 0)
        draw_toast(app, g);
    if (app->modal != 0) {
        app_hit_clear(app);
        draw_modal(app, g);
    }
    if (app->job_busy) {
        app_hit_clear(app);
        draw_job_overlay(app, g);
    }
}

/* 根据当前悬停/拖拽状态选择鼠标指针：手型、缩放、文本或调整大小。 */
int app_ui_cursor(App *app)
{
    if (app->job_busy)
        return app->hover == HIT_JOB_CANCEL ? 32649 : 32512;
    if (app->about)
        return app->hover != HIT_NONE ? 32649 : 32512;
    if (app->modal != 0) {
        if (app->hover != HIT_NONE)
            return 32649; /* IDC_HAND */
        return 32512;     /* IDC_ARROW */
    }
    if (app->hover != HIT_NONE)
        return 32649;
    if (app->tab == 1 && app->tree_valid &&
        ui_contains(app->r_tree_canvas, app->mouse_x, app->mouse_y))
        return app->tree_hover >= 0 ? 32649 : 32646; /* HAND / SIZEALL */
    if (app->tab == 2 && app->table_count > app->table_visible &&
        app->r_table_scrollbar.Width > 0 &&
        app->mouse_x >= app->r_table_scrollbar.X - 8 &&
        app->mouse_x <= app->r_table_scrollbar.X + 10 &&
        app->mouse_y >= app->r_table_scrollbar.Y &&
        app->mouse_y <= app->r_table_scrollbar.Y + app->r_table_scrollbar.Height)
        return 32649;
    return 32512;
}

/* Public entry points used by main.c. */
void app_render(App *app, GpGraphics *g)
{
    app_ui_render(app, g);
}

/* app_cursor 同上，转调 app_ui_cursor。 */
int app_cursor(App *app)
{
    return app_ui_cursor(app);
}

/* ------------------------------------------------------------------------- */
/* Tree view                                                                 */
/* ------------------------------------------------------------------------- */

/* 把编码整数展开成 0/1 字符串（与 app.c 里的 code_text 同义，供绘制使用）。 */
static void ui_code_text(uint64_t code, int length, wchar_t *out, size_t count)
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

/* Compact leaf label for the fitted tree: quote-free and short enough to sit
 * under a leaf without touching its neighbour. */
static void tree_byte_label(unsigned char byte, wchar_t *out, size_t count)
{
    if (count == 0)
        return;
    if (byte >= 33 && byte <= 126) {
        out[0] = (wchar_t)byte;
        out[1] = 0;
        return;
    }
    switch (byte) {
    case 0:  wcsncpy(out, L"NUL", count); break;
    case 9:  wcsncpy(out, L"TAB", count); break;
    case 10: wcsncpy(out, L"LF", count); break;
    case 13: wcsncpy(out, L"CR", count); break;
    case 32: wcsncpy(out, L"SP", count); break;
    default: swprintf(out, count, L"%02X", (unsigned)byte); break;
    }
    out[count - 1] = 0;
}

#define TREE_RING_RX 410.0f
#define TREE_RING_RY 182.0f

/* 树枝颜色：树根偏深（146,62,42），叶子偏亮（196,116,44），
 * 越深的分支 alpha 越高，形成层次；alpha 参数由调用方传入。 */
static ARGB tree_edge_color(int depth, int max_depth, int alpha)
{
    float t = max_depth > 0 ? (float)depth / (float)max_depth : 0.0f;
    int r, g, b;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    /* 由根部陶土红渐变到叶端的深琥珀：浅色画布上要压暗，才撑得住细节。 */
    r = (int)(146.0f + (196.0f - 146.0f) * t);
    g = (int)(62.0f + (116.0f - 62.0f) * t);
    b = (int)(42.0f + (44.0f - 42.0f) * t);
    return ui_rgba(r, g, b, alpha);
}

/* 从父节点到子节点画一条带弯曲的枝干：控制点取两极坐标的中点偏移，
 * 让放射状的树看起来更柔和。 */
static void tree_curve(App *app, float cx, float cy,
                       float x1, float y1, float x2, float y2,
                       float *c1x, float *c1y, float *c2x, float *c2y){
    float ax = atan2f((y1 - cy) / TREE_RING_RY, (x1 - cx) / TREE_RING_RX);
    float bx = atan2f((y2 - cy) / TREE_RING_RY, (x2 - cx) / TREE_RING_RX);
    float d = bx - ax;
    float r1 = hypotf((x1 - cx) / TREE_RING_RX, (y1 - cy) / TREE_RING_RY);
    float r2 = hypotf((x2 - cx) / TREE_RING_RX, (y2 - cy) / TREE_RING_RY);
    float t1 = 0.38f, t2 = 0.74f;
    float a1, a2, rr1, rr2;

    while (d > 3.14159265f)
        d -= 6.28318531f;
    while (d < -3.14159265f)
        d += 6.28318531f;
    if (r1 < 0.02f) {
        *c1x = x1 + (x2 - x1) * 0.38f;
        *c1y = y1 + (y2 - y1) * 0.38f;
        *c2x = x1 + (x2 - x1) * 0.74f;
        *c2y = y1 + (y2 - y1) * 0.74f;
        return;
    }
    a1 = ax + d * t1;
    a2 = ax + d * t2;
    rr1 = (r1 + (r2 - r1) * t1) * app->tree_scale;
    rr2 = (r1 + (r2 - r1) * t2) * app->tree_scale;
    *c1x = cx + cosf(a1) * TREE_RING_RX * rr1;
    *c1y = cy + sinf(a1) * TREE_RING_RY * rr1;
    *c2x = cx + cosf(a2) * TREE_RING_RX * rr2;
    *c2y = cy + sinf(a2) * TREE_RING_RY * rr2;
}

/* 世界坐标 -> 屏幕坐标（比例 + 平移 + 视口原点偏移）。 */
static void tree_screen(App *app, int index, float *sx, float *sy)
{
    float cx = app->r_tree_canvas.X + app->r_tree_canvas.Width * 0.5f;
    float cy = app->r_tree_canvas.Y + app->r_tree_canvas.Height * 0.5f;
    *sx = cx + app->tree_pan_x +
          (app->tree_pos[index].x - app->tree_world_cx) * app->tree_scale;
    *sy = cy + app->tree_pan_y +
          (app->tree_pos[index].y - app->tree_world_cy) * app->tree_scale;
}

/* 哈夫曼树页：工具栏（−/100%/+/适应画布）、统计胶囊、
 * 画布（网格点、同心圆、放射辅助线、枝干、节点、叶子标签）和底部提示。
 *
 * 绘制顺序很关键：先铺网格和参考线，再画密集的底层枝干，然后画真实枝干，
 * 最后画节点和标签，保证文字和圆点永远在最上层。
 * 悬停叶子时会把路径高亮并弹出“字节 = 编码”的标签。 */
static void draw_tree_tab(App *app, GpGraphics *g, const Layout *l)
{
    RectF card = ui_rect(l->content_x, l->content_y, l->content_w,
                         l->content_bottom - l->content_y);
    RectF canvas, footer;
    RectF b_minus, b_plus, b_fit;
    float cx, cy, pad = 42.0f, fit_w, fit_h, zoom_pct;
    int i, compact = 1, dense = 0;
    unsigned char *hl = NULL;
    unsigned char hot[256], soft[256];

    app->r_content = card;
    ui_card(g, card, CARD_RADIUS);
    ui_text(&app->ui, g, L"哈夫曼树",
            ui_rect(card.X + 20.0f, card.Y + 14.0f, 200.0f, 22.0f),
            app->ui.f17b, C_INK, UI_ALIGN_LEFT);
    if (app->is_archive) {
        ui_text(&app->ui, g, L"这不是压缩前的那棵树，但用同一组码长重建后完全等价",
                ui_rect(card.X + 20.0f, card.Y + 39.0f, card.Width - 280.0f, 16.0f),
                app->ui.f10, C_MUTED, UI_ALIGN_LEFT);
    } else {
        ui_text(&app->ui, g, L"以根为中心向外舒展，外圈是字节叶子；悬停叶子查看编码",
                ui_rect(card.X + 20.0f, card.Y + 39.0f, card.Width - 280.0f, 16.0f),
                app->ui.f10, C_MUTED, UI_ALIGN_LEFT);
    }

    b_fit = ui_rect(card.X + card.Width - 88.0f, card.Y + 14.0f, 68.0f, 30.0f);
    b_plus = ui_rect(b_fit.X - 36.0f, card.Y + 14.0f, 28.0f, 30.0f);
    b_minus = ui_rect(b_plus.X - 84.0f, card.Y + 14.0f, 28.0f, 30.0f);
    {
        float group_l = b_minus.X - 6.0f;
        float group_r = b_fit.X + b_fit.Width + 6.0f;
        RectF group = ui_rect(group_l, card.Y + 9.0f, group_r - group_l, 40.0f);
        ui_fill_round(g, group, 10.0f, UI_RGB(252, 251, 251));
        ui_stroke_round(g, group, 10.0f, UI_RGB(245, 245, 243), 1.0f);
    }
    draw_icon_button(app, g, b_minus, ICON_MINUS, HIT_TREE_ZOOM_OUT, 0);
    zoom_pct = app->tree_fit_scale > 0.001f
                   ? app->tree_scale / app->tree_fit_scale * 100.0f
                   : 100.0f;
    if (zoom_pct < 1.0f) zoom_pct = 1.0f;
    {
        wchar_t zoom[24];
        swprintf(zoom, 24, L"%.0f%%", zoom_pct);
        ui_text(&app->ui, g, zoom,
                ui_rect(b_minus.X + b_minus.Width, b_minus.Y, 48.0f,
                        b_minus.Height),
                app->ui.f9b, C_INK_SOFT, UI_ALIGN_CENTER);
    }
    draw_icon_button(app, g, b_plus, ICON_PLUS, HIT_TREE_ZOOM_IN, 0);
    draw_text_button(app, g, b_fit, L"自适应", HIT_TREE_FIT);

    canvas = ui_rect(card.X + 14.0f, card.Y + 62.0f, card.Width - 28.0f,
                     card.Height - 62.0f - 32.0f);
    app->r_tree_canvas = canvas;
    footer = ui_rect(card.X + 18.0f, canvas.Y + canvas.Height + 4.0f,
                     card.Width - 36.0f, 22.0f);
    ui_fill_gradient(g, canvas, 12.0f, C_TECH_BG, C_TECH_BG_2, 0);
    ui_stroke_round(g, canvas, 12.0f, ui_rgba(232, 216, 199, 255), 1.0f);
    ui_clip_round(g, canvas, 12.0f);

    for (float gx = canvas.X + 10.0f; gx < canvas.X + canvas.Width;
         gx += 22.0f) {
        for (float gy = canvas.Y + 10.0f; gy < canvas.Y + canvas.Height;
             gy += 22.0f)
            ui_circle(g, gx, gy, 0.6f, ui_rgba(168, 150, 132, 70));
    }
    {
        ui_circle(g, canvas.X + canvas.Width * 0.5f,
                  canvas.Y + canvas.Height * 0.5f, 190.0f,
                  ui_rgba(181, 82, 57, 16));
        ui_circle(g, canvas.X + canvas.Width * 0.5f,
                  canvas.Y + canvas.Height * 0.5f, 118.0f,
                  ui_rgba(224, 164, 88, 16));
    }

    if (app->tree_pos != NULL && app->tree_pos_count > 0) {
        if (app->tree_fit || app->tree_scale <= 0.0f) {
            fit_w = app->tree_world_w > 1.0f ? app->tree_world_w : 1.0f;
            fit_h = app->tree_world_h > 1.0f ? app->tree_world_h : 1.0f;
            app->tree_scale = ui_min((canvas.Width - pad * 2.0f) / fit_w,
                                     (canvas.Height - pad * 2.0f) / fit_h);
            if (app->tree_pos_count == 1)
                app->tree_scale = 1.0f;
            app->tree_scale = ui_clamp(app->tree_scale, 0.02f, 1.25f);
            app->tree_fit_scale = app->tree_scale;
            app->tree_pan_x = 0;
            app->tree_pan_y = 0;
            app->tree_fit = 0;
        }
        {
            int root_idx = (int)(app->tree.root - app->tree.nodes);
            float zoom_rel = app->tree_fit_scale > 0.001f
                                 ? app->tree_scale / app->tree_fit_scale
                                 : 1.0f;
            tree_screen(app, root_idx, &cx, &cy);
            compact = zoom_rel < 1.35f;
            dense = app->tree.used_count > 24;
        }

        hl = (unsigned char *)calloc((size_t)app->tree.node_count, 1);
        memset(hot, 0, sizeof(hot));
        memset(soft, 0, sizeof(soft));
        for (i = 0; i < app->table_count && i < 5; ++i)
            hot[(unsigned char)app->table_order[i]] = 1;
        if (app->tree.used_count <= 60) {
            for (i = 5; i < app->table_count && i < 10; ++i)
                soft[(unsigned char)app->table_order[i]] = 1;
        }
        if (app->tree_hover >= 0 && hl != NULL) {
            int idx = app->tree_hover;
            while (idx >= 0) {
                hl[idx] = 1;
                if (app->tree.nodes[idx].parent == NULL)
                    break;
                idx = (int)(app->tree.nodes[idx].parent - app->tree.nodes);
            }
        }

        {
            GpPen *ring = NULL;
            int k;
            for (k = 0; k < 12; ++k) {
                float a = 6.28318531f * (float)k / 12.0f;
                ui_line(g, cx, cy,
                        cx + cosf(a) * TREE_RING_RX * app->tree_scale * 0.94f,
                        cy + sinf(a) * TREE_RING_RY * app->tree_scale * 0.94f,
                        ui_rgba(150, 124, 100, 62), 0.8f);
            }
            if (GdipCreatePen1(ui_rgba(199, 124, 58, 85), 1.0f, UnitPixel,
                               &ring) == Ok) {
                for (k = 0; k < 5; ++k) {
                    float rf = 0.18f + 0.18f * (float)k;
                    float rx = TREE_RING_RX * app->tree_scale * rf;
                    float ry = TREE_RING_RY * app->tree_scale * rf;
                    GdipDrawEllipse(g, ring, cx - rx, cy - ry, rx * 2.0f,
                                    ry * 2.0f);
                }
                GdipDeletePen(ring);
            }
            if (GdipCreatePen1(ui_rgba(181, 82, 57, 105), 1.2f, UnitPixel,
                               &ring) == Ok) {
                float rx = TREE_RING_RX * app->tree_scale * 0.94f;
                float ry = TREE_RING_RY * app->tree_scale * 0.94f;
                GdipDrawEllipse(g, ring, cx - rx, cy - ry, rx * 2.0f,
                                ry * 2.0f);
                GdipDeletePen(ring);
            }
        }

        {
            GpPen *pen = NULL;
            if (GdipCreatePen1(ui_rgba(190, 130, 70, dense ? 10 : 20),
                               4.2f, UnitPixel, &pen) == Ok) {
                for (i = 0; i < app->tree.node_count; ++i) {
                    HufNode *node = &app->tree.nodes[i];
                    float x1, y1, x2, y2, c1x, c1y, c2x, c2y;
                    if (node->parent == NULL)
                        continue;
                    tree_screen(app, i, &x2, &y2);
                    tree_screen(app, (int)(node->parent - app->tree.nodes),
                                &x1, &y1);
                    tree_curve(app, cx, cy, x1, y1, x2, y2,
                               &c1x, &c1y, &c2x, &c2y);
                    GdipDrawBezier(g, pen, x1, y1, c1x, c1y, c2x, c2y, x2, y2);
                }
                GdipDeletePen(pen);
            }

            for (i = 0; i < app->tree.node_count; ++i) {
                HufNode *node = &app->tree.nodes[i];
                float x1, y1, x2, y2, c1x, c1y, c2x, c2y;
                ARGB col;
                if (node->parent == NULL)
                    continue;
                if (hl != NULL && hl[i] &&
                    hl[(int)(node->parent - app->tree.nodes)])
                    continue;
                tree_screen(app, i, &x2, &y2);
                tree_screen(app, (int)(node->parent - app->tree.nodes),
                            &x1, &y1);
                tree_curve(app, cx, cy, x1, y1, x2, y2,
                           &c1x, &c1y, &c2x, &c2y);
                col = tree_edge_color(node->depth, app->tree.max_depth,
                                      244 + (int)(11.0f *
                                             (1.0f - (float)node->depth /
                                                      (float)app->tree.max_depth)));
                if (GdipCreatePen1(col, compact ? 1.2f : 1.6f, UnitPixel,
                                   &pen) == Ok) {
                    GdipDrawBezier(g, pen, x1, y1, c1x, c1y, c2x, c2y, x2, y2);
                    GdipDeletePen(pen);
                }
            }

            for (i = 0; i < app->tree.node_count; ++i) {
                HufNode *node = &app->tree.nodes[i];
                float x1, y1, x2, y2, c1x, c1y, c2x, c2y;
                GpPen *pen = NULL;
                if (node->parent == NULL || hl == NULL || !hl[i] ||
                    !hl[(int)(node->parent - app->tree.nodes)])
                    continue;
                tree_screen(app, i, &x2, &y2);
                tree_screen(app, (int)(node->parent - app->tree.nodes), &x1, &y1);
                tree_curve(app, cx, cy, x1, y1, x2, y2,
                           &c1x, &c1y, &c2x, &c2y);
                if (GdipCreatePen1(ui_rgba(224, 164, 88, 80), 9.0f, UnitPixel,
                                   &pen) == Ok) {
                    GdipDrawBezier(g, pen, x1, y1, c1x, c1y, c2x, c2y, x2, y2);
                    GdipDeletePen(pen);
                }
                if (GdipCreatePen1(C_TECH_CYAN, 2.6f, UnitPixel, &pen) == Ok) {
                    GdipDrawBezier(g, pen, x1, y1, c1x, c1y, c2x, c2y, x2, y2);
                    GdipDeletePen(pen);
                }
            }
        }

        for (i = 0; i < app->tree.node_count; ++i) {
            HufNode *node = &app->tree.nodes[i];
            float x, y, ux = 0.0f, uy = 1.0f, ul, persp;
            int is_leaf = node->symbol >= 0;
            int on_path = hl != NULL && hl[i];
            int is_root = node->parent == NULL;
            int is_hot = is_leaf && hot[(unsigned char)node->symbol];
            int is_soft = is_leaf && soft[(unsigned char)node->symbol];
            tree_screen(app, i, &x, &y);

            ul = sqrtf((x - cx) / TREE_RING_RX * ((x - cx) / TREE_RING_RX) +
                       (y - cy) / TREE_RING_RY * ((y - cy) / TREE_RING_RY));
            if (ul > 0.0001f) {
                ux = (x - cx) / TREE_RING_RX / ul;
                uy = (y - cy) / TREE_RING_RY / ul;
            }
            persp = 0.88f +
                    0.24f * (((y - cy) / (canvas.Height * 0.5f)) + 1.0f) * 0.5f;
            persp = ui_clamp(persp, 0.82f, 1.16f);

            if (!is_leaf) {
                float rad = (is_root ? 6.6f : (compact ? 2.5f : 3.8f)) * persp;
                ARGB core = is_root ? C_TECH_INDIGO
                                    : tree_edge_color(node->depth,
                                                      app->tree.max_depth,
                                                      220);
                ui_circle(g, x + 1.6f, y + 2.6f, rad * 1.15f,
                          ui_rgba(120, 95, 75, 60));
                ui_circle(g, x, y, rad + 4.5f, with_alpha(core, 20));
                if (is_root) {
                    ui_circle(g, x, y, 21.0f, ui_rgba(181, 82, 57, 22));
                    ui_circle_stroke(g, x, y, 14.0f,
                                     ui_rgba(199, 124, 58, 120), 1.0f);
                    ui_circle_stroke(g, x, y, 9.5f,
                                     ui_rgba(181, 82, 57, 160), 1.0f);
                }
                ui_circle(g, x, y, rad, core);
                ui_circle_stroke(g, x, y, rad,
                                 ui_rgba(255, 252, 247, 230), 0.9f);
                ui_circle(g, x - rad * 0.28f, y - rad * 0.30f,
                          rad * 0.34f, ui_rgba(255, 255, 255, 210));
                if (is_root) {
                    RectF rb = ui_rect(x - 18.0f, y + 13.0f, 36.0f, 18.0f);
                    ui_fill_round(g, rb, 9.0f, ui_rgba(255, 253, 249, 245));
                    ui_stroke_round(g, rb, 9.0f,
                                    ui_rgba(199, 124, 58, 130), 1.0f);
                    ui_text(&app->ui, g, L"根", rb, app->ui.f9b, C_TECH_CYAN,
                            UI_ALIGN_CENTER);
                }
            } else if (compact && dense && !is_hot && !is_soft && !on_path) {
                ui_circle(g, x + 1.2f, y + 2.0f, 2.2f, ui_rgba(120, 95, 75, 55));
                ui_circle(g, x, y, 4.3f, ui_rgba(199, 124, 58, 45));
                ui_circle(g, x, y, 2.7f, ui_rgba(255, 252, 247, 250));
                ui_circle(g, x, y, 1.5f, ui_rgba(150, 96, 70, 240));
            } else {
                wchar_t label[24];
                RectF lb;
                float bw = compact ? (is_hot ? 40.0f : 36.0f) : 42.0f;
                float bh = compact ? 14.0f : 18.0f;
                float lx, ly;
                ARGB core = on_path || is_hot
                                ? C_TECH_CYAN
                                : (is_soft ? UI_RGB(199, 124, 58)
                                           : UI_RGB(150, 96, 70));
                tree_byte_label((unsigned char)node->symbol, label, 24);

                ui_circle(g, x + 1.2f, y + 2.1f, 3.6f, ui_rgba(120, 95, 75, 55));
                if (is_hot || on_path)
                    ui_circle(g, x, y, 11.0f, ui_rgba(224, 164, 88, 70));
                else if (is_soft)
                    ui_circle(g, x, y, 8.0f, ui_rgba(199, 124, 58, 50));
                ui_circle(g, x, y, 4.7f, ui_rgba(255, 252, 247, 252));
                ui_circle(g, x, y, on_path ? 3.4f : (is_hot ? 3.0f : 2.4f),
                          core);
                ui_circle(g, x - 1.1f, y - 1.2f, 0.9f,
                          ui_rgba(255, 255, 255, 200));
                lx = x + ux * (compact ? 15.0f : 20.0f);
                ly = y + uy * (compact ? 15.0f : 20.0f);
                lb = ui_rect(lx - bw * 0.5f, ly - bh * 0.5f, bw, bh);
                if (lb.X < canvas.X + 4.0f)
                    lb.X = canvas.X + 4.0f;
                if (lb.X + lb.Width > canvas.X + canvas.Width - 4.0f)
                    lb.X = canvas.X + canvas.Width - 4.0f - lb.Width;
                if (lb.Y < canvas.Y + 52.0f)
                    lb.Y = canvas.Y + 52.0f;
                if (lb.Y + lb.Height > canvas.Y + canvas.Height - 4.0f)
                    lb.Y = canvas.Y + canvas.Height - 4.0f - lb.Height;
                if (compact) {
                    ui_fill_round(g, lb, 4.0f, ui_rgba(255, 253, 249, 242));
                    ui_stroke_round(g, lb, 4.0f,
                                    is_hot || on_path
                                        ? ui_rgba(199, 124, 58, 120)
                                        : ui_rgba(226, 212, 197, 255),
                                    0.8f);
                }
                ui_text(&app->ui, g, label, lb, app->ui.f10b,
                        on_path || is_hot
                            ? C_PRIMARY
                            : (is_soft ? UI_RGB(146, 88, 54)
                                       : UI_RGB(84, 74, 64)),
                        UI_ALIGN_CENTER);
            }
        }
        free(hl);
        hl = NULL;

        if (app->tree_hover >= 0 && app->tree_hover < app->tree_pos_count) {
            HufNode *node = &app->tree.nodes[app->tree_hover];
            float x, y, tx, ty;
            wchar_t title[64], ch[32], code[80], freq[48], pct[32], line2[96];
            RectF tip;
            tree_screen(app, app->tree_hover, &x, &y);
            app_byte_char((unsigned char)node->symbol, ch, 32);
            app_format_count(node->weight, freq, 48);
            app_format_pct((double)app->tree.codes[node->symbol].probability,
                           pct, 32);
            ui_code_text(app->tree.codes[node->symbol].code,
                         app->tree.codes[node->symbol].length, code, 80);
            swprintf(title, 64, L"字节 %ls · 0x%02X", ch, node->symbol);
            swprintf(line2, 96, L"编码 %ls · %d bit", code,
                     app->tree.codes[node->symbol].length);
            tx = app->mouse_x + 16.0f;
            ty = app->mouse_y + 16.0f;
            if (tx + 210.0f > card.X + card.Width - 20.0f)
                tx = app->mouse_x - 210.0f - 12.0f;
            if (ty + 84.0f > canvas.Y + canvas.Height - 10.0f)
                ty = app->mouse_y - 84.0f - 12.0f;
            tip = ui_rect(tx, ty, 210.0f, 84.0f);
            ui_shadow(g, tip, 10.0f, 36, 5.0f);
            ui_fill_round(g, tip, 10.0f, C_SURFACE);
            ui_stroke_round(g, tip, 10.0f, UI_RGB(227, 223, 219), 1.0f);
            ui_fill_round(g, ui_rect(tip.X + 12.0f, tip.Y + 12.0f, 28.0f, 20.0f),
                          5.0f, C_PRIMARY_SOFT);
            ui_text(&app->ui, g, ch,
                    ui_rect(tip.X + 12.0f, tip.Y + 12.0f, 28.0f, 20.0f),
                    app->ui.mono10, C_PRIMARY, UI_ALIGN_CENTER);
            ui_text(&app->ui, g, title,
                    ui_rect(tip.X + 46.0f, tip.Y + 12.0f, 150.0f, 20.0f),
                    app->ui.f10b, C_INK, UI_ALIGN_LEFT);
            {
                wchar_t f1[128];
                swprintf(f1, 128, L"出现 %ls 次 · %ls", freq, pct);
                ui_text(&app->ui, g, f1,
                        ui_rect(tip.X + 12.0f, tip.Y + 39.0f, 190.0f, 16.0f),
                        app->ui.f9b, C_MUTED, UI_ALIGN_LEFT);
            }
            ui_text(&app->ui, g, line2,
                    ui_rect(tip.X + 12.0f, tip.Y + 58.0f, 190.0f, 16.0f),
                    app->ui.mono10, UI_RGB(100, 94, 88), UI_ALIGN_LEFT);
        }
    } else {
        ui_text(&app->ui, g, L"没有可绘制的树节点",
                ui_rect(canvas.X, canvas.Y, canvas.Width, canvas.Height),
                app->ui.f11, C_FAINT, UI_ALIGN_CENTER);
    }
    if (app->tree_pos_count > 0) {
        wchar_t leaves[40], depth[40], rootw[48];
        RectF p;
        swprintf(leaves, 40, L"%d 个叶子", app->tree.used_count);
        swprintf(depth, 40, L"树高 %d 层", app->tree.max_depth);
        app_format_bytes((uint64_t)app->tree.total_bytes, rootw, 48);
        p = ui_rect(canvas.X + 14.0f, canvas.Y + 12.0f, 88.0f, 26.0f);
        draw_pill(&app->ui, g, p, leaves, app->ui.f10b,
                  ui_rgba(255, 253, 249, 242), C_TECH_TEXT);
        ui_stroke_round(g, p, 13.0f, ui_rgba(226, 212, 197, 255), 0.9f);
        p = ui_rect(p.X + p.Width + 8.0f, p.Y, 92.0f, 26.0f);
        draw_pill(&app->ui, g, p, depth, app->ui.f10b,
                  ui_rgba(255, 253, 249, 242), C_TECH_TEXT);
        ui_stroke_round(g, p, 13.0f, ui_rgba(226, 212, 197, 255), 0.9f);
        p = ui_rect(p.X + p.Width + 8.0f, p.Y, 130.0f, 26.0f);
        {
            wchar_t root_label[64];
            swprintf(root_label, 64, L"根权 %ls", rootw);
            draw_pill(&app->ui, g, p, root_label, app->ui.f10b,
                      ui_rgba(255, 253, 249, 242), C_TECH_TEXT);
            ui_stroke_round(g, p, 13.0f, ui_rgba(226, 212, 197, 255), 0.9f);
        }
    }
    GdipResetClip(g);

    ui_text(&app->ui, g, L"滚轮缩放 · 拖动画布 · 悬停叶子查看编码",
            ui_rect(footer.X, footer.Y, footer.Width - 220.0f, footer.Height),
            app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"路径高亮 = 该字节的编码",
            ui_rect(footer.X + footer.Width - 220.0f, footer.Y, 220.0f,
                    footer.Height),
            app->ui.f9b, C_FAINT, UI_ALIGN_RIGHT);
}

/* ------------------------------------------------------------------------- */
/* Table view                                                                */
/* ------------------------------------------------------------------------- */

/* 把编码按 0/1 逐位画成小方块，0 和 1 用不同颜色区分。 */
static void draw_code_bits(UiTheme *t, GpGraphics *g, const wchar_t *code,
                           RectF area)
{
    float x = area.X;
    float cw = ui_text_width(t, g, L"0", t->mono10);
    int i;
    if (cw <= 0.1f)
        cw = 6.2f;
    for (i = 0; code[i] && x + cw < area.X + area.Width - 4.0f; ++i) {
        wchar_t ch[2];
        ch[0] = code[i];
        ch[1] = 0;
        ui_text(t, g, ch, ui_rect(x, area.Y, cw + 1.0f, area.Height), t->mono10,
                code[i] == L'1' ? C_PRIMARY : UI_RGB(152, 146, 139),
                UI_ALIGN_LEFT);
        x += cw;
    }
    if (code[i] != 0) {
        ui_text(t, g, L"…", ui_rect(x + 1.0f, area.Y, 12.0f, area.Height),
                t->mono10, C_FAINT, UI_ALIGN_LEFT);
    }
}

/* 编码表页：表头 + 可滚动行（字节、字符、频率、概率、编码、长度），
 * 右侧滚动条可拖动；行数据按频率降序排列，与树上的叶子顺序一致。 */
static void draw_table_tab(App *app, GpGraphics *g, const Layout *l)
{
    RectF card = ui_rect(l->content_x, l->content_y, l->content_w,
                         l->content_bottom - l->content_y);
    RectF header, body, footer, copy;
    float x0, w, c_byte, c_char, c_freq, c_prob, c_len, c_code;
    int i, rows;

    app->r_content = card;
    ui_card(g, card, CARD_RADIUS);
    ui_text(&app->ui, g, L"编码表",
            ui_rect(card.X + 20.0f, card.Y + 14.0f, 180.0f, 22.0f),
            app->ui.f17b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"按频率从高到低排列，编码是规范 Huffman 前缀码",
            ui_rect(card.X + 20.0f, card.Y + 39.0f, card.Width - 200.0f, 16.0f),
            app->ui.f10, C_MUTED, UI_ALIGN_LEFT);

    copy = ui_rect(card.X + card.Width - 130.0f, card.Y + 15.0f, 110.0f, 32.0f);
    draw_button(app, g, copy, L"复制表格", ICON_COPY, BTN_SECONDARY, 1, HIT_COPY);

    header = ui_rect(card.X + 16.0f, card.Y + 60.0f, card.Width - 32.0f, 32.0f);
    body = ui_rect(header.X, header.Y + header.Height, header.Width,
                   card.Height - header.Height - 92.0f);
    footer = ui_rect(card.X + 18.0f, card.Y + card.Height - 26.0f,
                     card.Width - 36.0f, 18.0f);
    app->r_table_area = body;
    app->r_table_scrollbar = ui_rect(0, 0, 0, 0);

    x0 = header.X;
    w = header.Width;
    c_byte = 70.0f;
    c_char = 82.0f;
    c_freq = 92.0f;
    c_prob = 84.0f;
    c_len = 58.0f;
    c_code = w - c_byte - c_char - c_freq - c_prob - c_len;
    if (c_code < 110.0f) {
        c_freq = 76.0f;
        c_prob = 70.0f;
        c_char = 70.0f;
        c_code = w - c_byte - c_char - c_freq - c_prob - c_len;
    }
    ui_fill_round(g, header, 8.0f, UI_RGB(250, 250, 249));
    {
        static const wchar_t *heads[6] = {
            L"字节", L"字符", L"频率", L"概率", L"编码", L"长度"
        };
        float xs[6];
        int k;
        xs[0] = x0 + 10.0f;
        xs[1] = x0 + c_byte;
        xs[2] = x0 + c_byte + c_char;
        xs[3] = x0 + c_byte + c_char + c_freq;
        xs[4] = x0 + c_byte + c_char + c_freq + c_prob;
        xs[5] = x0 + w - 10.0f;
        for (k = 0; k < 6; ++k) {
            UiAlign align = (k == 2 || k == 3 || k == 5) ? UI_ALIGN_RIGHT
                                                         : UI_ALIGN_LEFT;
            float rx = xs[k];
            float rw = (k == 2) ? c_freq : (k == 3 ? c_prob : 200.0f);
            if (k == 3)
                rw = c_prob - 12.0f;
            if (k == 5) {
                rx = xs[5] - 50.0f;
                rw = 50.0f;
            }
            ui_text(&app->ui, g, heads[k],
                    ui_rect(rx, header.Y, rw, header.Height),
                    app->ui.f9b, UI_RGB(156, 151, 144), align);
        }
    }

    app->table_visible = (int)((body.Height - 2.0f) / 34.0f);
    if (app->table_visible < 1)
        app->table_visible = 1;
    if (app->table_scroll > app->table_count - app->table_visible)
        app->table_scroll = app->table_count - app->table_visible;
    if (app->table_scroll < 0)
        app->table_scroll = 0;
    rows = app->table_count - app->table_scroll;
    if (rows > app->table_visible)
        rows = app->table_visible;

    ui_clip_round(g, body, 0.0f);
    for (i = 0; i < rows; ++i) {
        int row_index = app->table_scroll + i;
        int sym = app->table_order[row_index];
        HufCode *hc = &app->tree.codes[sym];
        float ry = body.Y + (float)i * 34.0f;
        wchar_t byte_label[24], char_label[24], freq_text[48], pct[32];
        wchar_t code[80];
        float xs[6];
        int k;

        if (i % 2 == 1)
            ui_fill_round(g, ui_rect(body.X, ry, body.Width, 34.0f), 0.0f,
                          UI_RGB(253, 253, 253));
        if (app->mouse_y >= ry && app->mouse_y < ry + 34.0f &&
            app->mouse_x >= body.X && app->mouse_x < body.X + body.Width)
            ui_fill_round(g, ui_rect(body.X, ry, body.Width, 34.0f), 0.0f,
                          ui_rgba(253, 253, 252, 220));

        xs[0] = x0 + 10.0f;
        xs[1] = x0 + c_byte;
        xs[2] = x0 + c_byte + c_char;
        xs[3] = x0 + c_byte + c_char + c_freq;
        xs[4] = x0 + c_byte + c_char + c_freq + c_prob;
        xs[5] = x0 + w - 10.0f;

        swprintf(byte_label, 24, L"0x%02X", sym);
        app_byte_char((unsigned char)sym, char_label, 24);
        app_format_count(hc->freq, freq_text, 48);
        app_format_pct((double)hc->probability, pct, 32);
        ui_code_text(hc->code, hc->length, code, 80);

        ui_fill_round(g, ui_rect(xs[0], ry + 7.0f, 40.0f, 20.0f), 5.0f,
                      UI_RGB(249, 248, 247));
        ui_text(&app->ui, g, byte_label,
                ui_rect(xs[0], ry + 7.0f, 40.0f, 20.0f), app->ui.mono10,
                UI_RGB(57, 50, 45), UI_ALIGN_CENTER);
        ui_text(&app->ui, g, char_label,
                ui_rect(xs[1], ry, 72.0f, 34.0f), app->ui.f11,
                C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, freq_text,
                ui_rect(xs[2], ry, c_freq - 12.0f, 34.0f), app->ui.f11,
                UI_RGB(89, 83, 78), UI_ALIGN_RIGHT);
        ui_text(&app->ui, g, pct,
                ui_rect(xs[3], ry, c_prob - 12.0f, 34.0f), app->ui.f10,
                C_MUTED, UI_ALIGN_RIGHT);
        draw_code_bits(&app->ui, g, code,
                       ui_rect(xs[4], ry, c_code - 12.0f, 34.0f));
        {
            wchar_t len[24];
            swprintf(len, 24, L"%d bit", hc->length);
            ui_text(&app->ui, g, len,
                    ui_rect(xs[5] - 44.0f, ry, 44.0f, 34.0f), app->ui.f9b,
                    UI_RGB(168, 163, 156), UI_ALIGN_RIGHT);
        }
        (void)k;
    }
    GdipResetClip(g);

    if (app->table_count > app->table_visible) {
        float track_h = body.Height;
        float thumb_h = ui_max(26.0f,
                               track_h * (float)app->table_visible /
                                   (float)app->table_count);
        float max_scroll = (float)(app->table_count - app->table_visible);
        float thumb_y = body.Y + (track_h - thumb_h) *
                                     ((float)app->table_scroll /
                                      (max_scroll > 0 ? max_scroll : 1.0f));
        RectF track = ui_rect(card.X + card.Width - 8.0f, body.Y, 3.0f, track_h);
        app->r_table_scrollbar = track;
        ui_fill_round(g, track, 1.5f, UI_RGB(246, 245, 244));
        ui_fill_round(g, ui_rect(track.X, thumb_y, track.Width, thumb_h), 1.5f,
                      UI_RGB(203, 198, 192));
    }

    ui_text(&app->ui, g, L"按频率降序",
            ui_rect(footer.X, footer.Y, 160.0f, footer.Height),
            app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
    {
        wchar_t count_text[96];
        swprintf(count_text, 96, L"共 %d 种符号 · 滚轮浏览 · Ctrl+C 复制",
                 app->table_count);
        ui_text(&app->ui, g, count_text,
                ui_rect(footer.X + footer.Width - 300.0f, footer.Y, 300.0f,
                        footer.Height),
                app->ui.f9b, C_FAINT, UI_ALIGN_RIGHT);
    }
}

/* ------------------------------------------------------------------------- */
/* About page (full window)                                                  */
/* ------------------------------------------------------------------------- */

/* 画“关于软件”里的小标签，返回它实际占用的宽度，供下一个标签定位。 */
static float draw_about_chip(App *app, GpGraphics *g, float x, float y,
                             const wchar_t *text)
{
    float tw = ui_text_width(&app->ui, g, text, app->ui.f10b);
    RectF r = ui_rect(x, y, tw + 28.0f, 27.0f);
    ui_fill_round(g, r, 13.5f, UI_RGB(250, 250, 249));
    ui_stroke_round(g, r, 13.5f, UI_RGB(246, 245, 244), 1.0f);
    ui_text(&app->ui, g, text, r, app->ui.f10b, UI_RGB(94, 88, 83),
            UI_ALIGN_CENTER);
    return r.Width;
}

/* 一行标签从左到右自动排布，避免字号变大后固定 x 坐标互相压字。 */
static void draw_about_chips(App *app, GpGraphics *g, float x, float y,
                             const wchar_t *const *items, int count)
{
    int i;
    for (i = 0; i < count; ++i) {
        x += draw_about_chip(app, g, x, y, items[i]);
        if (i + 1 < count)
            x += 9.0f;
    }
}

/* 关于页的信息卡：编号、标题、正文和底部一排标签。 */
static void draw_about_card(App *app, GpGraphics *g, RectF r, int number,
                            const wchar_t *title, const wchar_t *body,
                            const wchar_t *const *chips, int chip_count)
{
    wchar_t num[8];
    swprintf(num, 8, L"%02d", number);
    ui_card(g, r, 16.0f);
    ui_text(&app->ui, g, num,
            ui_rect(r.X + 22.0f, r.Y + 19.0f, 40.0f, 18.0f),
            app->ui.mono10, C_PRIMARY, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, title,
            ui_rect(r.X + 62.0f, r.Y + 14.0f, r.Width - 84.0f, 30.0f),
            app->ui.f17b, C_INK, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g, body,
                 ui_rect(r.X + 22.0f, r.Y + 56.0f, r.Width - 44.0f,
                         r.Height - 108.0f),
                 app->ui.f13, C_MUTED, 0);
    draw_about_chips(app, g, r.X + 22.0f, r.Y + r.Height - 44.0f, chips,
                     chip_count);
}

/* “关于软件”整页：
 * 顶部渐变主视觉（标题、说明、版本徽标、班级徽标、装饰树），
 * 下方 2x2 四张卡片（项目、能力、实现、隐私），最底部是页脚。
 * 班级「HUST光电2607班」出现在徽标行、第一张卡正文和页脚三处。 */
static void draw_about_page(App *app, GpGraphics *g)
{
    float w = (float)app->width;
    float h = (float)app->height;
    float hero_h = ui_min(292.0f, ui_max(272.0f, h * 0.39f));
    float margin = w < 1100 ? 36.0f : 48.0f;
    float top, gap = 16.0f, card_w, card_h;
    RectF back;
    wchar_t foot[192];

    /* 顶部深色主视觉：暖棕渐变 + 同心圆 + 树枝装饰。 */
    ui_fill_gradient(g, ui_rect(0, 0, w, hero_h), 0, C_NAVY_TOP,
                     C_NAVY_BOTTOM, 0);
    ui_circle_stroke(g, w * 0.83f, hero_h * 0.4f, 196.0f,
                     ui_rgba(199, 124, 58, 46), 1.0f);
    ui_circle_stroke(g, w * 0.83f, hero_h * 0.4f, 144.0f,
                     ui_rgba(224, 164, 88, 36), 1.0f);
    ui_circle(g, w * 0.83f, hero_h * 0.4f, 88.0f, ui_rgba(199, 124, 58, 14));
    ui_icon(&app->ui, g, ICON_TREE,
            ui_rect(w * 0.83f - 56.0f, hero_h * 0.4f - 56.0f, 112.0f, 112.0f),
            ui_rgba(181, 82, 57, 96), 1.5f);

    back = ui_rect(28.0f, 22.0f, 156.0f, 36.0f);
    ui_fill_round(g, back, 9.0f, ui_rgba(255, 254, 250, 210));
    ui_stroke_round(g, back, 9.0f, UI_RGB(232, 222, 210), 1.0f);
    ui_text(&app->ui, g, L"←  返回工作台", back, app->ui.f10b,
            C_INK_SOFT, UI_ALIGN_CENTER);
    app_hit_add(app, HIT_ABOUT_CLOSE, back);

    ui_text(&app->ui, g, L"ABOUT HUFFMAN STUDIO",
            ui_rect(margin, 72.0f, 460.0f, 18.0f), app->ui.f10b,
            C_PRIMARY, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"让压缩过程，变得可见。",
            ui_rect(margin, 94.0f, w - margin * 2.0f, 52.0f),
            app->ui.f30b, C_INK, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g,
                 L"Huffman Studio 是一个本地优先的无损压缩工作台。"
                 L"它把哈夫曼树、规范码、位流和校验值放进同一个界面，"
                 L"让“为什么能压小”和“为什么能还原”都看得见。",
                 ui_rect(margin, 154.0f, ui_min(720.0f, w - margin * 2.0f), 64.0f),
                 app->ui.f13, UI_RGB(107, 99, 90), 0);

    /* 两枚胶囊：版本号 + 课程/班级署名（HUST光电2607班）。 */
    {
        const wchar_t *ver = L"v1.0 正式版";
        const wchar_t *team = L"HUST光电2607班";
        float vx = margin, vy = 228.0f;
        float vw = ui_text_width(&app->ui, g, ver, app->ui.f10b) + 26.0f;
        float tw = ui_text_width(&app->ui, g, team, app->ui.f10b) + 26.0f;
        ui_fill_round(g, ui_rect(vx, vy, vw, 28.0f), 14.0f, C_PRIMARY);
        ui_text(&app->ui, g, ver, ui_rect(vx, vy, vw, 28.0f), app->ui.f10b,
                UI_RGB(255, 250, 246), UI_ALIGN_CENTER);
        vx += vw + 10.0f;
        ui_fill_round(g, ui_rect(vx, vy, tw, 28.0f), 14.0f,
                      ui_rgba(255, 254, 250, 190));
        ui_stroke_round(g, ui_rect(vx, vy, tw, 28.0f), 14.0f,
                        UI_RGB(226, 212, 197), 1.0f);
        ui_text(&app->ui, g, team, ui_rect(vx, vy, tw, 28.0f), app->ui.f10b,
                C_INK_SOFT, UI_ALIGN_CENTER);
    }

    ui_text(&app->ui, g, L"C11  ·  WIN32  ·  GDI+",
            ui_rect(w - margin - 260.0f, 210.0f, 260.0f, 18.0f),
            app->ui.mono10, UI_RGB(146, 132, 116), UI_ALIGN_RIGHT);
    ui_text(&app->ui, g, L"LOCAL / LOSSLESS / SINGLE EXE",
            ui_rect(w - margin - 330.0f, 232.0f, 330.0f, 18.0f),
            app->ui.mono10, UI_RGB(162, 148, 132), UI_ALIGN_RIGHT);

    top = hero_h + 24.0f;
    card_w = (w - margin * 2.0f - gap) * 0.5f;
    card_h = (h - top - 56.0f - gap) * 0.5f;
    if (card_h < 132.0f)
        card_h = 132.0f;

    {
        static const wchar_t *chips1[] = {
            L"本地优先", L"无网络", L"单文件 256 MB"
        };
        static const wchar_t *chips2[] = {
            L"HUF1", L"CRC32", L"原子写盘"
        };
        static const wchar_t *chips3[] = {
            L"C11", L"Win32 / GDI+", L"0 第三方依赖"
        };
        static const wchar_t *chips4[] = {
            L"不联网", L"不上传", L"CRC32 校验"
        };

        draw_about_card(app, g, ui_rect(margin, top, card_w, card_h), 1,
                        L"关于这个项目",
                        L"面向日常使用的桌面压缩工具：统计 256 种字节频率，用最小堆"
                        L"构建带权路径最短的二叉树，生成规范码并写入位流，毫秒级完成，"
                        L"结果可逐字节验证。打开文件即可看到压缩率、熵和树的形状。"
                        L"本项目是 HUST光电2607班 的课程设计作品。",
                        chips1, 3);
        draw_about_card(app, g,
                        ui_rect(margin + card_w + gap, top, card_w, card_h), 2,
                        L"核心能力",
                        L"压缩任意文件为 .huf；解压前校验魔数、版本、Kraft 关系、"
                        L"补位与 CRC32。另含放射树、规范码表、压缩率/熵分析和拖放"
                        L"工作区；每一步都可撤销，从不覆盖原文件。",
                        chips2, 3);
        draw_about_card(app, g,
                        ui_rect(margin, top + card_h + gap, card_w, card_h), 3,
                        L"技术实现",
                        L"C11 + Win32/GDI+ 原生绘制，不依赖 EasyX、Qt 或 .NET。"
                        L"归档只保存每符号 2 字节码长，解码端重建等价树；核心层可在"
                        L"无窗口环境完整测试，界面与动画全部由 GDI+ 逐帧绘制。",
                        chips3, 3);
        draw_about_card(app, g,
                        ui_rect(margin + card_w + gap, top + card_h + gap,
                                card_w, card_h),
                        4, L"数据与隐私",
                        L"不联网、不上传、不写注册表；编解码全部在内存中完成。"
                        L"单文件上限 256 MB，校验失败拒绝输出，避免坏数据落盘；退出即"
                        L"释放，不留下临时文件。",
                        chips4, 3);
    }

    swprintf(foot, 192,
             L"Huffman Studio 1.0  ·  HUST光电2607班  ·  C11 / Win32 / GDI+");
    ui_text(&app->ui, g, foot,
            ui_rect(margin, h - 36.0f, w - margin * 2.0f - 280.0f, 18.0f),
            app->ui.f9b, C_MUTED, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"所有处理，完全在这台电脑上完成。",
            ui_rect(margin, h - 36.0f, w - margin * 2.0f, 18.0f),
            app->ui.f9b, UI_RGB(45, 118, 86), UI_ALIGN_RIGHT);
}

/* ------------------------------------------------------------------------- */
/* Modal                                                                     */
/* ------------------------------------------------------------------------- */

/* 讲解层里的一张小卡：编号 + 标题 + 正文。 */
static void draw_principle_card(App *app, GpGraphics *g, RectF r, int number,
                                const wchar_t *title, const wchar_t *body)
{
    wchar_t num[8];
    ui_fill_round(g, r, 12.0f, UI_RGB(251, 251, 250));
    ui_stroke_round(g, r, 12.0f, UI_RGB(246, 245, 244), 1.0f);
    swprintf(num, 8, L"%02d", number);
    draw_pill(&app->ui, g, ui_rect(r.X + 14.0f, r.Y + 14.0f, 30.0f, 20.0f),
              num, app->ui.f9b, C_PRIMARY_SOFT, C_PRIMARY);
    ui_text(&app->ui, g, title,
            ui_rect(r.X + 52.0f, r.Y + 12.0f, r.Width - 64.0f, 24.0f),
            app->ui.f13b, C_INK, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g, body,
                 ui_rect(r.X + 14.0f, r.Y + 42.0f, r.Width - 28.0f,
                         r.Height - 50.0f),
                 app->ui.f11, C_MUTED, 0);
}

/* 遮罩弹层，三种形态：
 * 1 = 哈夫曼编码原理（4 张步骤卡 + 公式条），
 * 2 = 关于软件（直接画整页），
 * 3 = 解压完成（对勾、大小、路径、打开文件夹、完成，
 *     并显示“将在 N 秒后自动关闭”的倒计时和进度条）。 */
static void draw_modal(App *app, GpGraphics *g)
{
    float t = ease_out(app->modal_t);
    float w, h, x, y;
    RectF card;

    if (app->modal == 0)
        return;
    ui_fill_round(g, ui_rect(0, 0, (float)app->width, (float)app->height), 0.0f,
                  ui_rgba(29, 23, 20, (int)(100 * t)));

    if (app->modal == 1) {
        w = ui_min(680.0f, (float)app->width - 60.0f);
        h = ui_min(520.0f, (float)app->height - 60.0f);
    } else if (app->modal == 2) {
        w = 440.0f;
        h = 340.0f;
    } else {
        w = 480.0f;
        h = 350.0f;
    }
    x = ((float)app->width - w) * 0.5f;
    y = ((float)app->height - h) * 0.5f + (1.0f - t) * 14.0f;
    card = ui_rect(x, y, w, h);
    app->r_modal_card = card;
    ui_shadow(g, card, 20.0f, 60, 10.0f);
    ui_fill_round(g, card, 18.0f, C_SURFACE);
    ui_stroke_round(g, card, 18.0f, UI_RGB(229, 226, 222), 1.0f);
    draw_icon_button(app, g,
                     ui_rect(card.X + card.Width - 44.0f, card.Y + 12.0f, 30.0f,
                             30.0f),
                     ICON_CLOSE, HIT_MODAL_CLOSE, 1);

    if (app->modal == 1) {
        RectF ico = ui_rect(card.X + 28.0f, card.Y + 26.0f, 44.0f, 44.0f);
        float grid_top, grid_bottom, grid_h, gw;
        RectF formula;
        ui_fill_round(g, ico, 12.0f, C_PRIMARY_SOFT);
        ui_icon(&app->ui, g, ICON_TREE,
                ui_rect(ico.X + 11.0f, ico.Y + 11.0f, 22.0f, 22.0f), C_PRIMARY,
                1.6f);
        ui_text(&app->ui, g, L"哈夫曼编码，为什么有效？",
                ui_rect(card.X + 86.0f, card.Y + 24.0f, card.Width - 130.0f, 28.0f),
                app->ui.f20b, C_INK, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"用更短的码表示更常见的字节，而且保证解码唯一。",
                ui_rect(card.X + 87.0f, card.Y + 53.0f, card.Width - 140.0f, 18.0f),
                app->ui.f10, C_MUTED, UI_ALIGN_LEFT);

        grid_top = card.Y + 92.0f;
        grid_bottom = card.Y + h - 154.0f;
        grid_h = (grid_bottom - grid_top - 14.0f) * 0.5f;
        gw = (card.Width - 70.0f) * 0.5f;
        draw_principle_card(app, g, ui_rect(card.X + 28.0f, grid_top, gw, grid_h),
                            1, L"统计频率",
                            L"扫描文件，统计 256 种字节各自出现了多少次。这一步决定了树的形状。");
        draw_principle_card(app, g,
                            ui_rect(card.X + 42.0f + gw, grid_top, gw, grid_h),
                            2, L"合并最小权重",
                            L"每次取出权重最小的两棵树，合并成一棵新的树，直到只剩下一棵。");
        draw_principle_card(app, g,
                            ui_rect(card.X + 28.0f, grid_top + grid_h + 14.0f,
                                    gw, grid_h),
                            3, L"生成前缀码",
                            L"向左走记 0，向右走记 1。没有任何一个码是另一个码的前缀。");
        draw_principle_card(app, g,
                            ui_rect(card.X + 42.0f + gw,
                                    grid_top + grid_h + 14.0f, gw, grid_h),
                            4, L"打包并校验",
                            L"只保存码长，再按位写入数据；解码后计算 CRC32 验证原文。");

        formula = ui_rect(card.X + 28.0f, card.Y + h - 118.0f, card.Width - 56.0f,
                          66.0f);
        ui_fill_round(g, formula, 12.0f, UI_RGB(250, 243, 234));
        ui_stroke_round(g, formula, 12.0f, UI_RGB(235, 223, 209), 1.0f);
        ui_text(&app->ui, g, L"香农熵  H = −Σ p·log₂p",
                ui_rect(formula.X + 16.0f, formula.Y + 9.0f,
                        formula.Width * 0.36f - 20.0f, 20.0f),
                app->ui.f9b, C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"平均码长  L̄ = Σ p·ℓ",
                ui_rect(formula.X + formula.Width * 0.37f, formula.Y + 9.0f,
                        formula.Width * 0.32f - 20.0f, 20.0f),
                app->ui.f9b, C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"编码效率  η = H / L̄",
                ui_rect(formula.X + formula.Width * 0.70f, formula.Y + 9.0f,
                        formula.Width * 0.29f - 8.0f, 20.0f),
                app->ui.f9b, C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"贪心构建 · O(n log n) · n ≤ 256 · Esc 关闭",
                ui_rect(card.X + 28.0f, formula.Y + 40.0f, formula.Width, 16.0f),
                app->ui.f9b, C_MUTED, UI_ALIGN_LEFT);
    } else if (app->modal == 2) {
        RectF logo = ui_rect(card.X + w * 0.5f - 28.0f, card.Y + 28.0f, 56.0f,
                             56.0f);
        ui_shadow(g, logo, 16.0f, 40, 5.0f);
        ui_fill_gradient(g, logo, 16.0f, UI_RGB(189, 125, 68),
                         UI_RGB(161, 72, 50), 1);
        ui_icon(&app->ui, g, ICON_TREE,
                ui_rect(logo.X + 14.0f, logo.Y + 14.0f, 28.0f, 28.0f),
                UI_RGB(255, 255, 255), 1.7f);
        ui_text(&app->ui, g, L"Huffman Studio",
                ui_rect(card.X, card.Y + 98.0f, w, 28.0f), app->ui.f20b, C_INK,
                UI_ALIGN_CENTER);
        draw_pill(&app->ui, g,
                  ui_rect(card.X + w * 0.5f - 54.0f, card.Y + 130.0f, 108.0f,
                          22.0f),
                  L"v1.0 正式版", app->ui.f9b, C_PRIMARY_SOFT, C_PRIMARY);
        ui_text_wrap(&app->ui, g,
                     L"用 C 语言实现的哈夫曼编码器。原生 Win32 + GDI+ 界面，"
                     L"包含树形可视化、编码表、CRC32 完整性校验和压缩效果分析。",
                     ui_rect(card.X + 44.0f, card.Y + 166.0f, w - 88.0f, 58.0f),
                     app->ui.f10, C_MUTED, 1);
        ui_text(&app->ui, g, L"“每一个 bit，都有它的理由。”",
                ui_rect(card.X, card.Y + 235.0f, w, 20.0f), app->ui.f10b,
                UI_RGB(172, 87, 66), UI_ALIGN_CENTER);
        draw_button(app, g,
                    ui_rect(card.X + w * 0.5f - 60.0f, card.Y + h - 56.0f, 120.0f,
                            36.0f),
                    L"开始使用", ICON_CHECK, BTN_PRIMARY, 1, HIT_MODAL_DONE);
    } else {
        RectF circle = ui_rect(card.X + w * 0.5f - 30.0f, card.Y + 28.0f, 60.0f,
                               60.0f);
        wchar_t size_text[64];
        ui_circle(g, circle.X + 30.0f, circle.Y + 30.0f, 30.0f, C_GREEN_SOFT);
        app_ui_draw_checkmark(g, circle.X + 30.0f, circle.Y + 30.0f, 26.0f,
                              C_GREEN, 3.0f);
        ui_text(&app->ui, g, L"解压完成",
                ui_rect(card.X, card.Y + 100.0f, w, 28.0f), app->ui.f20b, C_INK,
                UI_ALIGN_CENTER);
        ui_text(&app->ui, g, L"CRC32 校验通过，数据与原始文件完全一致。",
                ui_rect(card.X + 30.0f, card.Y + 132.0f, w - 60.0f, 18.0f),
                app->ui.f10, C_MUTED, UI_ALIGN_CENTER);
        app_format_bytes(app->modal_out_size, size_text, 64);
        ui_fill_round(g,
                      ui_rect(card.X + 30.0f, card.Y + 162.0f, w - 60.0f, 52.0f),
                      10.0f, UI_RGB(251, 250, 250));
        ui_text(&app->ui, g, L"文件大小",
                ui_rect(card.X + 44.0f, card.Y + 171.0f, 80.0f, 14.0f),
                app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, size_text,
                ui_rect(card.X + 44.0f, card.Y + 187.0f, 140.0f, 20.0f),
                app->ui.f13b, C_INK, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"校验",
                ui_rect(card.X + w - 120.0f, card.Y + 171.0f, 76.0f, 14.0f),
                app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, L"CRC32 通过",
                ui_rect(card.X + w - 120.0f, card.Y + 187.0f, 90.0f, 20.0f),
                app->ui.f10b, UI_RGB(45, 118, 86), UI_ALIGN_LEFT);
        ui_text(&app->ui, g, app->modal_out_path,
                ui_rect(card.X + 30.0f, card.Y + 224.0f, w - 60.0f, 16.0f),
                app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);
        /* 自动关闭提示：一条倒计时文字 + 一条细进度条，让“它会自己消失”
           这件事在视觉上可预期，而不是等用户去猜。 */
        if (app->modal_close_at != 0) {
            uint64_t now = GetTickCount64();
            uint64_t remain = app->modal_close_at > now
                                  ? app->modal_close_at - now : 0;
            int left = (int)((remain + 999) / 1000);
            float frac = ui_clamp((float)remain / 6000.0f, 0.0f, 1.0f);
            float bar_x = card.X + (w - 220.0f) * 0.5f;
            float bar_y = card.Y + 268.0f;
            wchar_t hint[96];
            swprintf(hint, 96,
                     L"将在 %d 秒后自动关闭  ·  点击“完成”立即关闭", left);
            ui_text(&app->ui, g, hint,
                    ui_rect(card.X + 20.0f, card.Y + 246.0f, w - 40.0f, 16.0f),
                    app->ui.f9b, C_MUTED, UI_ALIGN_CENTER);
            ui_fill_round(g, ui_rect(bar_x, bar_y, 220.0f, 4.0f), 2.0f,
                          ui_rgba(220, 216, 211, 200));
            if (frac > 0.0f)
                ui_fill_round(g, ui_rect(bar_x, bar_y, 220.0f * frac, 4.0f),
                              2.0f, ui_rgba(189, 125, 68, 210));
        } else {
            ui_text(&app->ui, g, L"Esc 或点击“完成”关闭",
                    ui_rect(card.X + 20.0f, card.Y + 246.0f, w - 40.0f, 16.0f),
                    app->ui.f9b, C_FAINT, UI_ALIGN_CENTER);
        }
        draw_button(app, g,
                    ui_rect(card.X + 30.0f, card.Y + h - 58.0f, 158.0f, 38.0f),
                    L"打开所在文件夹", ICON_FOLDER, BTN_SECONDARY, 1,
                    HIT_MODAL_FOLDER);
        draw_button(app, g,
                    ui_rect(card.X + w - 130.0f, card.Y + h - 58.0f, 100.0f,
                            38.0f),
                    L"完成", ICON_CHECK, BTN_PRIMARY, 1, HIT_MODAL_DONE);
    }
}

/* ------------------------------------------------------------------------- */
/* Toast                                                                     */
/* ------------------------------------------------------------------------- */

/* 右下角提示条：圆角白卡 + 左侧图标（成功绿 / 失败红），
 * 3.3 秒后开始淡出，3.6 秒后由 app_tick 关掉。 */
static void draw_toast(App *app, GpGraphics *g)
{
    uint64_t age = GetTickCount64() - app->toast_start;
    float alpha = 1.0f;
    float w, tw, h = 44.0f, x, y;
    RectF r;
    int icon = app->toast_error ? ICON_ALERT : ICON_CHECK;

    if (age < 160)
        alpha = (float)age / 160.0f;
    else if (age > 3300)
        alpha = ui_clamp((float)(3600 - age) / 300.0f, 0.0f, 1.0f);
    if (alpha <= 0.01f || age > 4000)
        return;
    tw = ui_text_width(&app->ui, g, app->toast_text, app->ui.f11);
    w = ui_min(tw + 60.0f, (float)app->width - 80.0f);
    x = ((float)app->width - w) * 0.5f;
    y = (float)app->height - 66.0f + (1.0f - alpha) * 8.0f;
    r = ui_rect(x, y, w, h);
    ui_shadow(g, r, 12.0f, (int)(46 * alpha), 5.0f);
    ui_fill_round(g, r, 12.0f, ui_rgba(255, 253, 249, (int)(250 * alpha)));
    ui_stroke_round(g, r, 12.0f, ui_rgba(228, 216, 202, (int)(245 * alpha)),
                    1.0f);
    ui_circle(g, r.X + 24.0f, r.Y + 22.0f, 11.0f,
              app->toast_error ? ui_rgba(168, 63, 47, (int)(45 * alpha))
                               : ui_rgba(58, 124, 92, (int)(45 * alpha)));
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + 17.0f, r.Y + 15.0f, 14.0f, 14.0f),
            app->toast_error ? C_RED : C_GREEN, 1.5f);
    ui_text(&app->ui, g, app->toast_text,
            ui_rect(r.X + 44.0f, r.Y, w - 58.0f, h), app->ui.f11,
            ui_rgba(52, 46, 40, (int)(250 * alpha)), UI_ALIGN_LEFT);
}
