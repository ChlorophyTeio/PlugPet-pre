#include "ui_icon.h"

#include <math.h>
#include <stdio.h>

#include <pandagl.h>

typedef enum { STROKE, RING, DOT, CRESCENT } shape_type_t;

typedef struct {
        shape_type_t type;
        float x, y, end_x, end_y, radius;
} icon_shape_t;

typedef struct {
        const icon_shape_t *shapes;
        unsigned count;
} icon_drawing_t;

#define LINE(x, y, u, v) { STROKE, x, y, u, v, 0.95f }
#define CIRCLE(x, y, r) { RING, x, y, 0, 0, r }
#define POINT(x, y, r) { DOT, x, y, 0, 0, r }
#define DRAWING(shapes) { shapes, sizeof(shapes) / sizeof(shapes[0]) }

/* Stroke drawings on a shared 24-by-24 grid. */
static const icon_shape_t workspace[] = {
    LINE(3, 7, 3, 19), LINE(3, 19, 21, 19), LINE(21, 19, 21, 8),
    LINE(21, 8, 12, 8), LINE(12, 8, 9, 5), LINE(9, 5, 4, 5),
    LINE(4, 5, 3, 7), LINE(6, 12, 18, 12),
};
static const icon_shape_t animation[] = {
    LINE(4, 5, 20, 5), LINE(20, 5, 20, 19), LINE(20, 19, 4, 19),
    LINE(4, 19, 4, 5), LINE(8, 5, 8, 19), LINE(16, 5, 16, 19),
    LINE(4, 10, 8, 10), LINE(16, 10, 20, 10),
    LINE(4, 14, 8, 14), LINE(16, 14, 20, 14),
    LINE(10.5f, 10, 14, 12), LINE(14, 12, 10.5f, 14), LINE(10.5f, 14, 10.5f, 10),
};
static const icon_shape_t screen[] = {
    LINE(3, 4, 21, 4), LINE(21, 4, 21, 16), LINE(21, 16, 3, 16),
    LINE(3, 16, 3, 4), LINE(12, 16, 12, 20), LINE(8, 20, 16, 20),
    LINE(7, 11, 10, 8), LINE(10, 8, 13, 11), POINT(16.5f, 8, 1.05f),
};
static const icon_shape_t touch[] = {
    CIRCLE(12, 11, 7.5f), CIRCLE(12, 11, 4.2f), POINT(12, 11, 1.05f),
    LINE(12, 19, 12, 21),
};
static const icon_shape_t monitor[] = {
    LINE(3, 12, 7, 12), LINE(7, 12, 10.5f, 5), LINE(10.5f, 5, 13.5f, 19),
    LINE(13.5f, 19, 17, 12), LINE(17, 12, 21, 12),
};
static const icon_shape_t check[] = {
    LINE(12, 3, 20, 6), LINE(20, 6, 20, 13), LINE(20, 13, 17, 18),
    LINE(17, 18, 12, 21), LINE(12, 21, 7, 18), LINE(7, 18, 4, 13),
    LINE(4, 13, 4, 6), LINE(4, 6, 12, 3),
    LINE(8, 11.5f, 11, 14.5f), LINE(11, 14.5f, 16, 9.5f),
};
static const icon_shape_t terminal[] = {
    LINE(3, 5, 21, 5), LINE(21, 5, 21, 19), LINE(21, 19, 3, 19),
    LINE(3, 19, 3, 5), LINE(7, 9, 10, 12), LINE(10, 12, 7, 15),
    LINE(13, 15, 17, 15),
};
static const icon_shape_t sun[] = {
    CIRCLE(12, 12, 4), LINE(12, 2.5f, 12, 5), LINE(12, 19, 12, 21.5f),
    LINE(2.5f, 12, 5, 12), LINE(19, 12, 21.5f, 12),
    LINE(5.25f, 5.25f, 7, 7), LINE(17, 17, 18.75f, 18.75f),
    LINE(5.25f, 18.75f, 7, 17), LINE(17, 7, 18.75f, 5.25f),
};
static const icon_shape_t moon[] = {
    { CRESCENT, 11.5f, 12.5f, 16, 8, 8.25f },
};
static const icon_shape_t pet[] = {
    LINE(4, 13, 4, 6), LINE(4, 6, 9, 9), LINE(9, 9, 15, 9),
    LINE(15, 9, 20, 6), LINE(20, 6, 20, 13), LINE(20, 13, 19, 17),
    LINE(19, 17, 15, 19), LINE(15, 19, 9, 19), LINE(9, 19, 5, 17),
    LINE(5, 17, 4, 13), POINT(9, 14, 1.1f), POINT(15, 14, 1.1f),
};
static const icon_shape_t minimize[] = { LINE(5, 12, 19, 12) };
static const icon_shape_t maximize[] = {
    LINE(5, 5, 19, 5), LINE(19, 5, 19, 19), LINE(19, 19, 5, 19), LINE(5, 19, 5, 5),
};
static const icon_shape_t restore[] = {
    LINE(4, 8, 16, 8), LINE(16, 8, 16, 20), LINE(16, 20, 4, 20), LINE(4, 20, 4, 8),
    LINE(8, 8, 8, 4), LINE(8, 4, 20, 4), LINE(20, 4, 20, 16), LINE(20, 16, 16, 16),
};
static const icon_shape_t close_icon[] = { LINE(6, 6, 18, 18), LINE(18, 6, 6, 18) };

