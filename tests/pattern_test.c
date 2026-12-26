#include "quirewise/render/render.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

#define CHECK(condition, message)                                             \
    do {                                                                      \
        ++checks;                                                             \
        if (!(condition)) {                                                   \
            ++failures;                                                       \
            fprintf(stderr, "pattern_test: %s\n", message);                  \
        }                                                                     \
    } while (0)

enum {
    PE_OPEN = 1,
    PE_FINISH,
    PE_DISPOSE,
    PE_RECT,
    PE_FILL,
    PE_STROKE,
    PE_CLIP,
    PE_RESET,
    PE_PATTERN,
    PE_OTHER
};

typedef struct RecordedTile {
    double x0, y0, x1, y1;
    int pattern_index;
    int paint_op;
} RecordedTile;

typedef struct PatternShared {
    int events[256];
    size_t event_count;
    RecordedTile tiles[128];
    size_t tile_count;
    int tile_overflow;
    int cancel_after; /* 0 = never; otherwise cancel when event_count reaches it */
    int fail_pattern;
    double bounds[4];
    int open_called;
    int finish_called;
    int dispose_called;
    int pattern_called;
    const QgrPatternResource *last_pattern;
    QgrPatternPaint last_paint;
    double last_matrix[6];
    double last_bbox[4];
    double last_xstep;
    double last_ystep;
    double last_pattern_matrix[6];
} PatternShared;

typedef struct PatternCtx {
    PatternShared *shared;
    int width;
    int height;
} PatternCtx;

static void add_event(PatternCtx *ctx, int event) {
    PatternShared *shared = ctx->shared;
    if (shared->event_count < sizeof(shared->events) / sizeof(shared->events[0]))
        shared->events[shared->event_count++] = event;
}

static QwRenderStatus pattern_open(void *userdata, const QgrDisplayList *graphics,
                                   const QwRenderRequest *request,
                                   void **out_ctx) {
    PatternShared *shared = (PatternShared *)userdata;
    PatternCtx *ctx;
    (void)graphics;
    ctx = (PatternCtx *)calloc(1u, sizeof(*ctx));
    if (ctx == NULL) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    ctx->shared = shared;
    ctx->width = request->width;
    ctx->height = request->height;
    ++shared->open_called;
    add_event(ctx, PE_OPEN);
    *out_ctx = ctx;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_finish(void *userdata, void *opaque,
                                     QwRenderFrame *out_frame) {
    PatternCtx *ctx = (PatternCtx *)opaque;
    size_t pixels = (size_t)ctx->width * (size_t)ctx->height;
    (void)userdata;
    ++ctx->shared->finish_called;
    add_event(ctx, PE_FINISH);
    out_frame->pixels = (uint8_t *)malloc(pixels * 4u);
    if (out_frame->pixels == NULL) {
        free(ctx);
        return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    }
    memset(out_frame->pixels, 0xA5, pixels * 4u);
    out_frame->width = ctx->width;
    out_frame->height = ctx->height;
    out_frame->bytes = pixels * 4u;
    free(ctx);
    return QW_RENDER_STATUS_OK;
}

static void pattern_dispose(void *userdata, void *opaque) {
    PatternCtx *ctx = (PatternCtx *)opaque;
    (void)userdata;
    if (ctx == NULL) return;
    ++ctx->shared->dispose_called;
    add_event(ctx, PE_DISPOSE);
    free(ctx);
}

static int pattern_cancelled(void *userdata, void *opaque) {
    PatternShared *shared = (PatternShared *)userdata;
    (void)opaque;
    return shared->cancel_after > 0 &&
           shared->event_count >= (size_t)shared->cancel_after;
}

static QwRenderStatus pattern_save(void *u, void *c) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    add_event(ctx, PE_OTHER);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_restore(void *u, void *c) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    add_event(ctx, PE_OTHER);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_move(void *u, void *c, const QgrMatrix *m,
                                   double x, double y) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)x;
    (void)y;
    add_event(ctx, PE_OTHER);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_line(void *u, void *c, const QgrMatrix *m,
                                   double x, double y) {
    return pattern_move(u, c, m, x, y);
}

