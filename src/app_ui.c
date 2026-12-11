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

#include "ui_palette.h"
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
    float title_y;
    float subtitle_y;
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
    l->side_w = app->width < 1120 ? 178.0f : 196.0f;
    l->content_x = l->side_w + (app->width < 1120 ? 22.0f : 28.0f);
    l->content_w = (float)app->width - l->content_x -
                   (app->width < 1120 ? 22.0f : 28.0f);
    if (l->content_w < 600)
        l->content_w = 600;
    l->content_right = l->content_x + l->content_w;
    l->compact = app->height < 740;
    l->title_y = l->compact ? 15.0f : 19.0f;
    l->subtitle_y = l->compact ? 54.0f : 61.0f;
    l->file_y = l->compact ? 82.0f : 94.0f;
    l->file_h = l->compact ? 70.0f : 78.0f;
    l->tabs_h = 38.0f;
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
 * 主操作用实色，次操作用描边，悬停和按下时保留对比度。 */
static void draw_button(App *app, GpGraphics *g, RectF r, const wchar_t *text,
                        UiIcon icon, BtnStyle style, int enabled, int id)
{
    int hover = enabled && app->hover == id;
    int pressed = enabled && app->pressed == id;
    float tw, total, content_x;
    ARGB fg, icon_color;
    GpFont *font = app->ui.f13b;

    RectF hit = r;
    if (pressed)
        r.Y += 1.0f;

    if (!enabled) {
        ui_fill_round(g, r, 9.0f, C_RECESSED);
        ui_stroke_round(g, r, 9.0f, C_BORDER_SOFT, 1.0f);
        fg = icon_color = C_FAINT;
    } else if (style == BTN_PRIMARY) {
        ui_fill_gradient(g, r, 9.0f,
                         hover ? C_PRIMARY_2 : C_PRIMARY,
                         pressed ? C_PRIMARY_3 : C_PRIMARY, 1);
        fg = icon_color = C_ON_ACCENT;
    } else {
        ui_fill_round(g, r, 9.0f, hover ? C_HOVER : C_ELEVATED);
        if (style == BTN_SECONDARY)
            ui_stroke_round(g, r, 9.0f, hover ? C_PRIMARY_3 : C_BORDER, 1.0f);
        fg = C_INK;
        icon_color = hover ? C_PRIMARY : C_INK_SOFT;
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
        app_hit_add(app, id, hit);
}

/* 方形图标按钮（树页的 −/+/适应 和表格页的复制），同样带悬停/按下/禁用态。 */
static void draw_icon_button(App *app, GpGraphics *g, RectF r, UiIcon icon,
                             int id, int danger)
{
    int hover = app->hover == id;
    int pressed = app->pressed == id;
    if (hover)
        ui_fill_round(g, r, 8.0f,
                      danger ? C_RED_SOFT : C_HOVER);
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + (r.Width - 16.0f) * 0.5f,
                    r.Y + (r.Height - 16.0f) * 0.5f + (pressed ? 1.0f : 0.0f),
                    16.0f, 16.0f),
            hover ? (danger ? C_RED : C_INK_SOFT) : C_MUTED,
            1.6f);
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
        ui_fill_round(g, r, 8.0f, C_PRIMARY_SOFT);
        ui_stroke_round(g, r, 8.0f, C_BORDER, 1.0f);
        ui_fill_round(g, ui_rect(r.X + 4.0f, r.Y + 11.0f, 2.0f, r.Height - 22.0f),
                      1.0f, C_PRIMARY);
    } else if (hover) {
        ui_fill_round(g, r, 8.0f, C_HOVER);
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

/* 画整个左侧栏：品牌区（图标 + 名称 + 副标题）、导航列表、底部“本地处理”卡片，
 * 最右侧一条 1px 分隔线把侧栏和内容区分开。
 * 导航项由 draw_nav_item 绘制并登记热区 HIT_NAV_1/2。 */
static void draw_sidebar(App *app, GpGraphics *g, const Layout *l)
{
    RectF side = ui_rect(0, 0, l->side_w, (float)app->height);
    RectF logo = ui_rect(18, 23, 40, 40);
    float nav_w = side.Width - 26.0f;
    wchar_t cap[48], limit[40];

    app->r_sidebar = side;
    ui_fill_gradient(g, side, 0, C_NAVY_TOP, C_NAVY_BOTTOM, 0);
    ui_line(g, side.Width - 0.5f, 0, side.Width - 0.5f, side.Height, C_BORDER_SOFT, 1);

    ui_fill_gradient(g, logo, 10, UI_RGB(31, 78, 85), C_PRIMARY_SOFT, 1);
    ui_stroke_round(g, logo, 10, with_alpha(C_PRIMARY, 132), 1);
    ui_icon(&app->ui, g, ICON_TREE, ui_rect(28, 33, 20, 20), C_PRIMARY, 1.9f);
    ui_text(&app->ui, g, L"Huffman", ui_rect(67, 22, side.Width - 72, 23),
            app->ui.f15b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"STUDIO", ui_rect(68, 44, side.Width - 74, 15),
            app->ui.mono10, C_MUTED, UI_ALIGN_LEFT);
    ui_line(g, 18, 85, side.Width - 18, 85, C_BORDER_SOFT, 1);

    draw_nav_item(app, g, ui_rect(13, 104, nav_w, 42), ICON_CHART,
                  L"压缩工作台", 1, HIT_NAV_WORKBENCH);
    draw_nav_item(app, g, ui_rect(13, 152, nav_w, 39), ICON_OPEN,
                  L"打开文件", 0, HIT_OPEN);
    draw_nav_item(app, g, ui_rect(13, 197, nav_w, 39), ICON_INFO,
                  L"关于软件", 0, HIT_NAV_ABOUT);

    app_format_bytes(app->max_bytes, limit, 40);
    swprintf(cap, 48, L"单文件上限 %ls", limit);
    ui_line(g, 18, side.Height - 78, side.Width - 18, side.Height - 78,
            C_BORDER_SOFT, 1);
    ui_text(&app->ui, g, cap, ui_rect(18, side.Height - 65, side.Width - 34, 22),
            app->ui.f10, C_MUTED, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"Huffman Studio  v2.1",
            ui_rect(18, side.Height - 38, side.Width - 34, 18),
            app->ui.mono10, C_FAINT, UI_ALIGN_LEFT);

}

/* ------------------------------------------------------------------------- */
/* Header                                                                    */
/* ------------------------------------------------------------------------- */

/* 画顶部标题区：标题与文件分析摘要，
 * 右上角是“本地处理 · 无上传”状态胶囊。
 * 文件卡出现后说明文字会换成统计摘要（符号数、平均码长）。 */
static void draw_header(App *app, GpGraphics *g, const Layout *l)
{
    wchar_t info[192];
    float max_text_w;
    RectF status;

    ui_text(&app->ui, g, app->workbench ? L"压缩工作台" : L"文件分析",
            ui_rect(l->content_x, l->title_y, 288, 40),
            app->ui.f27b, C_INK, UI_ALIGN_LEFT);
    if (app->workbench)
        wcscpy(info, L"压缩、还原并查看文件的编码结构。");
    else
        swprintf(info, 192, L"%d 种字节 · 平均码长 %.2f bit / 字节",
                 app->tree.used_count, (double)app->tree.avg_code_len);
    max_text_w = l->content_w - 185;
    ui_text(&app->ui, g, info,
            ui_rect(l->content_x, l->subtitle_y, max_text_w, 18),
            app->ui.f11, C_MUTED, UI_ALIGN_LEFT);

    status = ui_rect(l->content_right - 156, l->title_y + 7, 156, 30);
    ui_fill_round(g, status, 8, C_GREEN_SOFT);
    ui_stroke_round(g, status, 8, with_alpha(C_GREEN, 72), 1);
    ui_icon(&app->ui, g, ICON_SHIELD, ui_rect(status.X + 10, status.Y + 7, 16, 16),
            C_GREEN, 1.5f);
    ui_text(&app->ui, g, L"仅本机处理",
            ui_rect(status.X + 33, status.Y, status.Width - 43, status.Height),
            app->ui.f10b, C_GREEN, UI_ALIGN_LEFT);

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
    const wchar_t *location;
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
        badge_fg = C_GREEN;
    }
    ui_fill_round(g, icon_box, 14.0f, tint);
    ui_icon(&app->ui, g, app->is_archive ? ICON_ARCHIVE : ICON_FILE,
            ui_rect(icon_box.X + 13.0f, icon_box.Y + 13.0f, 24.0f, 24.0f),
            icon_color, 1.7f);

    text_x = icon_box.X + icon_box.Width + 14.0f;
    close_box = ui_rect(card.X + card.Width - 42.0f, card.Y + 10.0f, 28.0f, 28.0f);
    folder_box = ui_rect(card.X + card.Width - 42.0f,
                         card.Y + card.Height - 38.0f, 28.0f, 28.0f);
    stats_x = close_box.X - 248.0f;
    if (card.Width < 720.0f)
        stats_x += 134.0f;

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

    location = app->is_demo ? L"内置演示数据 · 可随时重新载入" : app->path;
    path_r = ui_rect(text_x, card.Y + card.Height - 31.0f,
                     stats_x - 14.0f - text_x, 17.0f);
    ui_text(&app->ui, g, location, path_r, app->ui.f10, C_MUTED, UI_ALIGN_LEFT);

    /* right-hand statistics */
    if (stats_x > text_x) {
        wchar_t label[32];
        RectF div = ui_rect(stats_x - 16.0f, card.Y + 18.0f, 1.0f,
                            card.Height - 36.0f);
        ui_line(g, div.X, div.Y, div.X, div.Y + div.Height,
                C_BORDER_SOFT, 1.0f);
        wcsncpy(label, app->is_archive ? L"归档大小" : L"文件大小", 31);
        ui_text(&app->ui, g, label,
                ui_rect(stats_x, card.Y + 17.0f, 96.0f, 14.0f),
                app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, app->size_text,
                ui_rect(stats_x, card.Y + 34.0f, 100.0f, 22.0f),
                app->ui.f13b, C_INK_SOFT, UI_ALIGN_LEFT);

        if (card.Width >= 720.0f) {
            ui_text(&app->ui, g, L"修改时间",
                    ui_rect(stats_x + 112.0f, card.Y + 17.0f, 100.0f, 14.0f),
                    app->ui.f9b, C_FAINT, UI_ALIGN_LEFT);
            ui_text(&app->ui, g, app->modified_text[0] ? app->modified_text : L"—",
                    ui_rect(stats_x + 112.0f, card.Y + 34.0f, 127.0f, 22.0f),
                    app->ui.f10, C_INK_SOFT, UI_ALIGN_LEFT);
        }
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
    ui_fill_round(g, track, 11.0f, C_RECESSED);
    indicator = ui_rect(track.X + 3.0f + app->tab_pos * cell_w,
                        track.Y + 3.0f, cell_w, track.Height - 6.0f);
    ui_stroke_round(g, track, 11.0f, C_BORDER_SOFT, 1.0f);
    ui_fill_round(g, indicator, 8.0f, C_PRIMARY_SOFT);

    for (i = 0; i < 3; ++i) {
        RectF cell = ui_rect(track.X + 3.0f + (float)i * cell_w, track.Y,
                             cell_w, track.Height);
        int active = app->tab == i;
        float tw = ui_text_width(&app->ui, g, labels[i], app->ui.f12);
        float total = 15.0f + 6.0f + tw;
        float tx = cell.X + (cell.Width - total) * 0.5f;
        ARGB fg = active ? C_PRIMARY_3 : C_MUTED;
        ui_icon(&app->ui, g, icons[i],
                ui_rect(tx, cell.Y + (cell.Height - 15.0f) * 0.5f, 15.0f, 15.0f),
                fg, 1.6f);
        ui_text(&app->ui, g, labels[i],
                ui_rect(tx + 21.0f, cell.Y, tw + 3.0f, cell.Height),
                app->ui.f12, fg, UI_ALIGN_LEFT);
        app_hit_add(app, HIT_TAB_OVERVIEW + i, cell);
    }

    if (l->content_w >= 500.0f) {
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
/* Workbench: two explicit drop tasks                                        */
/* ------------------------------------------------------------------------- */

static void draw_demo_flow(App *app, GpGraphics *g, float x, float y)
{
    static const UiIcon icons[] = {ICON_FILE, ICON_TREE, ICON_ARCHIVE};
    for (int i = 0; i < 3; ++i) {
        float at = x + 56.0f * i;
        ARGB accent = i == 2 ? C_VIOLET : C_PRIMARY;
        RectF tile = ui_rect(at - 17, y - 17, 34, 34);
        if (i < 2) {
            ui_line(g, at + 18, y, at + 38, y, C_BORDER, 1.0f);
            ui_circle(g, at + 28, y, 1.6f, C_FAINT);
        }
        ui_fill_round(g, tile, 7, i == 2 ? C_VIOLET_SOFT : C_PRIMARY_SOFT);
        ui_stroke_round(g, tile, 7, with_alpha(accent, 90), 1);
        ui_icon(&app->ui, g, icons[i], ui_rect(at - 9, y - 9, 18, 18), accent, 1.5f);
    }
}

/* Static guide marks inside the drag target. Reuse one brush for the field. */
static void draw_drop_pattern(GpGraphics *g, RectF r, ARGB accent)
{
    GpSolidFill *brush = NULL;
    float cx = r.X + r.Width * 0.5f, cy = r.Y + r.Height * 0.5f;
    if (r.Width < 180 || r.Height < 92 ||
        GdipCreateSolidFill(with_alpha(accent, 44), &brush) != Ok)
        return;
    for (float x = r.X + 17; x < r.X + r.Width - 13; x += 22) {
        for (float y = r.Y + 17; y < r.Y + r.Height - 13; y += 22) {
            if (fabsf(x - cx) > 95 || fabsf(y - cy) > 53)
                GdipFillEllipse(g, (GpBrush *)brush, x, y, 1.45f, 1.45f);
        }
    }
    GdipDeleteBrush((GpBrush *)brush);
}

static void draw_task_card(App *app, GpGraphics *g, RectF card, int decompress)
{
    int drop_hit = decompress ? HIT_DROP_DECOMPRESS : HIT_DROP_COMPRESS;
    int open_hit = decompress ? HIT_OPEN_DECOMPRESS : HIT_OPEN_COMPRESS;
    int hover = app->hover == drop_hit || app->hover == open_hit;
    ARGB accent = decompress ? C_VIOLET : C_PRIMARY;
    ARGB tint = decompress ? C_VIOLET_SOFT : C_PRIMARY_SOFT;
    RectF icon = ui_rect(card.X + 24, card.Y + 22, 48, 48);
    RectF action = ui_rect(card.X + 24, card.Y + card.Height - 66, 158, 42);
    RectF drop = ui_rect(card.X + 24, card.Y + 110, card.Width - 48,
                         action.Y - card.Y - 129);
    float cx = drop.X + drop.Width * 0.5f, cy = drop.Y + drop.Height * 0.5f;
    app->r_drop_compress = decompress ? app->r_drop_compress : card;
    app->r_drop_decompress = decompress ? card : app->r_drop_decompress;

    ui_fill_gradient(g, card, 15, C_SURFACE, C_RECESSED, 1);
    ui_stroke_round(g, card, 15, hover ? with_alpha(accent, 170) : C_BORDER, 1);
    ui_fill_round(g, icon, 11, tint);
    ui_stroke_round(g, icon, 11, with_alpha(accent, 82), 1);
    ui_icon(&app->ui, g, decompress ? ICON_EXPAND : ICON_COMPRESS,
            ui_rect(icon.X + 12, icon.Y + 12, 24, 24), accent, 1.85f);
    ui_text(&app->ui, g, decompress ? L"解压归档" : L"压缩文件",
            ui_rect(icon.X + 62, card.Y + 23, card.Width - 108, 44),
            app->ui.f24b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, decompress ? L"校验 CRC32 后还原原始数据。"
                                    : L"分析编码，预览大小，保存为 .huf 归档。",
            ui_rect(card.X + 24, card.Y + 80, card.Width - 48, 21),
            app->ui.f11, C_MUTED, UI_ALIGN_LEFT);

    if (drop.Height >= 60) {
        ui_fill_gradient(g, drop, 11, hover ? tint : C_RECESSED,
                         decompress ? UI_RGB(19, 22, 42) : UI_RGB(13, 29, 42), 1);
        draw_drop_pattern(g, drop, accent);
        ui_stroke_round_dashed(g, drop, 11, with_alpha(accent, hover ? 211 : 100), 1.05f);
        if (drop.Height > 99) {
            ui_fill_round(g, ui_rect(cx - 20, cy - 43, 40, 38), 8, tint);
            ui_icon(&app->ui, g, decompress ? ICON_ARCHIVE : ICON_FILE,
                    ui_rect(cx - 9, cy - 33, 18, 18), accent, 1.65f);
        }
        ui_text(&app->ui, g, decompress ? L"拖入 .huf 归档" : L"拖入要压缩的文件",
                ui_rect(drop.X + 6, cy + (drop.Height > 99 ? 4 : -11),
                        drop.Width - 12, 24), app->ui.f13b, C_INK_SOFT, UI_ALIGN_CENTER);
        if (drop.Height > 116)
            ui_text(&app->ui, g, L"支持同时拖入多个文件",
                    ui_rect(drop.X + 5, cy + 29, drop.Width - 10, 19),
                    app->ui.f10, C_MUTED, UI_ALIGN_CENTER);
    }

    app_hit_add(app, drop_hit, card);
    draw_button(app, g, action, decompress ? L"选择归档" : L"选择文件",
                decompress ? ICON_ARCHIVE : ICON_FOLDER,
                decompress ? BTN_SECONDARY : BTN_PRIMARY, 1, open_hit);
    if (card.Width > 354)
        ui_text(&app->ui, g, decompress ? L"CRC32 完整性校验" : L"规范哈夫曼编码",
                ui_rect(action.X + action.Width + 8, action.Y,
                        card.X + card.Width - action.X - action.Width - 34, 42),
                app->ui.f10, C_FAINT, UI_ALIGN_RIGHT);
}

static void draw_workbench(App *app, GpGraphics *g, const Layout *l)
{
    RectF area = ui_rect(l->content_x, l->file_y, l->content_w,
                         l->content_bottom - l->file_y);
    RectF demo = ui_rect(area.X, area.Y, area.Width, l->compact ? 105 : 120);
    float gap = 16, y = demo.Y + demo.Height + gap;
    float card_w = (area.Width - gap) * 0.5f;
    float card_h = area.Y + area.Height - y;
    RectF sample = ui_rect(demo.X + demo.Width - 168, demo.Y + (demo.Height - 42) * 0.5f,
                           145, 42);
    app->r_file_card = ui_rect(0, 0, 0, 0);
    app->r_tabs = ui_rect(0, 0, 0, 0);
    app->r_content = area;

    ui_fill_gradient(g, demo, 15, UI_RGB(23, 51, 63), UI_RGB(27, 29, 53), 1);
    ui_stroke_round(g, demo, 15, UI_RGB(60, 96, 111), 1);
    ui_text(&app->ui, g, L"三维编码演示",
            ui_rect(demo.X + 24, demo.Y + (demo.Height - 68) * 0.5f, 283, 38),
            app->ui.f24b, C_INK, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"用内置样本观察压缩率与实际编码路径。",
            ui_rect(demo.X + 25, demo.Y + (demo.Height - 68) * 0.5f + 43, 331, 22),
            app->ui.f11, C_INK_SOFT, UI_ALIGN_LEFT);
    if (demo.Width >= 722)
        draw_demo_flow(app, g, sample.X - 172, sample.Y + 21);
    draw_button(app, g, sample, L"体验示例", ICON_TREE, BTN_SECONDARY, 1, HIT_SAMPLE);
    ui_line(g, demo.X + 23, demo.Y + demo.Height - 2.0f,
            demo.X + demo.Width * 0.27f, demo.Y + demo.Height - 2.0f,
            with_alpha(C_PRIMARY, 134), 1.0f);
    draw_task_card(app, g, ui_rect(area.X, y, card_w, card_h), 0);
    draw_task_card(app, g, ui_rect(area.X + card_w + gap, y, card_w, card_h), 1);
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
        ARGB color = i == 0 ? C_FAINT
                            : (i == 1 ? C_PRIMARY : C_CYAN);
        y = row_start + (float)i * row_h;
        ui_text(&app->ui, g, labels[i],
                ui_rect(r.X, y - 1.0f, compact ? 80.0f : 96.0f, 16.0f),
                label_font, C_MUTED, UI_ALIGN_LEFT);
        ui_fill_round(g, ui_rect(bar_x, y + 4.0f, bar_w, 7.0f), 3.5f,
                      C_BORDER_SOFT);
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
        if (avg < 7.995)
            swprintf(foot, 96, L"平均每字节比固定 8 bit 少用 %.2f bit", 8.0 - avg);
        else
            wcscpy(foot, L"平均码长接近固定的 8 bit。");
        ui_text(&app->ui, g, foot,
                ui_rect(r.X, r.Y + r.Height - 18.0f, r.Width, 16.0f),
                app->ui.f9b, avg < 7.995 ? C_GREEN : C_MUTED, UI_ALIGN_LEFT);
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

    ui_text(&app->ui, g, L"压缩概览",
            ui_rect(left.X + 20.0f, left.Y + 17.0f, 200.0f, 24.0f),
            app->ui.f17b, C_INK, UI_ALIGN_LEFT);
    draw_pill(&app->ui, g,
              ui_rect(left.X + left.Width - 102.0f, left.Y + 18.0f, 82.0f, 22.0f),
              L"无损压缩", app->ui.f9b, C_GREEN_SOFT, C_GREEN);

    if (app->original_size > 0)
        saved = 1.0 - (double)app->archive_size / (double)app->original_size;
    else
        saved = 0.0;
    ratio = app->archive_size > 0
                ? (double)app->original_size / (double)app->archive_size
                : 0.0;
    efficiency = (double)app->tree.efficiency;

    donut_size = ui_clamp(ch * 0.34f, 108.0f, 146.0f);
    donut_y = left.Y + 66.0f;
    donut = ui_rect(left.X + 26.0f, donut_y, donut_size, donut_size);
    ui_donut(g, donut, 12.0f, (float)(fabs(saved) * (double)app->donut_t),
             C_BORDER_SOFT, saved < 0 ? C_AMBER : C_CYAN,
             saved < 0 ? C_RED : C_PRIMARY);
    if (app->original_size == 0)
        wcscpy(value, L"—");
    else
        swprintf(value, 64, L"%.1f%%", fabs(saved) * 100.0);
    ui_text(&app->ui, g, value,
            ui_rect(donut.X, donut.Y + donut.Height * 0.5f - 24.0f,
                    donut.Width, 32.0f),
            app->ui.f24b, saved < 0 ? C_AMBER : C_INK, UI_ALIGN_CENTER);
    ui_text(&app->ui, g, app->original_size == 0 ? L"空文件" :
            (saved < 0 ? L"空间增加" : L"空间节省"),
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
                (app->is_archive || app->archive) ? L"归档大小" : L"预计归档", packed, C_PRIMARY);
    swprintf(value, 64, ratio > 0 ? L"%.2f×" : L"—", ratio);
    draw_metric(app, g, ui_rect(metrics_x, left.Y + 134.0f, metrics_w * 0.5f, 46.0f),
                L"压缩比", value, C_INK);
    swprintf(value, 64, L"%.1f%%", efficiency * 100.0);
    draw_metric(app, g,
                ui_rect(metrics_x + metrics_w * 0.5f, left.Y + 134.0f,
                        metrics_w * 0.5f, 46.0f),
                L"编码效率", value, C_GREEN);

    insight = ui_rect(left.X + 18.0f, left.Y + left.Height - 82.0f,
                      left.Width - 36.0f, 64.0f);
    draw_length_compare(app, g,
                        ui_rect(left.X + 20.0f,
                                donut.Y + donut.Height + 22.0f,
                                left.Width - 40.0f,
                                insight.Y - 14.0f -
                                (donut.Y + donut.Height + 22.0f)));
    ui_fill_round(g, insight, 12.0f, C_RECESSED);
    ui_stroke_round(g, insight, 12.0f, C_BORDER_SOFT, 1.0f);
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
    } else if (saved < 0.0) {
        swprintf(line1, 256, L"计入文件头后，归档比原文件大 %.1f%%。", -saved * 100.0);
    } else {
        wcscpy(line1, L"原文件与归档的大小相同。");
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
            app->ui.f10b, C_INK_SOFT, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, line2,
            ui_rect(insight.X + 44.0f, insight.Y + 33.0f,
                    insight.Width - 58.0f, 16.0f),
            app->ui.f9b, C_MUTED, UI_ALIGN_LEFT);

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
                    i == 3 ? C_GREEN : C_INK_SOFT,
                    UI_ALIGN_RIGHT);
        }
        if (analysis_h > 205.0f) {
            ui_line(g, analysis.X + 16.0f, analysis.Y + analysis_h - 22.0f,
                    analysis.X + analysis.Width - 16.0f,
                    analysis.Y + analysis_h - 22.0f,
                    C_BORDER_SOFT, 1.0f);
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
        float row_h = ui_clamp((freq.Height - 66.0f) / 5.0f, 21.0f, 38.0f);
        uint64_t max_freq = 0;
        max_rows = (int)((freq.Height - 51.0f) / row_h);
        if (max_rows < 0) max_rows = 0;
        if (max_rows > 5) max_rows = 5;
        topn = app->table_count < max_rows ? app->table_count : max_rows;
        swprintf(top_text, 32, L"TOP %d", topn);
        if (topn > 0)
            draw_pill(&app->ui, g,
                  ui_rect(freq.X + freq.Width - 64.0f, freq.Y + 15.0f, 48.0f,
                          20.0f),
                  top_text, app->ui.f9b, C_ELEVATED, C_MUTED);
        if (app->table_count > 0)
            max_freq = app->tree.freq[app->table_order[0]];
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
            ui_fill_round(g, chip, 5.0f, C_ELEVATED);
            ui_text(&app->ui, g, byte_label, chip, app->ui.mono10,
                    C_INK_SOFT, UI_ALIGN_CENTER);
            if (bar_end > bar_x + 20.0f) {
                ui_bar(g, ui_rect(bar_x, ry + 6.0f, bar_end - bar_x, 6.0f),
                       max_freq ? (float)((double)f / (double)max_freq) : 0.0f,
                       C_BORDER_SOFT,
                       with_alpha(C_PRIMARY, 238 - i * 12));
            }
            ui_text(&app->ui, g, count_text,
                    ui_rect(freq.X, ry, freq.Width - 16.0f, 18.0f),
                    app->ui.f9b, C_MUTED, UI_ALIGN_RIGHT);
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
    app->r_tree_canvas = ui_rect(0, 0, 0, 0);
    if (app->about) {
        draw_about_page(app, g);
        if (app->toast_on && app->modal == 0)
            draw_toast(app, g);
        return;
    }

    if (app->tree_presentation && app->tab == 1 && app->tree_valid) {
        GdipGraphicsClear(g, C_BG);
        app_tree_draw(app, g, ui_rect(10, 10, (float)app->width - 20,
                                     (float)app->height - 20));
    } else {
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
    if (app->tree_dragging == 2)
        return 32646; /* SIZEALL */
    if (app->tab == 1 && app->tree_node_count > 0 &&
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

static void draw_tree_tab(App *app, GpGraphics *g, const Layout *l)
{
    app->r_content = ui_rect(l->content_x, l->content_y, l->content_w,
                             l->content_bottom - l->content_y);
    app_tree_draw(app, g, app->r_content);
}

/* ------------------------------------------------------------------------- */
/* Table view                                                                */
/* ------------------------------------------------------------------------- */

/* Separate long codes into four-bit groups, with the same colors as the tree. */
static void draw_code_bits(UiTheme *t, GpGraphics *g, const wchar_t *code,
                           RectF area)
{
    const float digit = 9.0f;
    float x = area.X;
    int len = (int)wcslen(code);
    int i = 0;
    while (i < len) {
        int count = len - i < 4 ? len - i : 4;
        float group_w = 7 + digit * count;
        if (x + group_w + (i + count < len ? 13 : 0) >= area.X + area.Width)
            break;
        ui_fill_round(g, ui_rect(x, area.Y + (area.Height - 22) * 0.5f, group_w, 22),
                      4, C_ELEVATED);
        for (int bit = 0; bit < count; ++bit) {
            wchar_t ch[2] = {code[i + bit], 0};
            ui_text(t, g, ch,
                    ui_rect(x + 3 + digit * bit, area.Y, digit, area.Height),
                    t->mono11, ch[0] == L'1' ? C_VIOLET : C_PRIMARY, UI_ALIGN_CENTER);
        }
        i += count;
        x += group_w + 4;
    }
    if (i < len)
        ui_text(t, g, L"…", ui_rect(x, area.Y, 12, area.Height), t->mono11,
                C_FAINT, UI_ALIGN_LEFT);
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
    ui_fill_round(g, header, 8.0f, C_ELEVATED);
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
                    app->ui.f9b, C_MUTED, align);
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
                          C_RECESSED);
        if (app->mouse_y >= ry && app->mouse_y < ry + 34.0f &&
            app->mouse_x >= body.X && app->mouse_x < body.X + body.Width)
            ui_fill_round(g, ui_rect(body.X, ry, body.Width, 34.0f), 0.0f,
                          with_alpha(C_HOVER, 220));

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
        app_code_text(hc->code, hc->length, code, 80);

        ui_fill_round(g, ui_rect(xs[0], ry + 7.0f, 40.0f, 20.0f), 5.0f,
                      C_ELEVATED);
        ui_text(&app->ui, g, byte_label,
                ui_rect(xs[0], ry + 7.0f, 40.0f, 20.0f), app->ui.mono10,
                C_INK_SOFT, UI_ALIGN_CENTER);
        ui_text(&app->ui, g, char_label,
                ui_rect(xs[1], ry, 72.0f, 34.0f), app->ui.f11,
                C_INK_SOFT, UI_ALIGN_LEFT);
        ui_text(&app->ui, g, freq_text,
                ui_rect(xs[2], ry, c_freq - 12.0f, 34.0f), app->ui.f11,
                C_INK_SOFT, UI_ALIGN_RIGHT);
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
                    C_MUTED, UI_ALIGN_RIGHT);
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
        ui_fill_round(g, track, 1.5f, C_BORDER_SOFT);
        ui_fill_round(g, ui_rect(track.X, thumb_y, track.Width, thumb_h), 1.5f,
                      C_FAINT);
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
    ui_fill_round(g, r, 13.5f, C_ELEVATED);
    ui_stroke_round(g, r, 13.5f, C_BORDER_SOFT, 1.0f);
    ui_text(&app->ui, g, text, r, app->ui.f10b, C_MUTED,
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
    static const UiIcon icons[] = {ICON_INFO, ICON_COMPRESS, ICON_TREE, ICON_SHIELD};
    ui_card(g, r, 16.0f);
    ui_icon(&app->ui, g, icons[number - 1], ui_rect(r.X + 23, r.Y + 19, 21, 21),
            C_PRIMARY, 1.6f);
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

    /* 品牌树与同心环，用三维视图的配色。 */
    ui_fill_gradient(g, ui_rect(0, 0, w, hero_h), 0, C_NAVY_TOP,
                     C_NAVY_BOTTOM, 0);
    ui_circle_stroke(g, w * 0.83f, hero_h * 0.4f, 196.0f,
                     with_alpha(C_PRIMARY, 46), 1.0f);
    ui_circle_stroke(g, w * 0.83f, hero_h * 0.4f, 144.0f,
                     with_alpha(C_VIOLET, 36), 1.0f);
    ui_circle(g, w * 0.83f, hero_h * 0.4f, 88.0f, with_alpha(C_PRIMARY, 14));
    ui_icon(&app->ui, g, ICON_TREE,
            ui_rect(w * 0.83f - 56.0f, hero_h * 0.4f - 56.0f, 112.0f, 112.0f),
            with_alpha(C_PRIMARY, 96), 1.5f);

    back = ui_rect(28.0f, 22.0f, 156.0f, 36.0f);
    ui_fill_round(g, back, 9.0f, with_alpha(C_ELEVATED, 210));
    ui_stroke_round(g, back, 9.0f, C_BORDER, 1.0f);
    ui_text(&app->ui, g, L"←  返回工作台", back, app->ui.f10b,
            C_INK_SOFT, UI_ALIGN_CENTER);
    app_hit_add(app, HIT_ABOUT_CLOSE, back);

    ui_text(&app->ui, g, L"软件课程设计",
            ui_rect(margin, 72.0f, 460.0f, 18.0f), app->ui.f10b,
            C_PRIMARY, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"关于 Huffman Studio",
            ui_rect(margin, 94.0f, w - margin * 2.0f, 52.0f),
            app->ui.f30b, C_INK, UI_ALIGN_LEFT);
    ui_text_wrap(&app->ui, g,
                 L"Huffman Studio 是一个本地优先的无损压缩工作台。"
                 L"它把哈夫曼树、规范码、位流和校验值放进同一个界面，"
                 L"让“为什么能压小”和“为什么能还原”都看得见。",
                 ui_rect(margin, 154.0f, ui_min(720.0f, w - margin * 2.0f), 64.0f),
                 app->ui.f13, C_MUTED, 0);

    /* 两枚胶囊：版本号 + 课程/班级署名（HUST光电2607班）。 */
    {
        const wchar_t *ver = L"v2.1 正式版";
        const wchar_t *team = L"HUST光电2607班";
        float vx = margin, vy = 228.0f;
        float vw = ui_text_width(&app->ui, g, ver, app->ui.f10b) + 26.0f;
        float tw = ui_text_width(&app->ui, g, team, app->ui.f10b) + 26.0f;
        ui_fill_round(g, ui_rect(vx, vy, vw, 28.0f), 14.0f, C_PRIMARY);
        ui_text(&app->ui, g, ver, ui_rect(vx, vy, vw, 28.0f), app->ui.f10b,
                C_ON_ACCENT, UI_ALIGN_CENTER);
        vx += vw + 10.0f;
        ui_fill_round(g, ui_rect(vx, vy, tw, 28.0f), 14.0f,
                      with_alpha(C_ELEVATED, 190));
        ui_stroke_round(g, ui_rect(vx, vy, tw, 28.0f), 14.0f,
                        C_BORDER, 1.0f);
        ui_text(&app->ui, g, team, ui_rect(vx, vy, tw, 28.0f), app->ui.f10b,
                C_INK_SOFT, UI_ALIGN_CENTER);
    }

    ui_text(&app->ui, g, L"C11  ·  WIN32  ·  GDI+",
            ui_rect(w - margin - 260.0f, 210.0f, 260.0f, 18.0f),
            app->ui.mono10, C_MUTED, UI_ALIGN_RIGHT);
    ui_text(&app->ui, g, L"LOCAL / LOSSLESS / SINGLE EXE",
            ui_rect(w - margin - 330.0f, 232.0f, 330.0f, 18.0f),
            app->ui.mono10, C_FAINT, UI_ALIGN_RIGHT);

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
                        L"构建带权路径最短的二叉树，生成规范码并写入位流，"
                        L"结果可逐字节验证。打开文件即可看到压缩率、熵和树的形状。"
                        L"本项目是 HUST光电2607班 的课程设计作品。",
                        chips1, 3);
        draw_about_card(app, g,
                        ui_rect(margin + card_w + gap, top, card_w, card_h), 2,
                        L"核心能力",
                        L"压缩任意文件为 .huf；解压前校验魔数、版本、Kraft 关系、"
                        L"补位与 CRC32。可在三维树上查看并复制规范码，也可以对照"
                        L"编码表和压缩概览。",
                        chips2, 3);
        draw_about_card(app, g,
                        ui_rect(margin, top + card_h + gap, card_w, card_h), 3,
                        L"技术实现",
                        L"C11 + Win32/GDI+ 原生绘制，不依赖 EasyX、Qt 或 .NET。"
                        L"归档每个符号保存字节值和码长，解码端据此还原规范码；核心层可在"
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
             L"Huffman Studio 2.1  ·  HUST光电2607班  ·  C11 / Win32 / GDI+");
    ui_text(&app->ui, g, foot,
            ui_rect(margin, h - 36.0f, w - margin * 2.0f - 280.0f, 18.0f),
            app->ui.f9b, C_MUTED, UI_ALIGN_LEFT);
    ui_text(&app->ui, g, L"所有处理，完全在这台电脑上完成。",
            ui_rect(margin, h - 36.0f, w - margin * 2.0f, 18.0f),
            app->ui.f9b, C_GREEN, UI_ALIGN_RIGHT);
}

/* ------------------------------------------------------------------------- */
/* Modal                                                                     */
/* ------------------------------------------------------------------------- */

/* 讲解层里的一张小卡：编号 + 标题 + 正文。 */
static void draw_principle_card(App *app, GpGraphics *g, RectF r, int number,
                                const wchar_t *title, const wchar_t *body)
{
    wchar_t num[8];
    ui_fill_round(g, r, 12.0f, C_RECESSED);
    ui_stroke_round(g, r, 12.0f, C_BORDER_SOFT, 1.0f);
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
                  with_alpha(C_BG, (int)(100 * t)));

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
    ui_stroke_round(g, card, 18.0f, C_BORDER, 1.0f);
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
        ui_fill_round(g, formula, 12.0f, C_PRIMARY_SOFT);
        ui_stroke_round(g, formula, 12.0f, C_BORDER, 1.0f);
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
        ui_fill_gradient(g, logo, 16.0f, C_PRIMARY_3,
                         C_PRIMARY, 1);
        ui_icon(&app->ui, g, ICON_TREE,
                ui_rect(logo.X + 14.0f, logo.Y + 14.0f, 28.0f, 28.0f),
                C_ON_ACCENT, 1.7f);
        ui_text(&app->ui, g, L"Huffman Studio",
                ui_rect(card.X, card.Y + 98.0f, w, 28.0f), app->ui.f20b, C_INK,
                UI_ALIGN_CENTER);
        draw_pill(&app->ui, g,
                  ui_rect(card.X + w * 0.5f - 54.0f, card.Y + 130.0f, 108.0f,
                          22.0f),
                  L"v2.1 正式版", app->ui.f9b, C_PRIMARY_SOFT, C_PRIMARY);
        ui_text_wrap(&app->ui, g,
                     L"用 C 语言实现的哈夫曼编码器。原生 Win32 + GDI+ 界面，"
                     L"包含树形可视化、编码表、CRC32 完整性校验和压缩效果分析。",
                     ui_rect(card.X + 44.0f, card.Y + 166.0f, w - 88.0f, 58.0f),
                     app->ui.f10, C_MUTED, 1);
        ui_text(&app->ui, g, L"“每一个 bit，都有它的理由。”",
                ui_rect(card.X, card.Y + 235.0f, w, 20.0f), app->ui.f10b,
                C_PRIMARY, UI_ALIGN_CENTER);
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
                      10.0f, C_RECESSED);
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
                app->ui.f10b, C_GREEN, UI_ALIGN_LEFT);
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
                          with_alpha(C_BORDER, 200));
            if (frac > 0.0f)
                ui_fill_round(g, ui_rect(bar_x, bar_y, 220.0f * frac, 4.0f),
                              2.0f, with_alpha(C_PRIMARY, 210));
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
    ui_fill_round(g, r, 12.0f, with_alpha(C_ELEVATED, (int)(250 * alpha)));
    ui_stroke_round(g, r, 12.0f, with_alpha(C_BORDER, (int)(245 * alpha)),
                    1.0f);
    ui_circle(g, r.X + 24.0f, r.Y + 22.0f, 11.0f,
              app->toast_error ? with_alpha(C_RED, (int)(45 * alpha))
                               : with_alpha(C_GREEN, (int)(45 * alpha)));
    ui_icon(&app->ui, g, icon,
            ui_rect(r.X + 17.0f, r.Y + 15.0f, 14.0f, 14.0f),
            app->toast_error ? C_RED : C_GREEN, 1.5f);
    ui_text(&app->ui, g, app->toast_text,
            ui_rect(r.X + 44.0f, r.Y, w - 58.0f, h), app->ui.f11,
            with_alpha(C_INK, (int)(250 * alpha)), UI_ALIGN_LEFT);
}
