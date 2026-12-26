#include "quirewise/render/render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#define QWRENDER_TLS __declspec(thread)
#else
#define QWRENDER_TLS _Thread_local
#endif

static const QwRenderBackend *qw_active_backend;
static QWRENDER_TLS QwRenderStats qw_stats;

static void copy_name(char out[32], const char *name) {
    size_t i = 0u;
    if (out == NULL) return;
    if (name != NULL) {
        while (i + 1u < 32u && name[i] != '\0') {
            out[i] = name[i];
            ++i;
        }
    }
    out[i] = '\0';
}

static void clear_frame(QwRenderFrame *frame) {
    if (frame == NULL) return;
    memset(frame, 0, sizeof(*frame));
}

static int backend_valid(const QwRenderBackend *backend) {
    if (backend == NULL) return 0;
    if (backend->abi_version == QW_RENDER_PATTERN_BACKEND_ABI_VERSION) {
        const QwRenderPatternBackend *extended =
            (const QwRenderPatternBackend *)backend;
        if (backend->struct_size != sizeof(QwRenderPatternBackend) ||
            extended->glyph.draw_glyphs == NULL ||
            extended->draw_pattern == NULL ||
            extended->max_pattern_depth == 0u ||
            extended->max_pattern_work == 0u)
            return 0;
    } else if (backend->abi_version == QW_RENDER_GLYPH_BACKEND_ABI_VERSION) {
        if (backend->struct_size != sizeof(QwRenderGlyphBackend) ||
            ((const QwRenderGlyphBackend *)backend)->draw_glyphs == NULL)
            return 0;
    } else if (backend->abi_version != QW_RENDER_BACKEND_ABI_VERSION ||
               backend->struct_size != sizeof(QwRenderBackend)) {
        return 0;
    }
    if (backend->id == 0u || backend->name == NULL ||
        backend->name[0] == '\0' || backend->max_group_depth == 0u ||
        backend->max_soft_mask_depth == 0u ||
        backend->open == NULL || backend->finish == NULL ||
        backend->dispose == NULL || backend->cancelled == NULL ||
        backend->save_state == NULL || backend->restore_state == NULL ||
        backend->move_to == NULL || backend->line_to == NULL ||
        backend->curve_to == NULL || backend->close_path == NULL ||
        backend->rect == NULL || backend->fill == NULL ||
        backend->stroke == NULL || backend->clip == NULL ||
        backend->reset_path == NULL || backend->draw_image == NULL ||
        backend->draw_gradient == NULL || backend->draw_mesh == NULL ||
        backend->group_begin == NULL || backend->group_end == NULL ||
        backend->mask_open == NULL || backend->mask_commit == NULL ||
        backend->mask_abort == NULL)
        return 0;
    return 1;
}

static int request_valid(const QwRenderRequest *request,
                         QwRenderStatus *out_status) {
    if (request == NULL || request->struct_size != sizeof(*request)) {
        *out_status = QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
        return 0;
    }
    if (request->width <= 0 || request->height <= 0 ||
        !isfinite(request->scale) || request->scale <= 0.0 ||
        !isfinite(request->origin_x) || !isfinite(request->origin_y)) {
        *out_status = QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
        return 0;
    }
    if ((size_t)request->width > SIZE_MAX / (size_t)request->height) {
        *out_status = QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
        return 0;
    }
    {
        size_t pixels = (size_t)request->width * (size_t)request->height;
        if (pixels > SIZE_MAX / 4u ||
            (request->max_pixels != 0u && pixels > request->max_pixels)) {
            *out_status = QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
            return 0;
        }
    }
    *out_status = QW_RENDER_STATUS_OK;
    return 1;
}

static int command_supported(uint32_t kind) {
    return kind >= QGR_COMMAND_MOVE_TO && kind <= QGR_COMMAND_STROKE_PATTERN;
}

static int backend_has_glyphs(const QwRenderBackend *backend) {
    return backend->abi_version == QW_RENDER_GLYPH_BACKEND_ABI_VERSION ||
           backend->abi_version == QW_RENDER_PATTERN_BACKEND_ABI_VERSION;
}

static int backend_has_patterns(const QwRenderBackend *backend) {
    return backend->abi_version == QW_RENDER_PATTERN_BACKEND_ABI_VERSION;
}

