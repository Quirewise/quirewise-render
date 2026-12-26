#ifndef QUIREWISE_RENDER_RENDER_H
#define QUIREWISE_RENDER_RENDER_H

/*
 * Quirewise Render - format-independent scheduling of a finished
 * QgrDisplayList to a registered raster backend.
 *
 * This library owns the command walk, ordering, deferred clipping,
 * soft-mask/transparency-group recursion and pattern-resource preflight. It
 * never includes a PDF, view, font, codec or device-private type. The backend
 * owns pixel storage and the drawing primitives; its private context is an
 * opaque void * here.
 *
 * A backend is installed explicitly with qwrender_backend_register(). No
 * implicit fallback or last-frame cache exists: when no backend is
 * registered, qwrender_graphics() returns ERR_BACKEND_UNAVAILABLE and clears
 * the caller's output frame. Registration is process-wide and not
 * thread-safe; finished display lists and rendering calls with a stable
 * registered backend are read-only apart from the backend's own context.
 */

#include "quirewise/graphics/display_list.h"

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(QUIREWISE_RENDER_SHARED)
#if defined(QUIREWISE_RENDER_EXPORTS)
#define QWRENDER_API __declspec(dllexport)
#else
#define QWRENDER_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) && defined(QUIREWISE_RENDER_SHARED)
#define QWRENDER_API __attribute__((visibility("default")))
#else
#define QWRENDER_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define QW_RENDER_VERSION_STRING "0.1.0"
#define QW_RENDER_ABI_VERSION 1u
#define QW_RENDER_BACKEND_ABI_VERSION 1u

typedef enum QwRenderStatus {
    QW_RENDER_STATUS_OK = 0,
    QW_RENDER_STATUS_ERR_INVALID_ARGUMENT = 1,
    QW_RENDER_STATUS_ERR_OUT_OF_MEMORY = 2,
    QW_RENDER_STATUS_ERR_RESOURCE_LIMIT = 3,
    QW_RENDER_STATUS_ERR_UNSUPPORTED = 4,
    QW_RENDER_STATUS_ERR_CANCELLED = 5,
    QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE = 6,
    QW_RENDER_STATUS_ERR_BACKEND_BUSY = 7
} QwRenderStatus;

/*
 * Device request. Coordinates use the Graphics convention
 *   device_x = (graphics_x - origin_x) * scale
 *   device_y = (origin_y - graphics_y) * scale
 * and the output is top-down RGBA8. background is 0xAABBGGRR and defaults to
 * opaque white. max_pixels == 0 means the backend's default budget.
 */
typedef struct QwRenderRequest {
    size_t struct_size;
    int width;
    int height;
    double scale;
    double origin_x;
    double origin_y;
    uint32_t background;
    size_t max_pixels;
} QwRenderRequest;

/*
 * Owned output frame. pixels is allocated by the backend and released with
 * qwrender_frame_free(). backend_id/name and dispatch_id identify the actual
 * scheduling path for this call. ops_applied counts the finished list's
 * commands on success (including nested soft-mask scope commands).
 * ops_skipped is backend-reported skipped draw work (for example a decode
 * failure inside a soft mask); complete pages report zero, and a backend
 * failure returns no frame.
 */
typedef struct QwRenderFrame {
    size_t struct_size;
    uint8_t *pixels;
    int width;
    int height;
    size_t bytes;
    size_t ops_applied;
    size_t ops_skipped;
    uint32_t backend_id;
    char backend_name[32];
    uint64_t dispatch_id;
} QwRenderFrame;

/*
 * Per-thread dispatch observations. calls counts valid graphics/request
 * calls, including calls rejected because no backend was registered.
 * backend_calls counts actual backend open/dispatch invocations.
 * commands is the top-level command count handed to the backend.
 */
typedef struct QwRenderStats {
    size_t struct_size;
    uint64_t calls;
    uint64_t backend_calls;
    uint64_t succeeded;
    uint64_t failed;
    uint64_t unavailable;
    uint64_t commands;
    uint32_t last_backend_id;
    uint32_t reserved;
    char last_backend_name[32];
    uint64_t last_dispatch_id;
} QwRenderStats;

