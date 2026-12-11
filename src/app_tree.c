/* 规范编码树与原生透视渲染。坐标、相机和深度排序都在三维空间中计算。 */
#include "app_internal.h"
#include "ui_palette.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CAMERA_DISTANCE 1135.0f
#define FLOOR_Y (-234.0f)
#define ROOT_Y (-169.0f)
#define TAU 6.28318530718f
#define ROOT_LIGHT UI_RGB(255, 221, 154)
#define MAP_TEXT C_INK
#define MAP_MUTED C_MUTED
#define MAP_RULE C_BORDER_SOFT
#define MAP_PANEL C_SURFACE

typedef struct {
    float cosine_yaw, sine_yaw, cosine_pitch, sine_pitch;
    float x, y, scale;
} TreeCamera;

typedef struct {
    PointF point;
    float depth;
} Projection;

typedef struct {
    int id;
    int edge;
    float depth;
} SceneItem;

static ARGB branch_color(int bit, int alpha)
{
    ARGB color = bit ? C_VIOLET : C_PRIMARY;
    return (color & 0x00ffffffu) | ((ARGB)alpha << 24);
}

void app_tree_reset_camera(App *app)
{
    app->tree_yaw = app->tree_yaw_target = 1.955f;
    app->tree_pitch = app->tree_pitch_target = 0.29f;
    app->tree_pan_target_x = app->tree_pan_target_y = 0.0f;
    app->tree_preview = -1;
    app->tree_preview_strength = 0.0f;
    app->tree_fit = 1;
    app->tree_orbit = 0;
    app->tree_hover = -1;
}

static int append_node(App *app, int parent, int bit)
{
    int index = app->tree_node_count++;
    TreeViewNode *node = &app->tree_nodes[index];
    node->parent = parent;
    node->child[0] = node->child[1] = -1;
    node->symbol = -1;
    node->bit = bit;
    node->depth = parent < 0 ? 0 : app->tree_nodes[parent].depth + 1;
    node->label = ui_rect(0, 0, 0, 0);
    return index;
}

static int count_leaves(const App *app, int index, int counts[])
{
    const TreeViewNode *n = &app->tree_nodes[index];
    int count = n->symbol >= 0;
    for (int bit = 0; bit < 2; ++bit)
        if (n->child[bit] >= 0)
            count += count_leaves(app, n->child[bit], counts);
    counts[index] = count;
    return count;
}

/* A subtree stays in one angular sector. Its nodes rise with code length
 * and spread outward as they climb. Leaf radii are staggered, so a layer
 * with many equal-length codes still reads as a volume during rotation. */
static void place_node(App *app, int index, const int counts[], float start, float end)
{
    TreeViewNode *n = &app->tree_nodes[index];
    int left = n->child[0], right = n->child[1];
    float t = (float)n->depth / (float)app->tree.max_depth;
    float angle = (start + end) * 0.5f + t * 0.51f;
    float radius = 365.0f * powf(t, 0.91f);
    float height = ROOT_Y + 372.0f * powf(t, 0.81f);

    if (n->symbol >= 0) {
        unsigned tier = ((unsigned)n->symbol * 37u + (unsigned)n->depth * 19u) % 11u;
        float layer_room = height - app->tree_nodes[n->parent].position.y;
        radius = (109.0f + 282.0f * powf(t, 0.78f)) * (0.73f + 0.027f * tier);
        height += (5.0f - (float)tier) * ui_min(3.8f, 0.08f * layer_room);
    }
    n->position = (TreePoint3){cosf(angle) * radius, height,
                               sinf(angle) * radius * 0.78f};
    if (left >= 0 && right >= 0) {
        float proportion = (float)counts[left] / counts[index];
        if (n->depth < 2) {
            float a = sqrtf((float)counts[left]), b = sqrtf((float)counts[right]);
            proportion = a / (a + b);
        }
        float split = start + (end - start) * proportion;
        place_node(app, left, counts, start, split);
        place_node(app, right, counts, split, end);
    } else if (left >= 0) {
        place_node(app, left, counts, start, end);
    } else if (right >= 0) {
        place_node(app, right, counts, start, end);
    }
}