static int pattern_descriptor_supported(const QgrPatternResource *pattern) {
    if (pattern == NULL || pattern->content == NULL) return 0;
    if (!isfinite(pattern->bbox[0]) || !isfinite(pattern->bbox[1]) ||
        !isfinite(pattern->bbox[2]) || !isfinite(pattern->bbox[3]) ||
        !(pattern->bbox[2] > pattern->bbox[0]) ||
        !(pattern->bbox[3] > pattern->bbox[1])) {
        return 0;
    }
    if (!isfinite(pattern->xstep) || !isfinite(pattern->ystep) ||
        pattern->xstep == 0.0 || pattern->ystep == 0.0) {
        return 0;
    }
    /* The bitmap Raster replay supports the same non-overlapping cells as
       the existing CPU pattern executor. Overlap is an invalid step here. */
    if (fabs(pattern->xstep) < pattern->bbox[2] - pattern->bbox[0] ||
        fabs(pattern->ystep) < pattern->bbox[3] - pattern->bbox[1]) {
        return 0;
    }
    if (!isfinite(pattern->matrix.a) || !isfinite(pattern->matrix.b) ||
        !isfinite(pattern->matrix.c) || !isfinite(pattern->matrix.d) ||
        !isfinite(pattern->matrix.e) || !isfinite(pattern->matrix.f)) {
        return 0;
    }
    if (pattern->has_matrix != 0 && pattern->has_matrix != 1) return 0;
    if (pattern->paint_type != (int)QGR_PATTERN_COLORED &&
        pattern->paint_type != (int)QGR_PATTERN_UNCOLORED) {
        return 0;
    }
    return 1;
}

typedef struct QwPatternPreflight {
    const QgrDisplayList *stack[QGR_DISPLAY_LIST_MAX_PATTERN_DEPTH + 1u];
    size_t work;
} QwPatternPreflight;

static QwRenderStatus graphics_preflight_list(
    const QgrDisplayList *graphics, const QwRenderBackend *backend,
    size_t depth, QwPatternPreflight *state) {
    size_t count = qgr_display_list_command_count(graphics);
    size_t i;
    uint32_t mask_depth = 0u;
    uint32_t group_depth = 0u;
    if (depth > QGR_DISPLAY_LIST_MAX_PATTERN_DEPTH)
        return QW_RENDER_STATUS_ERR_UNSUPPORTED;
    for (i = 0u; i < depth; ++i) {
        if (state->stack[i] == graphics)
            return QW_RENDER_STATUS_ERR_UNSUPPORTED;
    }
    state->stack[depth] = graphics;
    for (i = 0u; i < count; ++i) {
        const QgrDisplayCommand *command =
            qgr_display_list_command_at(graphics, i);
        if (command == NULL || !command_supported(command->kind))
            return QW_RENDER_STATUS_ERR_UNSUPPORTED;
        if (command->kind == QGR_COMMAND_DRAW_GLYPHS &&
            (!backend_has_glyphs(backend) ||
             command->data.glyph_run == NULL))
            return QW_RENDER_STATUS_ERR_UNSUPPORTED;
        if (command->kind == QGR_COMMAND_DRAW_GRADIENT &&
            qgr_display_list_gradient_at(
                graphics, command->data.gradient.gradient_index) == NULL)
            return QW_RENDER_STATUS_ERR_UNSUPPORTED;
        if (command->kind == QGR_COMMAND_DRAW_MESH &&
            qgr_display_list_mesh_at(
                graphics, command->data.mesh.mesh_index) == NULL)
            return QW_RENDER_STATUS_ERR_UNSUPPORTED;
        if (command->kind == QGR_COMMAND_FILL_PATTERN ||
            command->kind == QGR_COMMAND_STROKE_PATTERN) {
            const QgrPatternResource *pattern;
            const QwRenderPatternBackend *extended;
            size_t content_count;
            QwRenderStatus nested;
            if (!backend_has_patterns(backend))
                return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            extended = (const QwRenderPatternBackend *)backend;
            pattern = qgr_display_list_pattern_at(
                graphics, command->data.pattern.pattern_index);
            if (!pattern_descriptor_supported(pattern) ||
                !qgr_display_list_is_finished(pattern->content))
                return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            if (depth + 1u > (size_t)extended->max_pattern_depth ||
                depth + 1u > QGR_DISPLAY_LIST_MAX_PATTERN_DEPTH)
                return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            content_count = qgr_display_list_command_count(pattern->content);
            if (state->work > extended->max_pattern_work ||
                content_count >
                    extended->max_pattern_work - state->work)
                return QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
            state->work += content_count;
            nested = graphics_preflight_list(pattern->content, backend,
                                             depth + 1u, state);
            if (nested != QW_RENDER_STATUS_OK) return nested;
        }
        if (command->kind == QGR_COMMAND_SOFT_MASK_BEGIN) {
            if (mask_depth >= backend->max_soft_mask_depth)
                return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            ++mask_depth;
        } else if (command->kind == QGR_COMMAND_SOFT_MASK_END) {
            if (mask_depth == 0u) return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            --mask_depth;
        } else if (command->kind == QGR_COMMAND_GROUP_BEGIN) {
            if (group_depth >= backend->max_group_depth)
                return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            ++group_depth;
        } else if (command->kind == QGR_COMMAND_GROUP_END) {
            if (group_depth == 0u) return QW_RENDER_STATUS_ERR_UNSUPPORTED;
            --group_depth;
        }
    }
    if (mask_depth != 0u || group_depth != 0u)
        return QW_RENDER_STATUS_ERR_UNSUPPORTED;
    return QW_RENDER_STATUS_OK;
}