/*
 * Backend contract. Every required callback is non-NULL. open() creates ctx
 * and the device buffer. finish() consumes ctx in every outcome: on success
 * it transfers ownership of the buffer to out_frame, and on failure it must
 * still release ctx and any partial buffer. dispose() releases ctx only when
 * Render abandons a call after open() or during replay/cancellation, before
 * finish() is invoked. All drawing callbacks return OK or an error and must
 * not leave a partially accepted frame visible to the caller.
 *
 * mask_open() creates a full-size child context initialized to opaque white
 * with inherited device geometry and no parent path/clip/group/mask state.
 * mask_commit() builds the alpha or luminance mask from the child's pixels,
 * installs it on the parent and releases mask_ctx in every outcome.
 * mask_abort() only releases mask_ctx. max_group_depth and
 * max_soft_mask_depth are positive backend limits checked before drawing.
 */
typedef struct QwRenderBackend {
    size_t struct_size;
    uint32_t abi_version;
    uint32_t id;
    const char *name;
    uint32_t max_group_depth;
    uint32_t max_soft_mask_depth;
    void *userdata;

    QwRenderStatus (*open)(void *userdata, const QgrDisplayList *graphics,
                           const QwRenderRequest *request, void **out_ctx);
    QwRenderStatus (*finish)(void *userdata, void *ctx,
                             QwRenderFrame *out_frame);
    void (*dispose)(void *userdata, void *ctx);
    int (*cancelled)(void *userdata, void *ctx);

    QwRenderStatus (*save_state)(void *userdata, void *ctx);
    QwRenderStatus (*restore_state)(void *userdata, void *ctx);
    QwRenderStatus (*move_to)(void *userdata, void *ctx,
                              const QgrMatrix *matrix, double x, double y);
    QwRenderStatus (*line_to)(void *userdata, void *ctx,
                              const QgrMatrix *matrix, double x, double y);
    QwRenderStatus (*curve_to)(void *userdata, void *ctx,
                               const QgrMatrix *matrix,
                               double x1, double y1, double x2, double y2,
                               double x3, double y3);
    QwRenderStatus (*close_path)(void *userdata, void *ctx);
    QwRenderStatus (*rect)(void *userdata, void *ctx,
                           const QgrMatrix *matrix,
                           double x, double y, double width, double height);
    QwRenderStatus (*fill)(void *userdata, void *ctx,
                           const QgrMatrix *matrix, int rule,
                           const double rgb[3], double alpha, int blend_mode);
    QwRenderStatus (*stroke)(void *userdata, void *ctx,
                             const QgrMatrix *matrix, double width,
                             const double rgb[3], double alpha,
                             int blend_mode);
    QwRenderStatus (*clip)(void *userdata, void *ctx,
                           const QgrMatrix *matrix, int rule);
    QwRenderStatus (*reset_path)(void *userdata, void *ctx);
    QwRenderStatus (*draw_image)(void *userdata, void *ctx,
                                 const QgrMatrix *matrix,
                                 uint32_t image_index,
                                 double x, double y, double width, double height,
                                 double alpha, int blend_mode);
    QwRenderStatus (*draw_gradient)(void *userdata, void *ctx,
                                    const QgrMatrix *matrix,
                                    const QgrGradientResource *gradient,
                                    double alpha, int blend_mode);
    QwRenderStatus (*draw_mesh)(void *userdata, void *ctx,
                                const QgrMatrix *matrix,
                                const QgrMeshResource *mesh,
                                double alpha, int blend_mode);
    QwRenderStatus (*group_begin)(void *userdata, void *ctx,
                                  int isolated, int knockout,
                                  double fill_alpha, double stroke_alpha,
                                  int blend_mode);
    QwRenderStatus (*group_end)(void *userdata, void *ctx);

    QwRenderStatus (*mask_open)(void *userdata, void *parent_ctx,
                                void **out_mask_ctx);
    QwRenderStatus (*mask_commit)(void *userdata, void *parent_ctx,
                                  void *mask_ctx, int luminosity);
    void (*mask_abort)(void *userdata, void *mask_ctx);
} QwRenderBackend;

/* Optional glyph extension. Register &base with struct_size set to
 * sizeof(QwRenderGlyphBackend) and abi_version set to the value below.
 * Existing v1 backends keep their layout and reject glyphs before open.
 * The callback borrows the immutable run for the duration of the call. */