void app_tree_layout_build(App *app)
{
    int counts[APP_TREE_MAX_NODES];
    app->tree_node_count = 0;
    app_tree_reset_camera(app);
    if (app->tree.used_count == 0)
        return;

    append_node(app, -1, 0);
    for (int sym = 0; sym < HUF_MAX_SYMBOLS; ++sym) {
        const HufCode *code = &app->tree.codes[sym];
        int index = 0;
        if (code->length == 0)
            continue;
        for (int digit = code->length - 1; digit >= 0; --digit) {
            int bit = (int)((code->code >> digit) & 1u);
            int *child = &app->tree_nodes[index].child[bit];
            if (*child < 0) {
                if (app->tree_node_count >= APP_TREE_MAX_NODES) {
                    app->tree_node_count = 0;
                    return;
                }
                *child = append_node(app, index, bit);
            }
            index = *child;
        }
        app->tree_nodes[index].symbol = sym;
    }
    count_leaves(app, 0, counts);
    place_node(app, 0, counts, -0.35f, TAU - 0.35f);
    if (app->tree.used_count == 1)
        app->tree_nodes[1].position = (TreePoint3){92.0f, 135.0f, -21.0f};
}

int app_tree_find(const App *app, int symbol)
{
    for (int i = 1; i < app->tree_node_count; ++i)
        if (app->tree_nodes[i].symbol == symbol)
            return i;
    return -1;
}

static TreeCamera camera_for(const App *app)
{
    RectF r = app->r_tree_canvas;
    TreeCamera camera = {
        cosf(app->tree_yaw), sinf(app->tree_yaw),
        cosf(app->tree_pitch), sinf(app->tree_pitch),
        r.X + r.Width * 0.5f + app->tree_pan_x,
        r.Y + r.Height * APP_TREE_CENTER_Y + app->tree_pan_y, app->tree_scale
    };
    return camera;
}

static Projection project(TreeCamera c, TreePoint3 point)
{
    float x = c.cosine_yaw * point.x - c.sine_yaw * point.z;
    float z = c.sine_yaw * point.x + c.cosine_yaw * point.z;
    float y = c.cosine_pitch * point.y - c.sine_pitch * z;
    float depth = c.sine_pitch * point.y + c.cosine_pitch * z;
    float perspective = CAMERA_DISTANCE / (CAMERA_DISTANCE - depth);
    Projection p = {{c.x + c.scale * x * perspective,
                     c.y - c.scale * y * perspective}, depth};
    return p;
}

int app_tree_pick(const App *app, float x, float y)
{
    int nearest = -1, tagged = -1;
    float best = 13.0f * 13.0f, tag_depth = -10000.0f;
    if (!ui_contains(app->r_tree_canvas, x, y))
        return -1;
    for (int i = 1; i < app->tree_node_count; ++i) {
        const TreeViewNode *node = &app->tree_nodes[i];
        float dx = node->projected.X - x, dy = node->projected.Y - y;
        float dist = dx * dx + dy * dy;
        if (node->symbol < 0 ||
            !ui_contains(app->r_tree_canvas, node->projected.X, node->projected.Y))
            continue;
        if (ui_contains(node->label, x, y) && node->camera_depth > tag_depth) {
            tagged = i;
            tag_depth = node->camera_depth;
        }
        if (dist < best || (nearest >= 0 && dist < best + 2.0f &&
                             node->camera_depth > app->tree_nodes[nearest].camera_depth)) {
            best = dist;
            nearest = i;
        }
    }
    return tagged >= 0 ? tagged : nearest;
}

static void label(App *app, GpGraphics *g, const wchar_t *text, float x, float y,
                  float width, float height, GpFont *font, ARGB color)
{
    ui_text(&app->ui, g, text, ui_rect(x, y, width, height),
            font, color, UI_ALIGN_LEFT);
}

static void scene_line(GpGraphics *g, GpPen *pen, PointF a, PointF b)
{
    GdipDrawLine(g, pen, a.X, a.Y, b.X, b.Y);
}

static void world_line(GpGraphics *g, GpPen *pen, TreeCamera camera,
                       TreePoint3 a, TreePoint3 b)
{
    scene_line(g, pen, project(camera, a).point, project(camera, b).point);
}

static void ring_points(TreeCamera camera, PointF points[49], float radius, float height)
{
    for (int i = 0; i <= 48; ++i) {
        float angle = i * (TAU / 48.0f);
        points[i] = project(camera, (TreePoint3){radius * cosf(angle), height,
                                                 radius * sinf(angle)}).point;
    }
}