static QwRenderStatus graphics_preflight(const QgrDisplayList *graphics,
                                         const QwRenderBackend *backend) {
    QwPatternPreflight state;
    memset(&state, 0, sizeof(state));
    return graphics_preflight_list(graphics, backend, 0u, &state);
}

static int command_is_fill(uint32_t kind) {
    return kind == QGR_COMMAND_FILL || kind == QGR_COMMAND_FILL_PATTERN;
}

static int command_is_stroke(uint32_t kind) {
    return kind == QGR_COMMAND_STROKE || kind == QGR_COMMAND_STROKE_PATTERN;
}

/*
 * The ordering below is intentional and matches the legacy PDF Raster
 * executor: W/W* clipping takes effect after a directly following painted
 * path and a B/B* pair shares the original path. Keeping this sequence in
 * Render is what makes backend scheduling byte-comparable with the old CPU
 * route.
 */
static QwRenderStatus replay_range(const QwRenderBackend *backend, void *ctx,
                                   const QgrDisplayList *graphics, size_t begin,
                                   size_t end) {
    QgrMatrix pending_matrix;
    int pending_rule = 0;
    int has_pending_clip = 0;
    size_t i;
    QwRenderStatus result = QW_RENDER_STATUS_OK;
    void *userdata = backend->userdata;

    memset(&pending_matrix, 0, sizeof(pending_matrix));
    for (i = begin; i < end; ++i) {
        const QgrDisplayCommand *command =
            qgr_display_list_command_at(graphics, i);
        const QgrMatrix *matrix;
        QwRenderStatus status;
        if (command == NULL) {
            result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
            break;
        }
        matrix = &command->matrix;
        if (backend->cancelled(backend->userdata, ctx)) {
            result = QW_RENDER_STATUS_ERR_CANCELLED;
            break;
        }
        switch (command->kind) {
        case QGR_COMMAND_SOFT_MASK_BEGIN: {
            size_t mask_end = i + 1u;
            uint32_t mask_depth = 1u;
            void *mask_ctx = NULL;
            QwRenderStatus mask_status;
            int luminosity = command->data.soft_mask.luminosity ? 1 : 0;
            if (has_pending_clip) {
                result = backend->clip(userdata, ctx, &pending_matrix,
                                       pending_rule);
                has_pending_clip = 0;
                if (result != QW_RENDER_STATUS_OK) break;
                result = backend->reset_path(userdata, ctx);
                if (result != QW_RENDER_STATUS_OK) break;
            }
            while (mask_end < end && mask_depth > 0u) {
                const QgrDisplayCommand *inner =
                    qgr_display_list_command_at(graphics, mask_end);
                if (inner == NULL) {
                    result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
                    break;
                }
                if (inner->kind == QGR_COMMAND_SOFT_MASK_BEGIN) {
                    ++mask_depth;
                } else if (inner->kind == QGR_COMMAND_SOFT_MASK_END) {
                    --mask_depth;
                }
                if (mask_depth == 0u) break;
                ++mask_end;
            }
            if (result != QW_RENDER_STATUS_OK) break;
            if (mask_end >= end) {
                result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
                break;
            }
            if (backend->cancelled(userdata, ctx)) {
                result = QW_RENDER_STATUS_ERR_CANCELLED;
                break;
            }
            status = backend->mask_open(userdata, ctx, &mask_ctx);
            if (status != QW_RENDER_STATUS_OK) {
                result = status;
                break;
            }
            mask_status = replay_range(backend, mask_ctx, graphics, i + 1u,
                                       mask_end);
            if (mask_status != QW_RENDER_STATUS_OK) {
                backend->mask_abort(userdata, mask_ctx);
                result = mask_status;
                break;
            }
            if (backend->cancelled(userdata, ctx) ||
                backend->cancelled(userdata, mask_ctx)) {
                backend->mask_abort(userdata, mask_ctx);
                result = QW_RENDER_STATUS_ERR_CANCELLED;
                break;
            }
            status = backend->mask_commit(userdata, ctx, mask_ctx,
                                          luminosity);
            if (status != QW_RENDER_STATUS_OK) {
                result = status;
                break;
            }
            i = mask_end;
            break;
        }
        case QGR_COMMAND_SOFT_MASK_END:
            break;
        case QGR_COMMAND_GROUP_BEGIN:
            result = backend->group_begin(
                userdata, ctx, command->data.group.isolated,
                command->data.group.knockout,
                command->data.group.fill_alpha,
                command->data.group.stroke_alpha,
                command->data.group.blend_mode);
            break;
        case QGR_COMMAND_GROUP_END:
            result = backend->group_end(userdata, ctx);
            break;
        case QGR_COMMAND_SAVE:
            result = backend->save_state(userdata, ctx);
            break;
        case QGR_COMMAND_RESTORE:
            result = backend->restore_state(userdata, ctx);
            break;
        case QGR_COMMAND_MOVE_TO:
            result = backend->move_to(userdata, ctx, matrix,
                                      command->data.point.x,
                                      command->data.point.y);
            break;
        case QGR_COMMAND_LINE_TO:
            result = backend->line_to(userdata, ctx, matrix,
                                      command->data.point.x,
                                      command->data.point.y);
            break;
        case QGR_COMMAND_CURVE_TO:
            result = backend->curve_to(
                userdata, ctx, matrix,
                command->data.curve.x1, command->data.curve.y1,
                command->data.curve.x2, command->data.curve.y2,
                command->data.curve.x3, command->data.curve.y3);
            break;
        case QGR_COMMAND_CLOSE_PATH:
            result = backend->close_path(userdata, ctx);
            break;
        case QGR_COMMAND_RECT:
            result = backend->rect(userdata, ctx, matrix,
                                   command->data.rect.x,
                                   command->data.rect.y,
                                   command->data.rect.width,
                                   command->data.rect.height);
            break;
        case QGR_COMMAND_FILL: {
            double rgb[3];
            rgb[0] = command->data.fill.r;
            rgb[1] = command->data.fill.g;
            rgb[2] = command->data.fill.b;
            result = backend->fill(userdata, ctx, matrix,
                                   command->data.fill.rule, rgb,
                                   command->data.fill.alpha,
                                   command->data.fill.blend_mode);
            break;
        }
        case QGR_COMMAND_STROKE: {
            double rgb[3];
            rgb[0] = command->data.stroke.r;
            rgb[1] = command->data.stroke.g;
            rgb[2] = command->data.stroke.b;
            result = backend->stroke(userdata, ctx, matrix,
                                     command->data.stroke.width, rgb,
                                     command->data.stroke.alpha,
                                     command->data.stroke.blend_mode);
            break;
        }
        case QGR_COMMAND_CLIP:
            pending_matrix = command->matrix;
            pending_rule = command->data.clip.rule;
            has_pending_clip = 1;
            break;
        case QGR_COMMAND_END_PATH:
            result = backend->reset_path(userdata, ctx);
            break;
        case QGR_COMMAND_DRAW_IMAGE:
            result = backend->draw_image(
                userdata, ctx, matrix, command->data.image.image_index,
                command->data.image.x, command->data.image.y,
                command->data.image.width, command->data.image.height,
                command->data.image.alpha, command->data.image.blend_mode);
            break;
        case QGR_COMMAND_DRAW_GRADIENT: {
            const QgrGradientResource *gradient =
                qgr_display_list_gradient_at(
                    graphics, command->data.gradient.gradient_index);
            if (gradient == NULL) {
                result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
            } else {
                result = backend->draw_gradient(
                    userdata, ctx, matrix, gradient,
                    command->data.gradient.alpha,
                    command->data.gradient.blend_mode);
            }
            break;
        }
        case QGR_COMMAND_DRAW_GLYPHS: {
            const QwRenderGlyphBackend *extended =
                (const QwRenderGlyphBackend *)backend;
            result = extended->draw_glyphs(userdata, ctx, matrix,
                                           command->data.glyph_run);
            break;
        }
        case QGR_COMMAND_FILL_PATTERN:
        case QGR_COMMAND_STROKE_PATTERN: {
            const QwRenderPatternBackend *extended =
                (const QwRenderPatternBackend *)backend;
            const QgrPatternResource *pattern =
                qgr_display_list_pattern_at(
                    graphics, command->data.pattern.pattern_index);
            QgrPatternPaint paint;
            if (backend->abi_version !=
                    QW_RENDER_PATTERN_BACKEND_ABI_VERSION ||
                pattern == NULL) {
                result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
                break;
            }
            memset(&paint, 0, sizeof(paint));
            paint.pattern_index = command->data.pattern.pattern_index;
            paint.paint_op = command->kind == QGR_COMMAND_FILL_PATTERN
                                 ? (int)QGR_PATTERN_PAINT_FILL
                                 : (int)QGR_PATTERN_PAINT_STROKE;
            paint.rule = command->data.pattern.rule;
            paint.color[0] = command->data.pattern.r;
            paint.color[1] = command->data.pattern.g;
            paint.color[2] = command->data.pattern.b;
            paint.alpha = command->data.pattern.alpha;
            paint.line_width = command->data.pattern.width;
            paint.blend_mode = command->data.pattern.blend_mode;
            result = extended->draw_pattern(userdata, ctx, matrix, pattern,
                                            &paint);
            break;
        }
        case QGR_COMMAND_DRAW_MESH: {
            const QgrMeshResource *mesh = qgr_display_list_mesh_at(
                graphics, command->data.mesh.mesh_index);
            if (mesh == NULL) {
                result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
            } else {
                result = backend->draw_mesh(
                    userdata, ctx, matrix, mesh,
                    command->data.mesh.alpha,
                    command->data.mesh.blend_mode);
            }
            break;
        }
        default:
            result = QW_RENDER_STATUS_ERR_UNSUPPORTED;
            break;
        }
        if (result != QW_RENDER_STATUS_OK) break;
        if (command->kind == QGR_COMMAND_CLIP ||
            command_is_fill(command->kind) ||
            command_is_stroke(command->kind)) {
            const QgrDisplayCommand *next =
                i + 1u < end
                    ? qgr_display_list_command_at(graphics, i + 1u)
                    : NULL;
            if (next != NULL &&
                ((command->kind == QGR_COMMAND_CLIP &&
                  command_is_fill(next->kind)) ||
                 (!command_is_stroke(command->kind) &&
                  command_is_stroke(next->kind))))
                continue;
            if (has_pending_clip) {
                result = backend->clip(userdata, ctx, &pending_matrix,
                                       pending_rule);
                has_pending_clip = 0;
                if (result != QW_RENDER_STATUS_OK) break;
            }
            result = backend->reset_path(userdata, ctx);
            if (result != QW_RENDER_STATUS_OK) break;
        }
    }
    if (result == QW_RENDER_STATUS_OK &&
        backend->cancelled(backend->userdata, ctx))
        result = QW_RENDER_STATUS_ERR_CANCELLED;
    return result;
}