#define QW_RENDER_GLYPH_BACKEND_ABI_VERSION 2u
typedef struct QwRenderGlyphBackend {
    QwRenderBackend base;
    QwRenderStatus (*draw_glyphs)(void *userdata, void *ctx,
                                  const QgrMatrix *matrix,
                                  const QgrGlyphRun *run);
} QwRenderGlyphBackend;

/*
 * Optional pattern extension. Register &base with struct_size set to
 * sizeof(QwRenderPatternBackend) and abi_version set to the value below.
 * Both draw_glyphs and draw_pattern must be non-NULL. max_pattern_depth is
 * the maximum number of nested pattern sub-lists below a top-level list;
 * max_pattern_work is the maximum number of commands in the recursively
 * expanded pattern definitions visited for one top-level list (a shared
 * pattern referenced twice counts twice). Preflight rejects cycles, invalid
 * steps/descriptors, unfinished sub-lists, depth beyond either this limit or
 * QGR_DISPLAY_LIST_MAX_PATTERN_DEPTH, and work beyond max_pattern_work before
 * open(). The callback borrows the immutable pattern resource and paint
 * snapshot for the duration of the call; the backend owns tiling, clipping
 * and pixel composition. Existing v1/v2 backends reject pattern commands
 * before open().
 */
#define QW_RENDER_PATTERN_BACKEND_ABI_VERSION 3u
typedef struct QwRenderPatternBackend {
    QwRenderGlyphBackend glyph;
    uint32_t max_pattern_depth;
    size_t max_pattern_work;
    QwRenderStatus (*draw_pattern)(void *userdata, void *ctx,
                                   const QgrMatrix *matrix,
                                   const QgrPatternResource *pattern,
                                   const QgrPatternPaint *paint);
} QwRenderPatternBackend;


QWRENDER_API void qwrender_request_init(QwRenderRequest *request);
QWRENDER_API void qwrender_frame_free(QwRenderFrame *frame);

/*
 * Installs backend as the sole active backend. Re-registering the identical
 * pointer is idempotent. A different active backend returns BACKEND_BUSY;
 * NULL or a malformed/unsupported backend returns INVALID_ARGUMENT.
 * unregister removes only the matching pointer. The backend object and its
 * name must outlive the registration.
 */
QWRENDER_API QwRenderStatus qwrender_backend_register(
    const QwRenderBackend *backend);
QWRENDER_API void qwrender_backend_unregister(
    const QwRenderBackend *backend);
QWRENDER_API int qwrender_backend_available(void);
QWRENDER_API const char *qwrender_backend_name(void);

/*
 * Walks a finished Graphics list through the registered backend. On success
 * out_frame owns a new buffer and records the backend path and dispatch id.
 * On every failure out_frame is fully cleared (never a partial or stale
 * frame). With no registered backend the result is
 * ERR_BACKEND_UNAVAILABLE. Unsupported commands/scopes and resource limits
 * fail before the backend open() call.
 */
QWRENDER_API QwRenderStatus qwrender_graphics(
    const QgrDisplayList *graphics, const QwRenderRequest *request,
    QwRenderFrame *out_frame);

/*
 * Advanced entry for a backend owner that has already opened a backend
 * context. It performs the same finished-list/scope preflight and command
 * walk into `ctx`, but does not call open/finish/dispose, does not transfer
 * or allocate pixels, and does not modify QwRenderStats or QwRenderFrame.
 * The caller owns the backend context lifecycle and releases it on both
 * success and failure. `out_ops_applied` may be NULL; when non-NULL it
 * receives the finished list's top-level command count on success.
 * Returns INVALID_ARGUMENT for a NULL/malformed backend, NULL ctx or
 * NULL/unfinished list; UNSUPPORTED when preflight rejects the list; errors
 * from drawing callbacks and cancellation are returned as-is.
 */
QWRENDER_API QwRenderStatus qwrender_graphics_existing(
    const QwRenderBackend *backend, void *ctx,
    const QgrDisplayList *graphics, size_t *out_ops_applied);

QWRENDER_API QwRenderStatus qwrender_stats_get(QwRenderStats *out);
QWRENDER_API void qwrender_stats_reset(void);
QWRENDER_API uint32_t qwrender_abi_version(void);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_RENDER_RENDER_H */