static QwRenderStatus pattern_curve(void *u, void *c, const QgrMatrix *m,
                                    double x1, double y1, double x2, double y2,
                                    double x3, double y3) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)x1;
    (void)y1;
    (void)x2;
    (void)y2;
    (void)x3;
    (void)y3;
    add_event(ctx, PE_OTHER);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_close(void *u, void *c) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    add_event(ctx, PE_OTHER);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_rect(void *u, void *c, const QgrMatrix *m,
                                   double x, double y, double w, double h) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    add_event(ctx, PE_RECT);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_fill(void *u, void *c, const QgrMatrix *m,
                                   int rule, const double rgb[3], double alpha,
                                   int blend) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)rule;
    (void)rgb;
    (void)alpha;
    (void)blend;
    add_event(ctx, PE_FILL);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_stroke(void *u, void *c, const QgrMatrix *m,
                                     double width, const double rgb[3],
                                     double alpha, int blend) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)width;
    (void)rgb;
    (void)alpha;
    (void)blend;
    add_event(ctx, PE_STROKE);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_clip(void *u, void *c, const QgrMatrix *m,
                                   int rule) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    (void)m;
    (void)rule;
    add_event(ctx, PE_CLIP);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_reset(void *u, void *c) {
    PatternCtx *ctx = (PatternCtx *)c;
    (void)u;
    add_event(ctx, PE_RESET);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_image(void *u, void *c, const QgrMatrix *m,
                                    uint32_t index, double x, double y,
                                    double w, double h, double alpha, int blend) {
    (void)u;
    (void)c;
    (void)m;
    (void)index;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)alpha;
    (void)blend;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_gradient(void *u, void *c, const QgrMatrix *m,
                                       const QgrGradientResource *gradient,
                                       double alpha, int blend) {
    (void)u;
    (void)c;
    (void)m;
    (void)gradient;
    (void)alpha;
    (void)blend;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_mesh(void *u, void *c, const QgrMatrix *m,
                                   const QgrMeshResource *mesh, double alpha,
                                   int blend) {
    (void)u;
    (void)c;
    (void)m;
    (void)mesh;
    (void)alpha;
    (void)blend;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_group_begin(void *u, void *c, int isolated,
                                          int knockout, double fill_alpha,
                                          double stroke_alpha, int blend) {
    (void)u;
    (void)c;
    (void)isolated;
    (void)knockout;
    (void)fill_alpha;
    (void)stroke_alpha;
    (void)blend;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_group_end(void *u, void *c) {
    (void)u;
    (void)c;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus pattern_mask_open(void *u, void *parent, void **out) {
    (void)u;
    (void)parent;
    (void)out;
    return QW_RENDER_STATUS_ERR_UNSUPPORTED;
}

static QwRenderStatus pattern_mask_commit(void *u, void *parent, void *mask,
                                          int luminosity) {
    (void)u;
    (void)parent;
    (void)mask;
    (void)luminosity;
    return QW_RENDER_STATUS_OK;
}

static void pattern_mask_abort(void *u, void *mask) {
    (void)u;
    (void)mask;
}

static QwRenderStatus pattern_glyphs(void *u, void *c, const QgrMatrix *m,
                                     const QgrGlyphRun *run) {
    (void)u;
    (void)c;
    (void)m;
    (void)run;
    return QW_RENDER_STATUS_OK;
}

static int tile_range(double bmin, double bmax, double c0, double c1,
                      double step, int *out_first, int *out_last) {
    double lo, hi;
    if (step > 0.0) {
        lo = floor((bmin - c1) / step) + 1.0;
        hi = ceil((bmax - c0) / step) - 1.0;
    } else {
        lo = floor((bmax - c0) / step) + 1.0;
        hi = ceil((bmin - c1) / step) - 1.0;
    }
    if (!isfinite(lo) || !isfinite(hi) || lo > hi) return 0;
    if (lo < -1000.0 || hi > 1000.0) return 0;
    *out_first = (int)lo;
    *out_last = (int)hi;
    return 1;
}

static QwRenderStatus pattern_draw(void *userdata, void *opaque,
                                   const QgrMatrix *matrix,
                                   const QgrPatternResource *pattern,
                                   const QgrPatternPaint *paint) {
    PatternCtx *ctx = (PatternCtx *)opaque;
    PatternShared *shared = ctx->shared;
    int first_x = 0, last_x = 0, first_y = 0, last_y = 0;
    int kx, ky;
    (void)userdata;
    add_event(ctx, PE_PATTERN);
    ++shared->pattern_called;
    shared->last_pattern = pattern;
    shared->last_paint = *paint;
    shared->last_matrix[0] = matrix->a;
    shared->last_matrix[1] = matrix->b;
    shared->last_matrix[2] = matrix->c;
    shared->last_matrix[3] = matrix->d;
    shared->last_matrix[4] = matrix->e;
    shared->last_matrix[5] = matrix->f;
    memcpy(shared->last_bbox, pattern->bbox, sizeof(shared->last_bbox));
    shared->last_xstep = pattern->xstep;
    shared->last_ystep = pattern->ystep;
    shared->last_pattern_matrix[0] = pattern->matrix.a;
    shared->last_pattern_matrix[1] = pattern->matrix.b;
    shared->last_pattern_matrix[2] = pattern->matrix.c;
    shared->last_pattern_matrix[3] = pattern->matrix.d;
    shared->last_pattern_matrix[4] = pattern->matrix.e;
    shared->last_pattern_matrix[5] = pattern->matrix.f;
    if (shared->fail_pattern) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    if (!tile_range(shared->bounds[0], shared->bounds[2], pattern->bbox[0],
                    pattern->bbox[2], pattern->xstep, &first_x, &last_x) ||
        !tile_range(shared->bounds[1], shared->bounds[3], pattern->bbox[1],
                    pattern->bbox[3], pattern->ystep, &first_y, &last_y)) {
        return QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
    }
    for (ky = first_y; ky <= last_y; ++ky) {
        for (kx = first_x; kx <= last_x; ++kx) {
            RecordedTile *tile;
            if (shared->tile_count >=
                sizeof(shared->tiles) / sizeof(shared->tiles[0])) {
                shared->tile_overflow = 1;
                return QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
            }
            tile = &shared->tiles[shared->tile_count++];
            tile->x0 = pattern->bbox[0] + (double)kx * pattern->xstep;
            tile->y0 = pattern->bbox[1] + (double)ky * pattern->ystep;
            tile->x1 = pattern->bbox[2] + (double)kx * pattern->xstep;
            tile->y1 = pattern->bbox[3] + (double)ky * pattern->ystep;
            tile->pattern_index = (int)paint->pattern_index;
            tile->paint_op = paint->paint_op;
        }
    }
    return QW_RENDER_STATUS_OK;
}

static void init_backend(QwRenderPatternBackend *backend,
                         PatternShared *shared) {
    memset(backend, 0, sizeof(*backend));
    backend->glyph.base.struct_size = sizeof(*backend);
    backend->glyph.base.abi_version = QW_RENDER_PATTERN_BACKEND_ABI_VERSION;
    backend->glyph.base.id = 41u;
    backend->glyph.base.name = "pattern-recorder";
    backend->glyph.base.max_group_depth = 4u;
    backend->glyph.base.max_soft_mask_depth = 4u;
    backend->glyph.base.userdata = shared;
    backend->glyph.base.open = pattern_open;
    backend->glyph.base.finish = pattern_finish;
    backend->glyph.base.dispose = pattern_dispose;
    backend->glyph.base.cancelled = pattern_cancelled;
    backend->glyph.base.save_state = pattern_save;
    backend->glyph.base.restore_state = pattern_restore;
    backend->glyph.base.move_to = pattern_move;
    backend->glyph.base.line_to = pattern_line;
    backend->glyph.base.curve_to = pattern_curve;
    backend->glyph.base.close_path = pattern_close;
    backend->glyph.base.rect = pattern_rect;
    backend->glyph.base.fill = pattern_fill;
    backend->glyph.base.stroke = pattern_stroke;
    backend->glyph.base.clip = pattern_clip;
    backend->glyph.base.reset_path = pattern_reset;
    backend->glyph.base.draw_image = pattern_image;
    backend->glyph.base.draw_gradient = pattern_gradient;
    backend->glyph.base.draw_mesh = pattern_mesh;
    backend->glyph.base.group_begin = pattern_group_begin;
    backend->glyph.base.group_end = pattern_group_end;
    backend->glyph.base.mask_open = pattern_mask_open;
    backend->glyph.base.mask_commit = pattern_mask_commit;
    backend->glyph.base.mask_abort = pattern_mask_abort;
    backend->glyph.draw_glyphs = pattern_glyphs;
    backend->max_pattern_depth = 4u;
    backend->max_pattern_work = 100u;
    backend->draw_pattern = pattern_draw;
}

static void reset_run(PatternShared *shared) {
    shared->event_count = 0u;
    shared->tile_count = 0u;
    shared->tile_overflow = 0;
    shared->open_called = 0;
    shared->finish_called = 0;
    shared->dispose_called = 0;
    shared->pattern_called = 0;
}

static QgrDisplayList *make_tile(void) {
    QgrDisplayList *tile = qgr_display_list_create();
    if (tile == NULL) return NULL;
    if (qgr_display_list_set_fill_color(tile, 1.0, 0.0, 0.0) !=
            QGR_STATUS_OK ||
        qgr_display_list_rect(tile, 1.0, 1.0, 6.0, 4.0) != QGR_STATUS_OK ||
        qgr_display_list_fill(tile, QGR_FILL_RULE_NONZERO) != QGR_STATUS_OK ||
        qgr_display_list_finish(tile) != QGR_STATUS_OK) {
        qgr_display_list_destroy(tile);
        return NULL;
    }
    return tile;
}

static void init_pattern(QgrPatternResource *pattern,
                         const QgrDisplayList *content, double xstep,
                         double ystep, int paint_type) {
    memset(pattern, 0, sizeof(*pattern));
    pattern->content = content;
    pattern->bbox[0] = 0.0;
    pattern->bbox[1] = 0.0;
    pattern->bbox[2] = 8.0;
    pattern->bbox[3] = 6.0;
    pattern->xstep = xstep;
    pattern->ystep = ystep;
    pattern->matrix.a = 1.0;
    pattern->matrix.d = 1.0;
    pattern->has_matrix = 0;
    pattern->paint_type = paint_type;
}

static int approx(double a, double b) {
    return fabs(a - b) < 1e-12;
}

static void test_pattern_dispatch_and_tiles(void) {
    QgrDisplayList *tile = make_tile();
    QgrDisplayList *page = qgr_display_list_create();
    QgrPatternResource descriptor;
    uint32_t index = UINT32_MAX;
    QwRenderPatternBackend backend;
    PatternShared shared;
    QwRenderRequest request;
    QwRenderFrame frame;
    QwRenderStats stats;
    size_t i;
    memset(&shared, 0, sizeof(shared));
    shared.bounds[0] = 0.0;
    shared.bounds[1] = 0.0;
    shared.bounds[2] = 24.0;
    shared.bounds[3] = 18.0;
    CHECK(tile != NULL && page != NULL, "pattern dispatch lists create");
    if (tile == NULL || page == NULL) goto cleanup;
    init_pattern(&descriptor, tile, 8.0, 6.0, QGR_PATTERN_COLORED);
    CHECK(qgr_display_list_add_pattern(page, &descriptor, &index) ==
                  QGR_STATUS_OK &&
              index == 0u &&
              qgr_display_list_set_fill_color(page, 0.25, 0.5, 0.75) ==
                  QGR_STATUS_OK &&
              qgr_display_list_set_fill_alpha(page, 0.5) == QGR_STATUS_OK &&
              qgr_display_list_set_blend_mode(page, QGR_BLEND_SCREEN) ==
                  QGR_STATUS_OK &&
              qgr_display_list_rect(page, 0.0, 0.0, 24.0, 18.0) ==
                  QGR_STATUS_OK &&
              qgr_display_list_fill_pattern(page, index,
                                            QGR_FILL_RULE_EVEN_ODD) ==
                  QGR_STATUS_OK &&
              qgr_display_list_finish(page) == QGR_STATUS_OK,
          "colored pattern fill page builds");
    qgr_display_list_destroy(tile);
    tile = NULL;
    init_backend(&backend, &shared);
    CHECK(qwrender_backend_register(&backend.glyph.base) ==
              QW_RENDER_STATUS_OK,
          "v3 pattern backend registers");
    qwrender_request_init(&request);
    request.width = 4;
    request.height = 4;
    qwrender_stats_reset();
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(page, &request, &frame) == QW_RENDER_STATUS_OK,
          "Render dispatches a colored pattern fill");
    CHECK(shared.open_called == 1 && shared.finish_called == 1 &&
              shared.dispose_called == 0 && shared.pattern_called == 1 &&
              shared.event_count == 5u && shared.events[0] == PE_OPEN &&
              shared.events[1] == PE_RECT && shared.events[2] == PE_PATTERN &&
              shared.events[3] == PE_RESET && shared.events[4] == PE_FINISH,
          "pattern fill follows rect and is reset before finish");
    CHECK(frame.struct_size == sizeof(frame) && frame.width == 4 &&
              frame.height == 4 && frame.bytes == 64u &&
              frame.pixels != NULL && frame.pixels[0] == 0xA5u &&
              frame.ops_applied == 2u && frame.ops_skipped == 0u &&
              frame.backend_id == 41u &&
              strcmp(frame.backend_name, "pattern-recorder") == 0,
          "pattern success returns a fresh frame on the actual backend path");
    CHECK(shared.last_pattern != NULL &&
              shared.last_pattern->content != NULL &&
              qgr_display_list_command_count(shared.last_pattern->content) ==
                  2u &&
              shared.last_pattern->paint_type == QGR_PATTERN_COLORED &&
              approx(shared.last_bbox[2], 8.0) &&
              approx(shared.last_xstep, 8.0) &&
              approx(shared.last_ystep, 6.0) &&
              approx(shared.last_pattern_matrix[0], 1.0) &&
              approx(shared.last_pattern_matrix[3], 1.0),
          "backend receives borrowed pattern metadata and finished tile content");
    CHECK(shared.last_paint.pattern_index == 0u &&
              shared.last_paint.paint_op == QGR_PATTERN_PAINT_FILL &&
              shared.last_paint.rule == QGR_FILL_RULE_EVEN_ODD &&
              approx(shared.last_paint.color[0], 0.25) &&
              approx(shared.last_paint.color[1], 0.5) &&
              approx(shared.last_paint.color[2], 0.75) &&
              approx(shared.last_paint.alpha, 0.5) &&
              approx(shared.last_paint.line_width, 0.0) &&
              shared.last_paint.blend_mode == QGR_BLEND_SCREEN &&
              approx(shared.last_matrix[4], 0.0),
          "fill pattern paint snapshot arrives intact");
    CHECK(shared.tile_count == 9u && shared.tile_overflow == 0,
          "colored pattern records nine tile ranges");
    if (shared.tile_count == 9u) {
        static const double expected[9][4] = {
            {0.0, 0.0, 8.0, 6.0},   {8.0, 0.0, 16.0, 6.0},
            {16.0, 0.0, 24.0, 6.0}, {0.0, 6.0, 8.0, 12.0},
            {8.0, 6.0, 16.0, 12.0}, {16.0, 6.0, 24.0, 12.0},
            {0.0, 12.0, 8.0, 18.0}, {8.0, 12.0, 16.0, 18.0},
            {16.0, 12.0, 24.0, 18.0}};
        int order_ok = 1;
        for (i = 0u; i < 9u; ++i) {
            const RecordedTile *recorded = &shared.tiles[i];
            if (!approx(recorded->x0, expected[i][0]) ||
                !approx(recorded->y0, expected[i][1]) ||
                !approx(recorded->x1, expected[i][2]) ||
                !approx(recorded->y1, expected[i][3]) ||
                recorded->pattern_index != 0 ||
                recorded->paint_op != QGR_PATTERN_PAINT_FILL) {
                order_ok = 0;
            }
        }
        CHECK(order_ok, "tile ranges and row-major order are exact");
    }
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = sizeof(stats);
    CHECK(qwrender_stats_get(&stats) == QW_RENDER_STATUS_OK &&
              stats.calls == 1u && stats.backend_calls == 1u &&
              stats.succeeded == 1u && stats.failed == 0u &&
              stats.commands == 2u && stats.last_backend_id == 41u,
          "pattern dispatch is counted as one backend call");
    qwrender_frame_free(&frame);
    CHECK(frame.pixels == NULL && frame.bytes == 0u,
          "pattern frame release clears output");

    reset_run(&shared);
    {
        void *ctx = NULL;
        size_t applied = 0u;
        CHECK(backend.glyph.base.open(&shared, page, &request, &ctx) ==
                      QW_RENDER_STATUS_OK &&
                  ctx != NULL,
              "manual v3 backend context opens for existing dispatch");
        CHECK(qwrender_graphics_existing(&backend.glyph.base, ctx, page,
                                          &applied) == QW_RENDER_STATUS_OK &&
                  applied == 2u && shared.open_called == 1 &&
                  shared.pattern_called == 1 && shared.tile_count == 9u &&
                  shared.finish_called == 0,
              "existing-context entry dispatches patterns without finish");
        pattern_dispose(&shared, ctx);
        CHECK(shared.dispose_called == 1, "manual pattern context disposes");
    }
    qwrender_backend_unregister(&backend.glyph.base);
cleanup:
    qgr_display_list_destroy(tile);
    qgr_display_list_destroy(page);
}

static void test_negative_steps_and_stroke(void) {
    QgrDisplayList *tile = make_tile();
    QgrDisplayList *page = qgr_display_list_create();
    QgrPatternResource descriptor;
    QwRenderPatternBackend backend;
    PatternShared shared;
    QwRenderRequest request;
    QwRenderFrame frame;
    uint32_t index = UINT32_MAX;
    memset(&shared, 0, sizeof(shared));
    shared.bounds[0] = 0.0;
    shared.bounds[1] = 0.0;
    shared.bounds[2] = 24.0;
    shared.bounds[3] = 18.0;
    CHECK(tile != NULL && page != NULL, "negative pattern lists create");
    if (tile == NULL || page == NULL) goto cleanup;
    init_pattern(&descriptor, tile, -8.0, -6.0, QGR_PATTERN_UNCOLORED);
    CHECK(qgr_display_list_add_pattern(page, &descriptor, &index) ==
                  QGR_STATUS_OK &&
              qgr_display_list_set_stroke_color(page, 0.1, 0.2, 0.3) ==
                  QGR_STATUS_OK &&
              qgr_display_list_set_stroke_alpha(page, 0.75) == QGR_STATUS_OK &&
              qgr_display_list_set_line_width(page, 3.5) == QGR_STATUS_OK &&
              qgr_display_list_set_blend_mode(page, QGR_BLEND_MULTIPLY) ==
                  QGR_STATUS_OK &&
              qgr_display_list_rect(page, 0.0, 0.0, 24.0, 18.0) ==
                  QGR_STATUS_OK &&
              qgr_display_list_stroke_pattern(page, index) == QGR_STATUS_OK &&
              qgr_display_list_finish(page) == QGR_STATUS_OK,
          "negative-step uncolored pattern stroke page builds");
    qgr_display_list_destroy(tile);
    tile = NULL;
    init_backend(&backend, &shared);
    CHECK(qwrender_backend_register(&backend.glyph.base) ==
              QW_RENDER_STATUS_OK,
          "v3 backend registers for negative steps");
    qwrender_request_init(&request);
    request.width = 2;
    request.height = 2;
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(page, &request, &frame) == QW_RENDER_STATUS_OK,
          "Render accepts negative pattern steps");
    CHECK(shared.pattern_called == 1 &&
              shared.last_paint.paint_op == QGR_PATTERN_PAINT_STROKE &&
              shared.last_paint.rule == 0 &&
              approx(shared.last_paint.color[0], 0.1) &&
              approx(shared.last_paint.color[1], 0.2) &&
              approx(shared.last_paint.color[2], 0.3) &&
              approx(shared.last_paint.alpha, 0.75) &&
              approx(shared.last_paint.line_width, 3.5) &&
              shared.last_paint.blend_mode == QGR_BLEND_MULTIPLY,
          "stroke pattern snapshot carries stroke colour, width and blend");
    CHECK(shared.tile_count == 9u, "negative steps record nine tiles");
    if (shared.tile_count == 9u) {
        static const double expected[9][4] = {
            {16.0, 12.0, 24.0, 18.0}, {8.0, 12.0, 16.0, 18.0},
            {0.0, 12.0, 8.0, 18.0},   {16.0, 6.0, 24.0, 12.0},
            {8.0, 6.0, 16.0, 12.0},   {0.0, 6.0, 8.0, 12.0},
            {16.0, 0.0, 24.0, 6.0},   {8.0, 0.0, 16.0, 6.0},
            {0.0, 0.0, 8.0, 6.0}};
        int order_ok = 1;
        size_t i;
        for (i = 0u; i < 9u; ++i) {
            const RecordedTile *recorded = &shared.tiles[i];
            if (!approx(recorded->x0, expected[i][0]) ||
                !approx(recorded->y0, expected[i][1]) ||
                !approx(recorded->x1, expected[i][2]) ||
                !approx(recorded->y1, expected[i][3]) ||
                recorded->pattern_index != 0 ||
                recorded->paint_op != QGR_PATTERN_PAINT_STROKE) {
                order_ok = 0;
            }
        }
        CHECK(order_ok,
              "negative-step tile ranges preserve deterministic row-major order");
    }
    qwrender_frame_free(&frame);
    qwrender_backend_unregister(&backend.glyph.base);
cleanup:
    qgr_display_list_destroy(tile);
    qgr_display_list_destroy(page);
}

static QgrDisplayList *make_pattern_page(QgrDisplayList *content,
                                         double xstep, double ystep) {
    QgrDisplayList *page = qgr_display_list_create();
    QgrPatternResource pattern;
    uint32_t index = UINT32_MAX;
    if (page == NULL) return NULL;
    init_pattern(&pattern, content, xstep, ystep, QGR_PATTERN_COLORED);
    if (qgr_display_list_add_pattern(page, &pattern, &index) != QGR_STATUS_OK ||
        qgr_display_list_rect(page, 0.0, 0.0, 24.0, 18.0) != QGR_STATUS_OK ||
        qgr_display_list_fill_pattern(page, index, QGR_FILL_RULE_NONZERO) !=
            QGR_STATUS_OK ||
        qgr_display_list_finish(page) != QGR_STATUS_OK) {
        qgr_display_list_destroy(page);
        return NULL;
    }
    return page;
}

static void test_preflight_rejections(void) {
    QgrDisplayList *tile = make_tile();
    QgrDisplayList *page = NULL;
    QwRenderPatternBackend backend;
    PatternShared shared;
    QwRenderRequest request;
    QwRenderFrame frame;
    uint8_t sentinel = 0x5Au;
    CHECK(tile != NULL, "preflight source tile builds");
    if (tile == NULL) return;
    page = make_pattern_page(tile, 8.0, 6.0);
    CHECK(page != NULL, "preflight pattern page builds");
    if (page == NULL) {
        qgr_display_list_destroy(tile);
        return;
    }
    qgr_display_list_destroy(tile);
    tile = NULL;
    memset(&shared, 0, sizeof(shared));
    shared.bounds[0] = 0.0;
    shared.bounds[1] = 0.0;
    shared.bounds[2] = 24.0;
    shared.bounds[3] = 18.0;
    init_backend(&backend, &shared);
    qwrender_request_init(&request);
    request.width = 1;
    request.height = 1;
    CHECK(qwrender_backend_register(&backend.glyph.base) ==
              QW_RENDER_STATUS_OK,
          "v3 backend registers for preflight");

    /* Fault injection on a finished resource: Render must repeat the step
       validation instead of trusting the producer. */
    {
        QgrPatternResource *mutable =
            (QgrPatternResource *)(uintptr_t)qgr_display_list_pattern_at(page, 0u);
        mutable->xstep = 0.0;
        memset(&frame, 0, sizeof(frame));
        frame.pixels = &sentinel;
        frame.bytes = 7u;
        CHECK(qwrender_graphics(page, &request, &frame) ==
                      QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                  frame.pixels == NULL && frame.bytes == 0u &&
                  shared.open_called == 0,
              "preflight rejects a zero step before backend open");
        mutable->xstep = 8.0;
        mutable->ystep = NAN;
        memset(&frame, 0, sizeof(frame));
        frame.pixels = &sentinel;
        CHECK(qwrender_graphics(page, &request, &frame) ==
                      QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                  frame.pixels == NULL && shared.open_called == 0,
              "preflight rejects a non-finite step before backend open");
        mutable->ystep = 6.0;
        mutable->xstep = 4.0;
        memset(&frame, 0, sizeof(frame));
        frame.pixels = &sentinel;
        CHECK(qwrender_graphics(page, &request, &frame) ==
                      QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                  frame.pixels == NULL && shared.open_called == 0,
              "preflight rejects overlapping cells before backend open");
        mutable->xstep = 8.0;
    }

    /* Depth limit: L3 -> L2 -> L1 -> L0 is three nested pattern levels. */
    {
        QgrDisplayList *chain = make_tile();
        int depth;
        CHECK(chain != NULL, "depth chain leaf builds");
        for (depth = 0; depth < 3 && chain != NULL; ++depth) {
            QgrDisplayList *next = make_pattern_page(chain, 8.0, 6.0);
            qgr_display_list_destroy(chain);
            chain = next;
        }
        CHECK(chain != NULL, "three nested pattern levels build");
        backend.max_pattern_depth = 2u;
        shared.open_called = 0;
        shared.pattern_called = 0;
        memset(&frame, 0, sizeof(frame));
        frame.pixels = &sentinel;
        CHECK(qwrender_graphics(chain, &request, &frame) ==
                      QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                  frame.pixels == NULL && shared.open_called == 0,
              "preflight rejects nesting beyond backend max depth");
        backend.max_pattern_depth = 3u;
        qwrender_stats_reset();
        CHECK(qwrender_graphics(chain, &request, &frame) ==
                      QW_RENDER_STATUS_OK &&
                  shared.pattern_called == 1 && shared.open_called == 1,
              "depth at the backend limit is accepted");
        qwrender_frame_free(&frame);
        qgr_display_list_destroy(chain);
        backend.max_pattern_depth = 4u;
    }

    /* Shared reference counted twice, each tile list has two commands:
       work is 4; root commands are not part of pattern work. */
    {
        QgrDisplayList *work_tile = make_tile();
        QgrDisplayList *work_page = qgr_display_list_create();
        QgrPatternResource descriptor;
        uint32_t index = UINT32_MAX;
        CHECK(work_tile != NULL && work_page != NULL,
              "work-budget lists create");
        if (work_tile != NULL && work_page != NULL) {
            init_pattern(&descriptor, work_tile, 8.0, 6.0,
                         QGR_PATTERN_COLORED);
            CHECK(qgr_display_list_add_pattern(work_page, &descriptor, &index) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_rect(work_page, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(work_page, index, 0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_rect(work_page, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(work_page, index, 0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_finish(work_page) == QGR_STATUS_OK,
                  "page with two references to one pattern builds");
            backend.max_pattern_work = 3u;
            shared.open_called = 0;
            shared.pattern_called = 0;
            memset(&frame, 0, sizeof(frame));
            frame.pixels = &sentinel;
            qwrender_stats_reset();
            CHECK(qwrender_graphics(work_page, &request, &frame) ==
                          QW_RENDER_STATUS_ERR_RESOURCE_LIMIT &&
                      frame.pixels == NULL && shared.open_called == 0,
                  "preflight rejects pattern work above the budget");
            backend.max_pattern_work = 4u;
            shared.tile_count = 0u;
            CHECK(qwrender_graphics(work_page, &request, &frame) ==
                          QW_RENDER_STATUS_OK &&
                      shared.pattern_called == 2 &&
                      shared.tile_count == 18u,
                  "work at the budget counts both shared references and accepts");
            qwrender_frame_free(&frame);
            backend.max_pattern_work = 100u;
            qgr_display_list_destroy(work_tile);
            qgr_display_list_destroy(work_page);
        } else {
            qgr_display_list_destroy(work_tile);
            qgr_display_list_destroy(work_page);
        }
    }

    /* Mutual recursion through borrowed open sub-lists, then self recursion. */
    {
        QgrDisplayList *a = qgr_display_list_create();
        QgrDisplayList *b = qgr_display_list_create();
        QgrDisplayList *self = qgr_display_list_create();
        QgrPatternResource pa, pb, ps;
        CHECK(a != NULL && b != NULL && self != NULL,
              "cycle lists create");
        if (a != NULL && b != NULL && self != NULL) {
            memset(&pa, 0, sizeof(pa));
            pa.content = b;
            pa.bbox[2] = 1.0;
            pa.bbox[3] = 1.0;
            pa.xstep = 1.0;
            pa.ystep = 1.0;
            pa.matrix.a = 1.0;
            pa.matrix.d = 1.0;
            pa.paint_type = QGR_PATTERN_COLORED;
            pb = pa;
            pb.content = a;
            ps = pa;
            ps.content = self;
            CHECK(qgr_display_list_add_pattern_borrowed(a, &pa, NULL) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_add_pattern_borrowed(b, &pb, NULL) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_add_pattern_borrowed(self, &ps, NULL) ==
                          QGR_STATUS_OK,
                  "borrowed cyclic pattern resources are stored");
            CHECK(qgr_display_list_rect(a, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(a, 0u, 0) == QGR_STATUS_OK &&
                      qgr_display_list_finish(a) == QGR_STATUS_OK &&
                      qgr_display_list_rect(b, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(b, 0u, 0) == QGR_STATUS_OK &&
                      qgr_display_list_finish(b) == QGR_STATUS_OK &&
                      qgr_display_list_rect(self, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(self, 0u, 0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_finish(self) == QGR_STATUS_OK,
                  "cyclic pattern pages balance and finish");
            shared.open_called = 0;
            memset(&frame, 0, sizeof(frame));
            frame.pixels = &sentinel;
            CHECK(qwrender_graphics(a, &request, &frame) ==
                          QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                      frame.pixels == NULL && shared.open_called == 0 &&
                      qwrender_graphics(self, &request, &frame) ==
                          QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                      shared.open_called == 0,
                  "preflight rejects mutual and self cycles before open");
        }
        qgr_display_list_destroy(self);
        qgr_display_list_destroy(b);
        qgr_display_list_destroy(a);
    }

    /* Borrowed content may be open when added but must be finished before
       rendering; zero commands in a finished tile is a valid empty pattern. */
    {
        QgrDisplayList *open_content = qgr_display_list_create();
        QgrDisplayList *parent = qgr_display_list_create();
        QgrPatternResource descriptor;
        uint32_t index = UINT32_MAX;
        CHECK(open_content != NULL && parent != NULL,
              "unfinished-content lists create");
        if (open_content != NULL && parent != NULL) {
            init_pattern(&descriptor, open_content, 8.0, 6.0,
                         QGR_PATTERN_COLORED);
            CHECK(qgr_display_list_add_pattern_borrowed(parent, &descriptor,
                                                        &index) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_rect(parent, 0.0, 0.0, 1.0, 1.0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_fill_pattern(parent, index, 0) ==
                          QGR_STATUS_OK &&
                      qgr_display_list_finish(parent) == QGR_STATUS_OK,
                  "borrowed open content page builds");
            shared.open_called = 0;
            memset(&frame, 0, sizeof(frame));
            frame.pixels = &sentinel;
            CHECK(qwrender_graphics(parent, &request, &frame) ==
                          QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                      frame.pixels == NULL && shared.open_called == 0,
                  "preflight rejects an unfinished borrowed content list");
            CHECK(qgr_display_list_finish(open_content) == QGR_STATUS_OK,
                  "borrowed content finishes before retry");
            shared.pattern_called = 0;
            shared.tile_count = 0u;
            CHECK(qwrender_graphics(parent, &request, &frame) ==
                          QW_RENDER_STATUS_OK &&
                      shared.pattern_called == 1 &&
                      shared.tile_count == 9u,
                  "finished empty borrowed content is accepted");
            qwrender_frame_free(&frame);
        }
        qgr_display_list_destroy(parent);
        qgr_display_list_destroy(open_content);
    }

    /* Existing v2 glyph backends still reject pattern commands before open. */
    {
        QwRenderPatternBackend v2 = backend;
        v2.glyph.base.struct_size = sizeof(QwRenderGlyphBackend);
        v2.glyph.base.abi_version = QW_RENDER_GLYPH_BACKEND_ABI_VERSION;
        qwrender_backend_unregister(&backend.glyph.base);
        shared.open_called = 0;
        CHECK(qwrender_backend_register(&v2.glyph.base) ==
                  QW_RENDER_STATUS_OK,
              "compatibility v2 backend registers");
        memset(&frame, 0, sizeof(frame));
        frame.pixels = &sentinel;
        CHECK(qwrender_graphics(page, &request, &frame) ==
                      QW_RENDER_STATUS_ERR_UNSUPPORTED &&
                  frame.pixels == NULL && shared.open_called == 0,
              "v2 backend rejects pattern lists before open");
        qwrender_backend_unregister(&v2.glyph.base);
    }
    qwrender_backend_unregister(&backend.glyph.base);
    qgr_display_list_destroy(page);
}

static void test_cancel_and_cleanup(void) {
    QgrDisplayList *tile = make_tile();
    QgrDisplayList *page = NULL;
    QwRenderPatternBackend backend;
    PatternShared shared;
    QwRenderRequest request;
    QwRenderFrame frame;
    QwRenderStats stats;
    uint8_t sentinel = 0x5Au;
    CHECK(tile != NULL, "cancel source tile builds");
    if (tile == NULL) return;
    page = make_pattern_page(tile, 8.0, 6.0);
    qgr_display_list_destroy(tile);
    tile = NULL;
    CHECK(page != NULL, "cancel pattern page builds");
    if (page == NULL) return;
    memset(&shared, 0, sizeof(shared));
    shared.bounds[0] = 0.0;
    shared.bounds[1] = 0.0;
    shared.bounds[2] = 24.0;
    shared.bounds[3] = 18.0;
    init_backend(&backend, &shared);
    CHECK(qwrender_backend_register(&backend.glyph.base) ==
              QW_RENDER_STATUS_OK,
          "v3 backend registers for cancellation/failure");
    qwrender_request_init(&request);
    request.width = 2;
    request.height = 2;

    shared.fail_pattern = 1;
    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    frame.bytes = 8u;
    qwrender_stats_reset();
    CHECK(qwrender_graphics(page, &request, &frame) ==
                  QW_RENDER_STATUS_ERR_OUT_OF_MEMORY &&
              frame.pixels == NULL && frame.bytes == 0u &&
              shared.open_called == 1 && shared.pattern_called == 1 &&
              shared.dispose_called == 1 && shared.finish_called == 0,
          "pattern callback failure disposes its context and clears the frame");
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = sizeof(stats);
    CHECK(qwrender_stats_get(&stats) == QW_RENDER_STATUS_OK &&
              stats.calls == 1u && stats.failed == 1u &&
              stats.succeeded == 0u,
          "pattern callback failure increments failed, not succeeded");
    shared.fail_pattern = 0;
    reset_run(&shared);
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(page, &request, &frame) == QW_RENDER_STATUS_OK &&
              frame.pixels != NULL && shared.finish_called == 1,
          "same page succeeds after a pattern callback failure");
    qwrender_frame_free(&frame);

    reset_run(&shared);
    shared.cancel_after = 2;
    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    CHECK(qwrender_graphics(page, &request, &frame) ==
                  QW_RENDER_STATUS_ERR_CANCELLED &&
              frame.pixels == NULL && shared.open_called == 1 &&
              shared.pattern_called == 0 && shared.dispose_called == 1 &&
              shared.finish_called == 0,
          "cancellation before the pattern callback disposes and returns no frame");

    reset_run(&shared);
    shared.cancel_after = 3;
    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    CHECK(qwrender_graphics(page, &request, &frame) ==
                  QW_RENDER_STATUS_ERR_CANCELLED &&
              frame.pixels == NULL && shared.pattern_called == 1 &&
              shared.tile_count == 9u && shared.dispose_called == 1 &&
              shared.finish_called == 0,
          "cancellation after pattern dispatch returns no partial frame");
    shared.cancel_after = 0;
    qwrender_backend_unregister(&backend.glyph.base);
    qgr_display_list_destroy(page);
}

int main(void) {
    test_pattern_dispatch_and_tiles();
    test_negative_steps_and_stroke();
    test_preflight_rejections();
    test_cancel_and_cleanup();
    printf("quirewise_render_pattern_test: %d checks, %d failures\n", checks,
           failures);
    return failures == 0 ? 0 : 1;
}