static const icon_drawing_t drawings[] = {
    [ICON_WORKSPACE] = DRAWING(workspace),
    [ICON_ANIMATION] = DRAWING(animation),
    [ICON_SCREEN] = DRAWING(screen),
    [ICON_TOUCH] = DRAWING(touch),
    [ICON_MONITOR] = DRAWING(monitor),
    [ICON_CHECK] = DRAWING(check),
    [ICON_TERMINAL] = DRAWING(terminal),
    [ICON_SUN] = DRAWING(sun),
    [ICON_MOON] = DRAWING(moon),
    [ICON_PET] = DRAWING(pet),
    [ICON_MINIMIZE] = DRAWING(minimize),
    [ICON_MAXIMIZE] = DRAWING(maximize),
    [ICON_RESTORE] = DRAWING(restore),
    [ICON_CLOSE] = DRAWING(close_icon),
};

static ui_widget_prototype_t *icon_proto;

static float shape_distance(const icon_shape_t *shape, float x, float y)
{
        float dx = x - shape->x;
        float dy = y - shape->y;

        if (shape->type == STROKE) {
                float vx = shape->end_x - shape->x;
                float vy = shape->end_y - shape->y;
                float t = (dx * vx + dy * vy) / (vx * vx + vy * vy);

                t = fmaxf(0, fminf(1, t));
                return hypotf(dx - t * vx, dy - t * vy) - shape->radius;
        }
        if (shape->type == RING) {
                return fabsf(hypotf(dx, dy) - shape->radius) - 0.95f;
        }
        if (shape->type == CRESCENT) {
                return fmaxf(hypotf(dx, dy) - shape->radius,
                             shape->radius - hypotf(x - shape->end_x, y - shape->end_y));
        }
        return hypotf(dx, dy) - shape->radius;
}

static void paint_icon(ui_widget_t *widget, pd_context_t *paint,
                       ui_widget_actual_style_t *style)
{
        const app_icon_t *icon = ui_widget_get_data(widget, icon_proto);
        if (!icon) return;

        const icon_drawing_t *drawing = &drawings[*icon];
        pd_color_t color = { .value = widget->computed_style.color };
        pd_rect_t box = style->content_box;
        pd_rect_t clip;
        pd_canvas_t canvas;

        box.x -= style->canvas_box.x;
        box.y -= style->canvas_box.y;
        if (!pd_rect_overlap(&box, &paint->rect, &clip)) return;

        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        if (pd_canvas_create(&canvas, clip.width, clip.height) != 0) return;

        float scale = fminf(box.width, box.height) / 24.0f;
        float left = box.x + (box.width - 24 * scale) / 2;
        float top = box.y + (box.height - 24 * scale) / 2;
        unsigned alpha = color.a;
        for (int row = 0; row < clip.height; ++row) {
                float y = (clip.y + row + 0.5f - top) / scale;
                for (int col = 0; col < clip.width; ++col) {
                        float x = (clip.x + col + 0.5f - left) / scale;
                        float distance = INFINITY;
                        for (unsigned i = 0; i < drawing->count; ++i) {
                                distance = fminf(distance,
                                    shape_distance(&drawing->shapes[i], x, y));
                        }
                        float coverage = 0.5f - distance * scale;
                        color.a = (uint8_t)(alpha * fmaxf(0, fminf(1, coverage)) + 0.5f);
                        pd_canvas_set_pixel(&canvas, col, row, color);
                }
        }
        pd_canvas_mix(&paint->canvas, &canvas, clip.x - paint->rect.x,
                      clip.y - paint->rect.y, paint->with_alpha);
        pd_canvas_destroy(&canvas);
}

static void update_icon(ui_widget_t *widget, ui_task_type_t task)
{
        if (task == UI_TASK_UPDATE_STYLE) {
                ui_widget_mark_dirty_rect(widget, NULL, UI_BOX_TYPE_BORDER_BOX);
        }
}

void app_icons_init(void)
{
        icon_proto = ui_create_widget_prototype("pp-icon", NULL);
        icon_proto->paint = paint_icon;
        icon_proto->update = update_icon;
}

ui_widget_t *app_icon_create(app_icon_t icon, int size)
{
        ui_widget_t *widget = ui_create_widget("pp-icon");
        app_icon_t *value = ui_widget_add_data(widget, icon_proto, sizeof(icon));
        char dim[16];

        if (value) *value = icon;
        snprintf(dim, sizeof(dim), "%dpx", size);
        ui_widget_set_style_string(widget, "width", dim);
        ui_widget_set_style_string(widget, "height", dim);
        ui_widget_set_style_string(widget, "flex-shrink", "0");
        ui_widget_set_style_string(widget, "pointer-events", "none");
        return widget;
}

void app_icon_set(ui_widget_t *widget, app_icon_t icon)
{
        app_icon_t *value = ui_widget_get_data(widget, icon_proto);

        if (value && *value != icon) {
                *value = icon;
                ui_widget_mark_dirty_rect(widget, NULL, UI_BOX_TYPE_BORDER_BOX);
        }
}