/* The base is smaller than the crown. All rings lie in world space. */
static void draw_floor(GpGraphics *g, GpPen *pen, GpSolidFill *brush, TreeCamera camera)
{
    PointF rim[49], raised[49], inner[49];
    if (!pen)
        return;
    ring_points(camera, rim, 166.0f, FLOOR_Y);
    ring_points(camera, raised, 166.0f, FLOOR_Y + 7.0f);
    if (brush) {
        GdipSetSolidFillColor(brush, ui_rgba(28, 48, 57, 136));
        GdipFillPolygon(g, (GpBrush *)brush, raised, 48, FillModeAlternate);
    }

    GdipSetPenWidth(pen, 1.0f);
    GdipSetPenColor(pen, ui_rgba(130, 178, 183, 48));
    GdipDrawLines(g, pen, rim, 49);
    GdipSetPenColor(pen, ui_rgba(123, 205, 210, 110));
    GdipDrawLines(g, pen, raised, 49);
    GdipSetPenColor(pen, ui_rgba(137, 185, 178, 61));
    ring_points(camera, inner, 133.0f, FLOOR_Y + 7.0f);
    GdipDrawLines(g, pen, inner, 49);
    for (int i = 0; i < 48; i += 2)
        scene_line(g, pen, (i % 8 == 0) ? rim[i] :
                   (PointF){inner[i].X + (raised[i].X - inner[i].X) * 0.72f,
                            inner[i].Y + (raised[i].Y - inner[i].Y) * 0.72f}, raised[i]);

    ring_points(camera, inner, 66.0f, FLOOR_Y + 8.0f);
    GdipSetPenColor(pen, ui_rgba(234, 197, 124, 92));
    GdipDrawLines(g, pen, inner, 49);
    ring_points(camera, inner, 25.0f, FLOOR_Y + 8.0f);
    GdipSetPenColor(pen, ui_rgba(255, 221, 154, 131));
    GdipDrawLines(g, pen, inner, 49);
    GdipSetPenColor(pen, ui_rgba(247, 211, 143, 60));
    world_line(g, pen, camera, (TreePoint3){0.0f,FLOOR_Y + 7.0f,0.0f},
               (TreePoint3){0.0f,ROOT_Y,0.0f});
}

static int far_first(const void *a, const void *b)
{
    float da = ((const SceneItem *)a)->depth;
    float db = ((const SceneItem *)b)->depth;
    return (da > db) - (da < db);
}

static void branch_controls(TreePoint3 a, TreePoint3 b, TreePoint3 *c, TreePoint3 *d)
{
    float dy = b.y - a.y;
    *c = (TreePoint3){a.x + (b.x - a.x) * 0.13f, a.y + dy * 0.48f,
                      a.z + (b.z - a.z) * 0.13f};
    *d = (TreePoint3){b.x - (b.x - a.x) * 0.34f, b.y - dy * 0.09f,
                      b.z - (b.z - a.z) * 0.34f};
}

static void draw_branch(GpGraphics *g, GpPen *pen, TreeCamera camera,
                        const TreeViewNode *parent, const TreeViewNode *child,
                        float boost, float dim)
{
    TreePoint3 a, b;
    PointF start = parent->projected, end = child->projected, c, d;
    float depth = (parent->camera_depth + child->camera_depth) * 0.5f;
    float proximity = ui_clamp((depth + 330.0f) / 660.0f, 0.0f, 1.0f);
    float width = 0.82f + 0.57f * proximity + boost * 1.65f +
                  (child->depth <= 2 ? (3 - child->depth) * 0.72f : 0.0f);
    float base = (105.0f + 108.0f * proximity) * (1.0f - dim);
    int alpha = (int)(base + (255.0f - base) * boost);
    if (!pen)
        return;

    branch_controls(parent->position, child->position, &a, &b);
    c = project(camera, a).point;
    d = project(camera, b).point;
    if (boost > 0.08f || child->depth <= 2) {
        GdipSetPenColor(pen, branch_color(child->bit, (int)(23 * (1.0f - dim) + 30 * boost)));
        GdipSetPenWidth(pen, width + 4.3f);
        GdipDrawBezier(g, pen, start.X, start.Y, c.X, c.Y, d.X, d.Y, end.X, end.Y);
    }
    GdipSetPenColor(pen, branch_color(child->bit, alpha));
    GdipSetPenWidth(pen, width);
    GdipDrawBezier(g, pen, start.X, start.Y, c.X, c.Y, d.X, d.Y, end.X, end.Y);
}