void qwrender_request_init(QwRenderRequest *request) {
    if (request == NULL) return;
    memset(request, 0, sizeof(*request));
    request->struct_size = sizeof(*request);
    request->scale = 1.0;
    request->background = 0xFFFFFFFFu;
}

void qwrender_frame_free(QwRenderFrame *frame) {
    if (frame == NULL) return;
    free(frame->pixels);
    memset(frame, 0, sizeof(*frame));
}

QwRenderStatus qwrender_backend_register(const QwRenderBackend *backend) {
    if (!backend_valid(backend))
        return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    if (qw_active_backend != NULL && qw_active_backend != backend)
        return QW_RENDER_STATUS_ERR_BACKEND_BUSY;
    qw_active_backend = backend;
    return QW_RENDER_STATUS_OK;
}

void qwrender_backend_unregister(const QwRenderBackend *backend) {
    if (backend != NULL && qw_active_backend == backend)
        qw_active_backend = NULL;
}

int qwrender_backend_available(void) {
    return qw_active_backend != NULL ? 1 : 0;
}

const char *qwrender_backend_name(void) {
    return qw_active_backend != NULL ? qw_active_backend->name : NULL;
}

QwRenderStatus qwrender_graphics(const QgrDisplayList *graphics,
                                 const QwRenderRequest *request,
                                 QwRenderFrame *out_frame) {
    const QwRenderBackend *backend;
    QwRenderStatus status;
    QwRenderFrame frame;
    void *ctx = NULL;
    uint64_t dispatch_id;
    size_t command_count;

    if (out_frame == NULL) return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    clear_frame(out_frame);
    if (graphics == NULL || request == NULL ||
        !qgr_display_list_is_finished(graphics))
        return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    if (!request_valid(request, &status)) return status;

    ++qw_stats.calls;
    dispatch_id = qw_stats.calls;
    backend = qw_active_backend;
    if (backend == NULL) {
        ++qw_stats.unavailable;
        return QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE;
    }
    status = graphics_preflight(graphics, backend);
    if (status != QW_RENDER_STATUS_OK) {
        ++qw_stats.failed;
        return status;
    }
    command_count = qgr_display_list_command_count(graphics);
    ++qw_stats.backend_calls;
    qw_stats.commands += (uint64_t)command_count;
    qw_stats.last_backend_id = backend->id;
    copy_name(qw_stats.last_backend_name, backend->name);
    qw_stats.last_dispatch_id = dispatch_id;

    status = backend->open(backend->userdata, graphics, request, &ctx);
    if (status != QW_RENDER_STATUS_OK) {
        ++qw_stats.failed;
        return status;
    }
    status = replay_range(backend, ctx, graphics, 0u, command_count);
    if (status == QW_RENDER_STATUS_OK &&
        backend->cancelled(backend->userdata, ctx))
        status = QW_RENDER_STATUS_ERR_CANCELLED;
    if (status != QW_RENDER_STATUS_OK) {
        backend->dispose(backend->userdata, ctx);
        ++qw_stats.failed;
        return status;
    }
    memset(&frame, 0, sizeof(frame));
    frame.struct_size = sizeof(frame);
    status = backend->finish(backend->userdata, ctx, &frame);
    if (status != QW_RENDER_STATUS_OK || frame.pixels == NULL) {
        free(frame.pixels);
        ++qw_stats.failed;
        return status != QW_RENDER_STATUS_OK
                   ? status
                   : QW_RENDER_STATUS_ERR_RESOURCE_LIMIT;
    }
    frame.struct_size = sizeof(frame);
    frame.ops_applied = command_count;
    frame.backend_id = backend->id;
    copy_name(frame.backend_name, backend->name);
    frame.dispatch_id = dispatch_id;
    *out_frame = frame;
    ++qw_stats.succeeded;
    return QW_RENDER_STATUS_OK;
}

