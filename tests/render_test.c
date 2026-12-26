#include "quirewise/render/render.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

#define CHECK(condition, message)                                              \
    do {                                                                       \
        ++checks;                                                              \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            fprintf(stderr, "render_test: %s\n", message);                    \
        }                                                                      \
    } while (0)

enum {
    EV_SAVE = 1,
    EV_RESTORE,
    EV_MOVE,
    EV_LINE,
    EV_CURVE,
    EV_CLOSE,
    EV_RECT,
    EV_FILL,
    EV_STROKE,
    EV_CLIP,
    EV_RESET,
    EV_IMAGE,
    EV_GRADIENT,
    EV_MESH,
    EV_GROUP_BEGIN,
    EV_GROUP_END,
    EV_MASK_OPEN,
    EV_MASK_COMMIT,
    EV_MASK_ABORT,
    EV_OPEN,
    EV_FINISH,
    EV_DISPOSE,
    EV_GLYPHS,
    EV_DEFERRED_GLYPHS
};

typedef struct FakeShared {
    int *events;
    size_t *event_count;
    int fail_mask_open;
} FakeShared;

typedef struct FakeCtx {
    FakeShared *shared;
    int depth;
    int width;
    int height;
} FakeCtx;

static void add_event(FakeCtx *ctx, int event) {
    if (ctx->shared->event_count != NULL &&
        *ctx->shared->event_count < 256u)
        ctx->shared->events[(*ctx->shared->event_count)++] = event;
}