static void orb(GpGraphics *g, GpSolidFill *brush, PointF p, float r, ARGB color)
{
    if (brush) {
        GdipSetSolidFillColor(brush, color);
        GdipFillEllipse(g, (GpBrush *)brush, p.X - r, p.Y - r, r * 2, r * 2);
    }
}

static void draw_node(App *app, GpGraphics *g, GpSolidFill *brush,
                      const TreeViewNode *n, int index, float boost, float dim)
{
    PointF p = n->projected;
    float proximity = ui_clamp((n->camera_depth + 320.0f) / 650.0f, 0, 1);
    int leaf = n->symbol >= 0;
    float radius = leaf ? 2.1f + proximity * 1.9f + 2.1f * boost
                        : 1.45f + proximity * 0.65f + 0.8f * boost;
    int alpha = (int)(230.0f * (1.0f - dim) + 25.0f * boost);
    if (!ui_contains(app->r_tree_canvas, p.X, p.Y))
        return;
    if (index == 0) {
        orb(g, brush, p, 27.0f, ui_rgba(255, 190, 95, 11));
        orb(g, brush, p, 18.0f, ui_rgba(255, 201, 117, 20));
        ui_circle_stroke(g, p.X, p.Y, 12.0f, ui_rgba(255, 221, 154, 160), 0.95f);
        orb(g, brush, p, 7.2f, UI_RGB(210, 155, 87));
        orb(g, brush, p, 5.0f, ROOT_LIGHT);
        orb(g, brush, (PointF){p.X - 1.0f,p.Y - 1.5f}, 2.6f, UI_RGB(255, 247, 216));
        return;
    }
    if (leaf && (boost > 0.04f || (dim < 0.2f && proximity > 0.55f)))
        orb(g, brush, p, radius + 2.6f + 3.1f * boost,
            branch_color(n->bit, (int)(18.0f * (1 - dim) + 46 * boost)));
    orb(g, brush, p, radius, branch_color(n->bit, alpha));
    if (leaf && dim < 0.35f && radius >= 2.5f)
        orb(g, brush, (PointF){p.X - radius * 0.22f, p.Y - radius * 0.23f},
            radius * 0.36f, ui_rgba(242, 250, 254, (int)(168 * (1.0f - dim))));
}

static void draw_labels(App *app, GpGraphics *g, int focus)
{
    RectF view = app->r_tree_canvas;
    PointF root = app->tree_nodes[0].projected;
    RectF root_label = ui_rect(root.X + 23, root.Y - 19, 48, 18);
    if (ui_contains(view, root.X, root.Y) &&
        ui_contains(view, root_label.X + root_label.Width, root_label.Y)) {
        ui_line(g, root.X + 10, root.Y - 5, root.X + 21, root.Y - 10,
                ui_rgba(255, 221, 154, 157), 0.9f);
        label(app, g, L"根节点", root_label.X, root_label.Y, root_label.Width,
              root_label.Height, app->ui.f10b, ROOT_LIGHT);
    }
    if (focus >= 0) {
        TreeViewNode *node = &app->tree_nodes[focus];
        float x = node->projected.X, y = node->projected.Y;
        wchar_t ch[16];
        RectF tag;
        float width;
        app_byte_short((unsigned char)node->symbol, ch, 16);
        width = 18.0f + 7.0f * wcslen(ch);
        tag = ui_rect(x + 11, y + 8, width, 20);
        if (!ui_contains(view, tag.X + tag.Width, tag.Y))
            tag.X = x - width - 11;
        if (ui_contains(view, tag.X, tag.Y) &&
            ui_contains(view, tag.X + tag.Width, tag.Y + tag.Height)) {
            node->label = tag;
            ui_fill_round(g, tag, 5.0f, UI_RGB(15, 25, 37));
            ui_stroke_round(g, tag, 5.0f, branch_color(node->bit, 171), 0.9f);
            ui_text(&app->ui, g, ch, tag, app->ui.mono10, MAP_TEXT, UI_ALIGN_CENTER);
        }
    }
}