QwRenderStatus qwrender_graphics_existing(
    const QwRenderBackend *backend, void *ctx,
    const QgrDisplayList *graphics, size_t *out_ops_applied) {
    QwRenderStatus status;
    size_t command_count;
    if (out_ops_applied != NULL) *out_ops_applied = 0u;
    if (!backend_valid(backend) || ctx == NULL || graphics == NULL ||
        !qgr_display_list_is_finished(graphics))
        return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    status = graphics_preflight(graphics, backend);
    if (status != QW_RENDER_STATUS_OK) return status;
    command_count = qgr_display_list_command_count(graphics);
    status = replay_range(backend, ctx, graphics, 0u, command_count);
    if (status == QW_RENDER_STATUS_OK &&
        backend->cancelled(backend->userdata, ctx))
        status = QW_RENDER_STATUS_ERR_CANCELLED;
    if (status == QW_RENDER_STATUS_OK && out_ops_applied != NULL)
        *out_ops_applied = command_count;
    return status;
}

QwRenderStatus qwrender_stats_get(QwRenderStats *out) {
    if (out == NULL || out->struct_size != sizeof(*out))
        return QW_RENDER_STATUS_ERR_INVALID_ARGUMENT;
    *out = qw_stats;
    out->struct_size = sizeof(*out);
    return QW_RENDER_STATUS_OK;
}

void qwrender_stats_reset(void) {
    memset(&qw_stats, 0, sizeof(qw_stats));
}

uint32_t qwrender_abi_version(void) {
    return QW_RENDER_ABI_VERSION;
}