static QwRenderStatus fake_open(void *userdata, const QgrDisplayList *graphics,
                                const QwRenderRequest *request,
                                void **out_ctx) {
    FakeShared *shared = (FakeShared *)userdata;
    FakeCtx *ctx;
    size_t pixels = (size_t)request->width * (size_t)request->height;
    (void)graphics;
    ctx = (FakeCtx *)calloc(1u, sizeof(*ctx));
    if (ctx == NULL) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    ctx->shared = shared;
    ctx->width = request->width;
    ctx->height = request->height;
    ctx->depth = 0;
    add_event(ctx, EV_OPEN);
    *out_ctx = ctx;
    if (pixels > 0u && graphics == NULL) {
        free(ctx);
        return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    }
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus fake_finish(void *userdata, void *opaque,
                                  QwRenderFrame *out_frame) {
    FakeCtx *ctx = (FakeCtx *)opaque;
    size_t pixels = (size_t)ctx->width * (size_t)ctx->height;
    (void)userdata;
    add_event(ctx, EV_FINISH);
    out_frame->pixels = (uint8_t *)calloc(pixels, 4u);
    if (out_frame->pixels == NULL) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    out_frame->width = ctx->width;
    out_frame->height = ctx->height;
    out_frame->bytes = pixels * 4u;
    free(ctx);
    return QW_RENDER_STATUS_OK;
}

static void fake_dispose(void *userdata, void *opaque) {
    FakeCtx *ctx = (FakeCtx *)opaque;
    (void)userdata;
    if (ctx == NULL) return;
    add_event(ctx, EV_DISPOSE);
    free(ctx);
}

static int fake_cancelled(void *userdata, void *opaque) {
    (void)userdata;
    (void)opaque;
    return 0;
}

#define FAKE_EVENT_FN(name, value)                                             \
    static QwRenderStatus name(void *userdata, void *opaque) {                 \
        FakeCtx *ctx = (FakeCtx *)opaque;                                      \
        (void)userdata;                                                        \
        add_event(ctx, value);                                                 \
        return QW_RENDER_STATUS_OK;                                            \
    }

FAKE_EVENT_FN(fake_save, EV_SAVE)
FAKE_EVENT_FN(fake_restore, EV_RESTORE)
FAKE_EVENT_FN(fake_close, EV_CLOSE)
FAKE_EVENT_FN(fake_reset, EV_RESET)
FAKE_EVENT_FN(fake_group_end, EV_GROUP_END)

static QwRenderStatus fake_point(void *userdata, void *opaque,
                                 const QgrMatrix *matrix, double x, double y,
                                 int event) {
    FakeCtx *ctx = (FakeCtx *)opaque;
    (void)userdata;
    (void)matrix;
    (void)x;
    (void)y;
    add_event(ctx, event);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus fake_move(void *u, void *c, const QgrMatrix *m,
                                double x, double y) {
    return fake_point(u, c, m, x, y, EV_MOVE);
}

static QwRenderStatus fake_line(void *u, void *c, const QgrMatrix *m,
                                double x, double y) {
    return fake_point(u, c, m, x, y, EV_LINE);
}

static QwRenderStatus fake_curve(void *u, void *c, const QgrMatrix *m,
                                 double x1, double y1, double x2, double y2,
                                 double x3, double y3) {
    FakeCtx *ctx = (FakeCtx *)c;
    (void)u;
    (void)m;
    (void)x1;
    (void)y1;
    (void)x2;
    (void)y2;
    (void)x3;
    (void)y3;
    add_event(ctx, EV_CURVE);
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus fake_rect(void *u, void *c, const QgrMatrix *m,
                                double x, double y, double w, double h) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    return fake_point(u, c, m, 0.0, 0.0, EV_RECT);
}

static QwRenderStatus fake_fill(void *u, void *c, const QgrMatrix *m,
                                int rule, const double rgb[3], double alpha,
                                int blend) {
    (void)rule;
    (void)rgb;
    (void)alpha;
    (void)blend;
    return fake_point(u, c, m, 0.0, 0.0, EV_FILL);
}

static QwRenderStatus fake_stroke(void *u, void *c, const QgrMatrix *m,
                                  double width, const double rgb[3],
                                  double alpha, int blend) {
    (void)width;
    (void)rgb;
    (void)alpha;
    (void)blend;
    return fake_point(u, c, m, 0.0, 0.0, EV_STROKE);
}

static QwRenderStatus fake_clip(void *u, void *c, const QgrMatrix *m,
                                int rule) {
    (void)rule;
    return fake_point(u, c, m, 0.0, 0.0, EV_CLIP);
}

static QwRenderStatus fake_image(void *u, void *c, const QgrMatrix *m,
                                 uint32_t index, double x, double y, double w,
                                 double h, double alpha, int blend) {
    (void)index;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)alpha;
    (void)blend;
    return fake_point(u, c, m, 0.0, 0.0, EV_IMAGE);
}

static QwRenderStatus fake_gradient(void *u, void *c, const QgrMatrix *m,
                                    const QgrGradientResource *gradient,
                                    double alpha, int blend) {
    (void)gradient;
    (void)alpha;
    (void)blend;
    return fake_point(u, c, m, 0.0, 0.0, EV_GRADIENT);
}

static QwRenderStatus fake_mesh(void *u, void *c, const QgrMatrix *m,
                                const QgrMeshResource *mesh, double alpha,
                                int blend) {
    (void)mesh;
    (void)alpha;
    (void)blend;
    return fake_point(u, c, m, 0.0, 0.0, EV_MESH);
}

static QwRenderStatus fake_group_begin(void *u, void *c, int isolated,
                                       int knockout, double fill_alpha,
                                       double stroke_alpha, int blend) {
    (void)isolated;
    (void)knockout;
    (void)fill_alpha;
    (void)stroke_alpha;
    (void)blend;
    return fake_point(u, c, NULL, 0.0, 0.0, EV_GROUP_BEGIN);
}

static QwRenderStatus fake_mask_open(void *userdata, void *parent,
                                     void **out_mask) {
    FakeCtx *p = (FakeCtx *)parent;
    FakeCtx *child;
    (void)userdata;
    add_event(p, EV_MASK_OPEN);
    if (p->shared->fail_mask_open) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    child = (FakeCtx *)malloc(sizeof(*child));
    if (child == NULL) return QW_RENDER_STATUS_ERR_OUT_OF_MEMORY;
    *child = *p;
    child->depth = p->depth + 1;
    *out_mask = child;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus fake_mask_commit(void *userdata, void *parent,
                                       void *mask, int luminosity) {
    FakeCtx *p = (FakeCtx *)parent;
    FakeCtx *m = (FakeCtx *)mask;
    (void)userdata;
    (void)luminosity;
    add_event(p, EV_MASK_COMMIT);
    free(m);
    return QW_RENDER_STATUS_OK;
}

static void fake_mask_abort(void *userdata, void *mask) {
    FakeCtx *m = (FakeCtx *)mask;
    (void)userdata;
    add_event(m, EV_MASK_ABORT);
    free(m);
}

static QwRenderBackend fake_backend = {
    sizeof(QwRenderBackend),
    QW_RENDER_BACKEND_ABI_VERSION,
    7u,
    "fake-raster",
    8u,
    QGR_DISPLAY_LIST_MAX_SOFT_MASK_DEPTH,
    NULL,
    fake_open,
    fake_finish,
    fake_dispose,
    fake_cancelled,
    fake_save,
    fake_restore,
    fake_move,
    fake_line,
    fake_curve,
    fake_close,
    fake_rect,
    fake_fill,
    fake_stroke,
    fake_clip,
    fake_reset,
    fake_image,
    fake_gradient,
    fake_mesh,
    fake_group_begin,
    fake_group_end,
    fake_mask_open,
    fake_mask_commit,
    fake_mask_abort
};

static QwRenderBackend second_backend = {
    sizeof(QwRenderBackend),
    QW_RENDER_BACKEND_ABI_VERSION,
    8u,
    "second",
    8u,
    QGR_DISPLAY_LIST_MAX_SOFT_MASK_DEPTH,
    NULL,
    fake_open,
    fake_finish,
    fake_dispose,
    fake_cancelled,
    fake_save,
    fake_restore,
    fake_move,
    fake_line,
    fake_curve,
    fake_close,
    fake_rect,
    fake_fill,
    fake_stroke,
    fake_clip,
    fake_reset,
    fake_image,
    fake_gradient,
    fake_mesh,
    fake_group_begin,
    fake_group_end,
    fake_mask_open,
    fake_mask_commit,
    fake_mask_abort
};

static QgrDisplayList *make_clip_fill_stroke(void) {
    QgrDisplayList *list = qgr_display_list_create();
    if (list == NULL) return NULL;
    if (qgr_display_list_rect(list, 0.0, 0.0, 4.0, 4.0) != QGR_STATUS_OK ||
        qgr_display_list_clip(list, 0) != QGR_STATUS_OK ||
        qgr_display_list_fill(list, 0) != QGR_STATUS_OK ||
        qgr_display_list_stroke(list) != QGR_STATUS_OK ||
        qgr_display_list_finish(list) != QGR_STATUS_OK) {
        qgr_display_list_destroy(list);
        return NULL;
    }
    return list;
}

static QgrDisplayList *make_masked_fill(void) {
    QgrDisplayList *list = qgr_display_list_create();
    if (list == NULL) return NULL;
    if (qgr_display_list_rect(list, 0.0, 0.0, 4.0, 4.0) != QGR_STATUS_OK ||
        qgr_display_list_fill(list, 0) != QGR_STATUS_OK ||
        qgr_display_list_begin_soft_mask(list, 1) != QGR_STATUS_OK ||
        qgr_display_list_rect(list, 0.0, 0.0, 2.0, 2.0) != QGR_STATUS_OK ||
        qgr_display_list_fill(list, 0) != QGR_STATUS_OK ||
        qgr_display_list_end_soft_mask(list) != QGR_STATUS_OK ||
        qgr_display_list_rect(list, 0.0, 0.0, 4.0, 4.0) != QGR_STATUS_OK ||
        qgr_display_list_fill(list, 0) != QGR_STATUS_OK ||
        qgr_display_list_finish(list) != QGR_STATUS_OK) {
        qgr_display_list_destroy(list);
        return NULL;
    }
    return list;
}


static int reject_glyphs;

static QwRenderStatus fake_glyphs(void *userdata, void *ctx,
                                  const QgrMatrix *matrix,
                                  const QgrGlyphRun *run) {
    (void)userdata;
    add_event((FakeCtx *)ctx, (run->flags & QGR_GLYPH_RUN_FLAG_DEFER_CLIP)
                                 ? EV_DEFERRED_GLYPHS : EV_GLYPHS);
    CHECK(matrix->e == 7.0 && run->glyph_count == 2u &&
          run->glyphs[1].placement.e == 0.75 &&
          run->glyphs[1].cluster == 14u && run->glyphs[0].glyph_id == 90u,
          "separate command and glyph matrices, cluster and glyph identity");
    CHECK(run->paint_mode == QGR_TEXT_FILL_STROKE_CLIP &&
          run->fill[0] == 0.5 && run->stroke[2] == 0.25 &&
          run->line_width == 0.125 && run->segments[1].xy[1] == 1.0,
          "preserve glyph outline and resolved paint");
    return reject_glyphs ? QW_RENDER_STATUS_ERR_OUT_OF_MEMORY
                         : QW_RENDER_STATUS_OK;
}

static void test_glyph_dispatch(void) {
    QgrDisplayList *list = qgr_display_list_create();
    QgrGlyphSegment segments[] = {
        {QGR_GLYPH_MOVE, {0, 0}}, {QGR_GLYPH_QUAD, {0, 1, 1, 1}},
        {QGR_GLYPH_LINE, {1, 0}}, {QGR_GLYPH_CLOSE, {0}}
    };
    QgrPlacedGlyph glyphs[] = {
        {90, 12, 0, 4, {1,0,0,1,0,0}, 0, 0},
        {90, 14, 0, 4, {1,0,0,1,0.75,0}, 0, 0}
    };
    QgrMatrix matrix = {2,0,0,2,7,8};
    QwRenderGlyphBackend ext;
    QwRenderRequest req;
    QwRenderFrame frame;
    int events[256];
    size_t count = 0u, applied = 42u;
    FakeShared shared = {events, &count, 0};
    FakeCtx existing = {&shared, 0, 4, 4};
    QwRenderBackend v1 = fake_backend;
    v1.userdata = &shared;
    qwrender_request_init(&req);
    req.width = req.height = 4;
    CHECK(list && qgr_display_list_set_transform(list, &matrix) == QGR_STATUS_OK &&
          qgr_display_list_set_fill_color(list, 0.5, 0, 0) == QGR_STATUS_OK &&
          qgr_display_list_set_stroke_color(list, 0, 0, 0.25) == QGR_STATUS_OK &&
          qgr_display_list_set_line_width(list, 0.125) == QGR_STATUS_OK &&
          qgr_display_list_draw_glyphs(list, segments, 4, glyphs, 2,
              QGR_TEXT_FILL_STROKE_CLIP) == QGR_STATUS_OK &&
          qgr_display_list_finish(list) == QGR_STATUS_OK, "make glyph list");
    segments[1].xy[1] = 5.0;
    glyphs[1].cluster = 99u;
    CHECK(qwrender_backend_register(&v1) == QW_RENDER_STATUS_OK,
          "register original backend");
    CHECK(qwrender_graphics(list, &req, &frame) == QW_RENDER_STATUS_ERR_UNSUPPORTED &&
          !frame.pixels && !count, "reject unsupported glyphs before opening");
    qwrender_backend_unregister(&v1);
    ext.base = v1;
    ext.base.abi_version = QW_RENDER_GLYPH_BACKEND_ABI_VERSION;
    ext.draw_glyphs = fake_glyphs;
    CHECK(qwrender_backend_register(&ext.base) == QW_RENDER_STATUS_ERR_INVALID_ARGUMENT,
          "reject short extended backend");
    ext.base.struct_size = sizeof(ext);
    ext.draw_glyphs = NULL;
    CHECK(qwrender_backend_register(&ext.base) == QW_RENDER_STATUS_ERR_INVALID_ARGUMENT,
          "reject missing glyph callback");
    ext.draw_glyphs = fake_glyphs;
    CHECK(qwrender_backend_register(&ext.base) == QW_RENDER_STATUS_OK,
          "register glyph backend");
    CHECK(qwrender_graphics(list, &req, &frame) == QW_RENDER_STATUS_OK &&
          frame.pixels && frame.ops_applied == 1u && count == 3u &&
          events[0] == EV_OPEN && events[1] == EV_GLYPHS && events[2] == EV_FINISH,
          "dispatch one run containing two glyphs");
    qwrender_frame_free(&frame);
    count = 0u;
    CHECK(qwrender_graphics_existing(&ext.base, &existing, list, &applied) ==
              QW_RENDER_STATUS_OK && count == 1u && events[0] == EV_GLYPHS &&
          applied == 1u, "existing context uses the same glyph dispatcher");
    count = 0u;
    reject_glyphs = 1;
    CHECK(qwrender_graphics(list, &req, &frame) == QW_RENDER_STATUS_ERR_OUT_OF_MEMORY &&
          !frame.pixels && count == 3u && events[2] == EV_DISPOSE,
          "glyph failure disposes the frame without publishing");
    count = 0u;
    CHECK(qwrender_graphics_existing(&ext.base, &existing, list, &applied) ==
              QW_RENDER_STATUS_ERR_OUT_OF_MEMORY && count == 1u && !applied,
          "caller retains failed existing context");
    reject_glyphs = 0;
    {
        QgrDisplayList *split = qgr_display_list_create();
        segments[1].xy[1] = 1.0;
        glyphs[1].cluster = 14u;
        CHECK(split &&
              qgr_display_list_set_transform(split, &matrix) == QGR_STATUS_OK &&
              qgr_display_list_set_fill_color(split, 0.5, 0, 0) == QGR_STATUS_OK &&
              qgr_display_list_set_stroke_color(split, 0, 0, 0.25) == QGR_STATUS_OK &&
              qgr_display_list_set_line_width(split, 0.125) == QGR_STATUS_OK &&
              qgr_display_list_draw_glyphs_ex(split, segments, 4, glyphs, 2,
                  QGR_TEXT_FILL_STROKE_CLIP, QGR_GLYPH_RUN_FLAG_DEFER_CLIP) ==
                  QGR_STATUS_OK &&
              qgr_display_list_draw_glyphs(split, segments, 4, glyphs, 2,
                  QGR_TEXT_FILL_STROKE_CLIP) == QGR_STATUS_OK &&
              qgr_display_list_finish(split) == QGR_STATUS_OK,
              "build two runs with one deferred clip");
        count = 0u;
        CHECK(qwrender_graphics(split, &req, &frame) == QW_RENDER_STATUS_OK &&
              frame.ops_applied == 2u && count == 4u &&
              events[0] == EV_OPEN && events[1] == EV_DEFERRED_GLYPHS &&
              events[2] == EV_GLYPHS && events[3] == EV_FINISH,
              "new target receives the clip boundary");
        qwrender_frame_free(&frame);
        count = 0u;
        CHECK(qwrender_graphics_existing(&ext.base, &existing, split, &applied) ==
                  QW_RENDER_STATUS_OK && applied == 2u && count == 2u &&
              events[0] == EV_DEFERRED_GLYPHS && events[1] == EV_GLYPHS,
              "existing target receives the same clip boundary");
        qgr_display_list_destroy(split);
    }
    qwrender_backend_unregister(&ext.base);
    qgr_display_list_destroy(list);
}

int main(void) {
    QgrDisplayList *clip_list = make_clip_fill_stroke();
    QgrDisplayList *mask_list = make_masked_fill();
    QwRenderRequest request;
    QwRenderFrame frame;
    QwRenderStats stats;
    QwRenderStats before_existing, after_existing;
    void *manual_ctx = NULL;
    size_t existing_ops = 0u;
    int events[256];
    size_t event_count = 0u;
    FakeShared shared;
    uint8_t sentinel = 0x5Au;

    CHECK(clip_list != NULL && mask_list != NULL, "build valid Graphics lists");
    if (clip_list == NULL || mask_list == NULL) return 1;
    memset(&shared, 0, sizeof(shared));
    shared.events = events;
    shared.event_count = &event_count;
    fake_backend.userdata = &shared;
    second_backend.userdata = &shared;
    qwrender_request_init(&request);
    request.width = 4;
    request.height = 4;
    CHECK(request.struct_size == sizeof(request) && request.scale == 1.0 &&
              request.background == 0xFFFFFFFFu,
          "request defaults");
    CHECK(qwrender_backend_register(NULL) ==
              QW_RENDER_STATUS_ERR_INVALID_ARGUMENT,
          "NULL backend rejected");

    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    frame.bytes = 123u;
    CHECK(qwrender_graphics(clip_list, &request, &frame) ==
              QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE,
          "no backend fails explicitly");
    CHECK(frame.pixels == NULL && frame.bytes == 0u &&
              frame.struct_size == 0u,
          "unavailable backend clears stale frame");
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = sizeof(stats);
    CHECK(qwrender_stats_get(&stats) == QW_RENDER_STATUS_OK &&
              stats.calls == 1u && stats.backend_calls == 0u &&
              stats.unavailable == 1u,
          "unavailable call recorded without backend dispatch");

    CHECK(qwrender_backend_register(&fake_backend) == QW_RENDER_STATUS_OK,
          "register fake backend");
    CHECK(qwrender_backend_register(&fake_backend) == QW_RENDER_STATUS_OK,
          "idempotent registration");
    CHECK(qwrender_backend_register(&second_backend) ==
              QW_RENDER_STATUS_ERR_BACKEND_BUSY,
          "second active backend rejected");
    CHECK(qwrender_backend_available() == 1 &&
              strcmp(qwrender_backend_name(), "fake-raster") == 0,
          "active backend reported");
    event_count = 0u;
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(clip_list, &request, &frame) ==
              QW_RENDER_STATUS_OK,
          "generic Render succeeds");
    CHECK(event_count == 7u && events[0] == EV_OPEN &&
              events[1] == EV_RECT && events[2] == EV_FILL &&
              events[3] == EV_STROKE && events[4] == EV_CLIP &&
              events[5] == EV_RESET && events[6] == EV_FINISH,
          "deferred clip and shared fill/stroke ordering preserved");
    CHECK(frame.struct_size == sizeof(frame) && frame.width == 4 &&
              frame.height == 4 && frame.bytes == 64u &&
              frame.pixels != NULL && frame.ops_applied == 4u &&
              frame.ops_skipped == 0u && frame.backend_id == 7u &&
              strcmp(frame.backend_name, "fake-raster") == 0 &&
              frame.dispatch_id == 2u,
          "successful frame reports pixels and actual backend path");
    qwrender_frame_free(&frame);
    CHECK(frame.pixels == NULL && frame.bytes == 0u, "frame free clears output");

    /* Advanced entry replays into an already-open backend context only. */
    event_count = 0u;
    memset(&before_existing, 0, sizeof(before_existing));
    before_existing.struct_size = sizeof(before_existing);
    CHECK(qwrender_stats_get(&before_existing) == QW_RENDER_STATUS_OK &&
              fake_open(&shared, clip_list, &request, &manual_ctx) ==
                  QW_RENDER_STATUS_OK &&
              manual_ctx != NULL,
          "open backend context manually");
    CHECK(qwrender_graphics_existing(&fake_backend, manual_ctx, clip_list,
                                      &existing_ops) == QW_RENDER_STATUS_OK &&
              existing_ops == 4u,
          "existing context entry reports applied command count");
    CHECK(event_count == 6u && events[0] == EV_OPEN &&
              events[1] == EV_RECT && events[2] == EV_FILL &&
              events[3] == EV_STROKE && events[4] == EV_CLIP &&
              events[5] == EV_RESET,
          "existing context entry walks commands without finish");
    memset(&after_existing, 0, sizeof(after_existing));
    after_existing.struct_size = sizeof(after_existing);
    CHECK(qwrender_stats_get(&after_existing) == QW_RENDER_STATUS_OK &&
              memcmp(&before_existing, &after_existing,
                     sizeof(before_existing)) == 0,
          "existing context entry leaves dispatch stats unchanged");
    fake_dispose(&shared, manual_ctx);
    CHECK(event_count == 7u && events[6] == EV_DISPOSE,
          "existing context remains caller-owned for dispose");
    CHECK(qwrender_graphics_existing(&fake_backend, NULL, clip_list,
                                      &existing_ops) ==
              QW_RENDER_STATUS_ERR_INVALID_ARGUMENT &&
              existing_ops == 0u,
          "existing context entry rejects NULL context and clears out count");

    event_count = 0u;
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(mask_list, &request, &frame) ==
              QW_RENDER_STATUS_OK,
          "soft-mask list renders recursively");
    CHECK(event_count == 13u && events[0] == EV_OPEN &&
              events[1] == EV_RECT && events[2] == EV_FILL &&
              events[3] == EV_RESET && events[4] == EV_MASK_OPEN &&
              events[5] == EV_RECT && events[6] == EV_FILL &&
              events[7] == EV_RESET && events[8] == EV_MASK_COMMIT &&
              events[9] == EV_RECT && events[10] == EV_FILL &&
              events[11] == EV_RESET && events[12] == EV_FINISH,
          "soft-mask child replays before mask commit and parent tail");
    qwrender_frame_free(&frame);

    /* Backend open occurs before any command; inject failure after open. */
    event_count = 0u;
    shared.fail_mask_open = 1;
    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    CHECK(qwrender_graphics(mask_list, &request, &frame) ==
              QW_RENDER_STATUS_ERR_OUT_OF_MEMORY,
          "backend failure propagates");
    CHECK(frame.pixels == NULL && frame.bytes == 0u,
          "backend failure never returns partial or stale frame");
    shared.fail_mask_open = 0;

    memset(&stats, 0, sizeof(stats));
    stats.struct_size = sizeof(stats);
    CHECK(qwrender_stats_get(&stats) == QW_RENDER_STATUS_OK &&
              stats.calls == 4u && stats.backend_calls == 3u &&
              stats.succeeded == 2u && stats.failed == 1u &&
              stats.last_backend_id == 7u &&
              strcmp(stats.last_backend_name, "fake-raster") == 0 &&
              stats.last_dispatch_id == 4u,
          "per-thread stats count dispatch and failures");
    qwrender_backend_unregister(&second_backend);
    CHECK(qwrender_backend_available() == 1, "wrong unregister ignored");
    qwrender_backend_unregister(&fake_backend);
    CHECK(qwrender_backend_available() == 0, "matching unregister disconnects");
    memset(&frame, 0, sizeof(frame));
    frame.pixels = &sentinel;
    CHECK(qwrender_graphics(clip_list, &request, &frame) ==
              QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE &&
              frame.pixels == NULL,
          "disconnected backend fails without stale frame");
    CHECK(qwrender_backend_register(&fake_backend) == QW_RENDER_STATUS_OK,
          "backend can be registered again");
    memset(&frame, 0, sizeof(frame));
    CHECK(qwrender_graphics(clip_list, &request, &frame) ==
              QW_RENDER_STATUS_OK &&
              frame.pixels != NULL,
          "reconnected backend renders a fresh frame");
    qwrender_frame_free(&frame);
    qwrender_backend_unregister(&fake_backend);

    CHECK(qwrender_graphics(NULL, &request, &frame) ==
              QW_RENDER_STATUS_ERR_INVALID_ARGUMENT,
          "NULL list rejected");
    request.width = 0;
    CHECK(qwrender_graphics(clip_list, &request, &frame) ==
              QW_RENDER_STATUS_ERR_INVALID_ARGUMENT,
          "zero width rejected");
    test_glyph_dispatch();
    qgr_display_list_destroy(clip_list);
    qgr_display_list_destroy(mask_list);
    printf("quirewise_render_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