static void draw_map(App *app, GpGraphics *g, int focus, float strength, int pinned)
{
    unsigned char path[APP_TREE_MAX_NODES] = {0};
    SceneItem draw[APP_TREE_MAX_NODES * 2];
    TreeCamera camera;
    RectF view = app->r_tree_canvas;
    int count = app->tree_node_count, items = 0;
    float dim = strength * (pinned ? 0.48f : 0.11f);
    float boost = strength * (pinned ? 1.0f : 0.48f);
    GpPen *pen = NULL;
    GpSolidFill *brush = NULL;

    if (app->tree_fit || app->tree_scale <= 0) {
        float scale = ui_min((view.Width - 30.0f) / 937.0f, (view.Height - 18.0f) / 537.0f);
        app->tree_scale = app->tree_fit_scale = ui_max(0.08f, scale);
        app->tree_pan_x = app->tree_pan_y = 0.0f;
        app->tree_pan_target_x = app->tree_pan_target_y = 0.0f;
        app->tree_fit = 0;
    }
    if (count == 0) {
        ui_text(&app->ui, g, L"空文件没有可编码的字节", view, app->ui.f17b,
                MAP_MUTED, UI_ALIGN_CENTER);
        return;
    }

    GdipSetClipRect(g, view.X, view.Y, view.Width, view.Height, CombineModeReplace);
    camera = camera_for(app);
    GdipCreatePen1(MAP_TEXT, 1.0f, UnitPixel, &pen);
    GdipCreateSolidFill(MAP_TEXT, &brush);
    draw_floor(g, pen, brush, camera);
    for (int i = focus; i >= 0; i = app->tree_nodes[i].parent)
        path[i] = 1;
    for (int i = 0; i < count; ++i) {
        TreeViewNode *n = &app->tree_nodes[i];
        Projection p = project(camera, n->position);
        n->projected = p.point;
        n->camera_depth = p.depth;
        n->label = ui_rect(0, 0, 0, 0);
        draw[items++] = (SceneItem){i, 0, p.depth};
        if (i > 0)
            draw[items++] = (SceneItem){i, 1, (p.depth +
                             app->tree_nodes[n->parent].camera_depth) * 0.5f};
    }
    qsort(draw, (size_t)items, sizeof(draw[0]), far_first);
    for (int j = 0; j < items; ++j) {
        int i = draw[j].id;
        const TreeViewNode *n = &app->tree_nodes[i];
        float emphasis = path[i] ? boost : 0.0f;
        float attenuation = path[i] ? 0.0f : dim;
        if (draw[j].edge)
            draw_branch(g, pen, camera, &app->tree_nodes[n->parent], n,
                        emphasis, attenuation);
        else
            draw_node(app, g, brush, n, i, i == focus ? boost : emphasis * 0.30f,
                      attenuation);
    }
    if (pinned && focus >= 0) {
        for (int i = focus; i > 0; i = app->tree_nodes[i].parent) {
            const TreeViewNode *n = &app->tree_nodes[i], *parent = &app->tree_nodes[n->parent];
            PointF a = parent->projected, b = n->projected;
            TreePoint3 c, d;
            PointF p;
            if (hypotf(b.X - a.X, b.Y - a.Y) < 24.0f)
                continue;
            branch_controls(parent->position, n->position, &c, &d);
            c = (TreePoint3){(parent->position.x + 3*c.x + 3*d.x + n->position.x) * 0.125f,
                            (parent->position.y + 3*c.y + 3*d.y + n->position.y) * 0.125f,
                            (parent->position.z + 3*c.z + 3*d.z + n->position.z) * 0.125f};
            p = project(camera, c).point;
            if (ui_contains(view, p.X, p.Y)) {
                RectF tile = ui_rect(p.X - 8, p.Y - 8, 16, 16);
                ui_fill_round(g, tile, 4.0f, UI_RGB(9, 16, 37));
                ui_stroke_round(g, tile, 4.0f, branch_color(n->bit, 134), 0.8f);
                ui_text(&app->ui, g, n->bit ? L"1" : L"0", tile, app->ui.mono10,
                        branch_color(n->bit, 255), UI_ALIGN_CENTER);
            }
        }
    }
    draw_labels(app, g, pinned ? focus : -1);
    if (pen) GdipDeletePen(pen);
    if (brush) GdipDeleteBrush((GpBrush *)brush);
    GdipResetClip(g);
}
static void draw_panel_button(App *app, GpGraphics *g, RectF rect,
                              const wchar_t *text, int hit)
{
    ui_fill_round(g, rect, 6.0f, app->hover == hit ?
                  UI_RGB(45, 67, 82) : UI_RGB(26, 41, 55));
    ui_text(&app->ui, g, text, rect, app->ui.f10b, MAP_TEXT, UI_ALIGN_CENTER);
    app_hit_add(app, hit, rect);
}

static ARGB opacity(ARGB color, float alpha)
{
    return (color & 0x00ffffffu) | ((ARGB)((float)(color >> 24) * alpha) << 24);
}

static void draw_detail(App *app, GpGraphics *g, RectF r, int index, float strength)
{
    const HufCode *code = &app->tree.codes[app->tree_nodes[index].symbol];
    float x = r.X + 11, y = r.Y + 8, w = r.Width - 22;
    wchar_t title[36], ch[16], bits[HUF_MAX_CODE_LEN + 1], freq[32], pct[24], stats[80];
    int pinned = app->tree_selected >= 0;
    app_byte_short(code->symbol, ch, 16);
    app_code_text(code->code, code->length, bits, HUF_MAX_CODE_LEN + 1);
    if (code->symbol >= 33 && code->symbol <= 126)
        swprintf(title, 36, L"0x%02X  /  %ls", (unsigned)code->symbol, ch);
    else if (code->symbol == 32)
        swprintf(title, 36, L"0x20  /  空格");
    else
        swprintf(title, 36, L"0x%02X", (unsigned)code->symbol);
    label(app, g, title, x, y, w - 25, 22, app->ui.f17b, opacity(MAP_TEXT, strength));
    if (pinned)
        draw_panel_button(app, g, ui_rect(x + w - 24, y, 24, 22), L"×", HIT_TREE_CLEAR);
    y += 29;
    if (code->length <= 12) {
        float pitch = ui_min(25.0f, w / code->length);
        for (int bit = 0; bit < code->length; ++bit) {
            int value = bits[bit] == L'1';
            wchar_t digit[2] = {bits[bit], 0};
            RectF tile = ui_rect(x + pitch * bit, y, pitch - 2.5f, 26);
            ui_fill_round(g, tile, 4.0f, branch_color(value, (int)(29 * strength)));
            ui_stroke_round(g, tile, 4.0f, branch_color(value, (int)(85 * strength)), 0.8f);
            ui_text(&app->ui, g, digit, tile, app->ui.mono11,
                    branch_color(value, (int)(255 * strength)), UI_ALIGN_CENTER);
        }
    } else {
        int columns = (int)(w / 7.0f);
        for (int first = 0; first < code->length; first += columns) {
            wchar_t line[HUF_MAX_CODE_LEN + 1];
            int count = code->length - first;
            if (count > columns)
                count = columns;
            wmemcpy(line, bits + first, (size_t)count);
            line[count] = 0;
            label(app, g, line, x, y + (first / columns) * 13.0f,
                  w, 13, app->ui.mono10, opacity(MAP_TEXT, strength));
        }
    }

    app_format_count(code->freq, freq, 32);
    app_format_pct((double)code->probability, pct, 24);
    swprintf(stats, 80, L"%u bit · %ls 次 · %ls", (unsigned)code->length, freq, pct);
    y = r.Y + r.Height - 27.0f;
    label(app, g, stats, x, y, w, 18, app->ui.f10, opacity(MAP_MUTED, strength));
}

static void draw_length_chart(App *app, GpGraphics *g, RectF area, int focus)
{
    int histogram[HUF_MAX_CODE_LEN] = {0};
    int max_depth = app->tree.max_depth;
    int group = (max_depth + 17) / 18;
    int bins, peak = 0, active = -1;
    float baseline = area.Y + area.Height - 19.0f;
    wchar_t depth[28];
    if (group <= 0)
        return;
    bins = (max_depth + group - 1) / group;
    if (focus >= 0)
        active = (app->tree_nodes[focus].depth - 1) / group;
    for (int i = 0; i < app->table_count; ++i) {
        int length = app->tree.codes[app->table_order[i]].length;
        int count = ++histogram[(length - 1) / group];
        if (count > peak)
            peak = count;
    }
    ui_line(g, area.X, area.Y, area.X + area.Width, area.Y, MAP_RULE, 1.0f);
    label(app, g, L"码长分布", area.X, area.Y + 9, area.Width, 18, app->ui.f11, MAP_MUTED);
    ui_line(g, area.X, baseline, area.X + area.Width, baseline, MAP_RULE, 0.9f);
    for (int i = 0; i < bins; ++i) {
        float pitch = area.Width / bins;
        float w = ui_min(15.0f, pitch * 0.56f);
        float h = 43.0f * histogram[i] / peak;
        float x = area.X + pitch * (i + 0.5f) - w * 0.5f;
        if (h > 0.0f)
            ui_fill_round(g, ui_rect(x, baseline - h, w, h), 2.2f,
                          i == active ? branch_color(app->tree_nodes[focus].bit, 246) :
                                        UI_RGB(62, 104, 121));
    }
    swprintf(depth, 28, L"%d bit", max_depth);
    label(app, g, L"1 bit", area.X, baseline + 2, 48, 14, app->ui.mono10, MAP_MUTED);
    if (max_depth > 1)
        ui_text(&app->ui, g, depth, ui_rect(area.X + area.Width - 56, baseline + 2, 56, 14),
                app->ui.mono10, MAP_MUTED, UI_ALIGN_RIGHT);
}

static void draw_inspector(App *app, GpGraphics *g, RectF r, int focus, float strength)
{
    float x = r.X + 14.0f, y = r.Y + 13.0f, w = r.Width - 28.0f;
    int pinned = app->tree_selected >= 0;
    int columns = (int)((w - 22) / 7.0f);
    int max_rows = (app->tree.max_depth + columns - 1) / columns;
    float detail_height = 95.0f + ui_max(0.0f, (float)max_rows - 2.0f) * 13.0f;
    RectF detail;
    ui_fill_round(g, r, 10.0f, MAP_PANEL);
    ui_stroke_round(g, r, 10.0f, MAP_RULE, 1.0f);
    label(app, g, L"编码检视", x, y, w - 54, 23, app->ui.f15b, MAP_TEXT);
    if (focus >= 0)
        ui_text(&app->ui, g, pinned ? L"已固定" : L"预览",
                ui_rect(x + w - 54, y, 54, 23), app->ui.f10b,
                opacity(MAP_MUTED, strength), UI_ALIGN_RIGHT);
    y += 32.0f;
    detail = ui_rect(x, y, w, detail_height);
    ui_fill_round(g, detail, 8.0f, UI_RGB(11, 19, 30));
    ui_stroke_round(g, detail, 8.0f, MAP_RULE, 0.8f);
    if (focus >= 0 && strength > 0.28f)
        draw_detail(app, g, detail, focus, ui_min(1.0f, (strength - 0.28f) / 0.72f));
    if (strength < 0.32f)
        ui_text_wrap(&app->ui, g,
                     app->tree_node_count ? L"悬停叶子预览编码，单击固定路径。" : L"没有可显示的编码",
                     ui_rect(x + 11, y + 12, w - 22, detail_height - 24),
                     app->ui.f11, opacity(MAP_MUTED, ui_max(0, 1.0f - strength / 0.32f)), 0);
    y += detail_height + 10;
    if (app->tree_node_count == 0)
        return;

    if (pinned)
        draw_panel_button(app, g, ui_rect(x, y, w, 24), L"复制编码  Ctrl+C", HIT_TREE_COPY);
    y += 31.0f;
    if (y + 44.0f > r.Y + r.Height)
        return;

    label(app, g, L"高频字节", x, y, w, 18, app->ui.f10b, MAP_MUTED);
    y += 20.0f;
    for (int i = 0; i < app->table_count && i < 5 && y + 22 < r.Y + r.Height - 5; ++i) {
        int sym = app->table_order[i];
        int hit = HIT_TREE_SYMBOL + sym;
        RectF row = ui_rect(x, y, w, 22);
        wchar_t ch[16], pct[24];
        float ratio = (float)(app->tree.codes[sym].probability /
                              app->tree.codes[app->table_order[0]].probability);
        if (app->hover == hit || (pinned && focus >= 0 && sym == app->tree_nodes[focus].symbol))
            ui_fill_round(g, row, 4.0f, UI_RGB(31, 56, 69));
        app_byte_short((unsigned char)sym, ch, 16);
        app_format_pct((double)app->tree.codes[sym].probability, pct, 24);
        label(app, g, ch, x + 3, y, 32, 21, app->ui.mono10, MAP_TEXT);
        ui_bar(g, ui_rect(x + 36, y + 10, w - 88, 3), ratio, MAP_RULE,
               branch_color(0, 150));
        ui_text(&app->ui, g, pct, ui_rect(x + w - 49, y, 46, 21),
                app->ui.mono10, MAP_MUTED, UI_ALIGN_RIGHT);
        app_hit_add(app, hit, row);
        y += 23.0f;
    }

    if (r.Y + r.Height - y > 110.0f)
        draw_length_chart(app, g, ui_rect(x, y + 9, w, 96), pinned ? focus : -1);
}

static void draw_legend(App *app, GpGraphics *g, float x, float y)
{
    for (int bit = 0; bit < 2; ++bit) {
        ARGB color = branch_color(bit, 255);
        ui_circle(g, x + 6, y + 11, 2.8f, color);
        label(app, g, bit ? L"1 分支" : L"0 分支", x + 14, y, 43, 22,
              app->ui.f10b, color);
        x += 58.0f;
    }
}

void app_tree_draw(App *app, GpGraphics *g, RectF area)
{
    float panel_w = ui_clamp(area.Width * 0.23f, 192.0f, 264.0f);
    float masthead = app->tree_presentation ? 80.0f : 64.0f;
    RectF panel = ui_rect(area.X + area.Width - panel_w - 14.0f,
                         area.Y + masthead, panel_w, ui_min(443.0f, area.Height - masthead - 14.0f));
    RectF map = ui_rect(area.X + 14.0f, area.Y + masthead, panel.X - area.X - 25.0f,
                       area.Height - masthead - 36.0f);
    int pinned = app->tree_selected >= 0;
    int focus = pinned ? app->tree_selected : app->tree_preview;
    float strength = pinned ? 1.0f : app->tree_preview_strength;
    wchar_t stats[100], total[28];
    float x = area.X + 18, y = area.Y + 10, right = area.X + area.Width - 15;
    app->r_tree_canvas = map;

    ui_fill_gradient(g, area, 14.0f, UI_RGB(15, 27, 37), UI_RGB(5, 11, 19), 1);
    ui_stroke_round(g, area, 14.0f, UI_RGB(48, 67, 81), 1.0f);
    draw_map(app, g, focus, strength, pinned);
    draw_inspector(app, g, panel, focus, strength);

    app_format_bytes(app->tree.total_bytes, total, 28);
    swprintf(stats, 100, L"%d 种字节  /  最长码 %d bit  /  %ls",
             app->tree.used_count, app->tree.max_depth, total);
    label(app, g, L"三维哈夫曼树", x, y, 220, app->tree_presentation ? 31 : 25,
          app->tree_presentation ? app->ui.f27b : app->ui.f20b, MAP_TEXT);
    label(app, g, stats, x, y + (app->tree_presentation ? 36 : 27), 304, 18,
          app->ui.f11, MAP_MUTED);

    if (app->tree_node_count > 0) {
        draw_panel_button(app, g, ui_rect(right - 265, y + 4, 72, 28),
                          app->tree_orbit ? L"暂停环绕" : L"自动环绕", HIT_TREE_ORBIT);
        draw_panel_button(app, g, ui_rect(right - 185, y + 4, 72, 28),
                          L"复位视角", HIT_TREE_FIT);
    }
    draw_panel_button(app, g, ui_rect(right - 105, y + 4, 105, 28),
                      app->tree_presentation ? L"退出演示  Esc" : L"演示模式  F11",
                      HIT_TREE_PRESENT);

    ui_line(g, x, map.Y - 1, right, map.Y - 1, MAP_RULE, 1.0f);
    label(app, g, L"拖动旋转 · 滚轮缩放 · Shift 拖动平移",
          x, map.Y + map.Height + 4, map.Width - 105, 22, app->ui.f10, MAP_MUTED);
    draw_legend(app, g, panel.X - 125, map.Y + map.Height + 4);
}
