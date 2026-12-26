# Quirewise Render API contract

`quirewise/render/render.h` is the only installed header. Its public types
reference only `QgrDisplayList`, `QgrMatrix`, `QgrGradientResource`,
`QgrMeshResource`, `QgrGlyphRun`, `QgrPatternResource`, `QgrPatternPaint`,
primitive values and opaque `void *` backend contexts.
There is no PDF, view, font, codec or device-private pointer in the contract.

## Optional glyph dispatch

The original `QwRenderBackend` layout and version 1 remain supported.
For glyphs, build a `QwRenderGlyphBackend`, initialize all base callbacks,
set `base.struct_size = sizeof(QwRenderGlyphBackend)` and
`base.abi_version = QW_RENDER_GLYPH_BACKEND_ABI_VERSION`, and supply
`draw_glyphs`. Pass `&backend.base` to registration or existing-context
dispatch. Keep the entire extension alive while registered. A version 1
backend rejects lists containing glyphs during preflight, before any
drawing callback. Older schedulers reject the extended backend.

Each callback borrows an immutable run and the command transform.
The backend owns coverage, hinting and clip semantics. Return an error
if the run cannot be rendered faithfully. A failed callback disposes
an internally opened context and publishes no frame. Existing contexts
remain caller-owned and must be discarded or reset after failure.
The scheduler does not implement a glyph rasterizer.

## Optional pattern dispatch

The original `QwRenderBackend` (ABI 1) and `QwRenderGlyphBackend` (ABI 2)
remain supported. For patterns, build a `QwRenderPatternBackend`, initialize
all base callbacks and `glyph.draw_glyphs`, set
`glyph.base.struct_size = sizeof(QwRenderPatternBackend)` and
`glyph.base.abi_version = QW_RENDER_PATTERN_BACKEND_ABI_VERSION` (3), and set
`max_pattern_depth` and `max_pattern_work` to positive limits. Supply
`draw_pattern`; keep the extension alive while registered. Version 2
backends reject lists containing pattern commands during preflight, before
`open()`. Older schedulers reject the version 3 backend.

`draw_pattern(userdata, ctx, matrix, pattern, paint)` borrows the immutable
`QgrPatternResource` and the `QgrPatternPaint` snapshot
(`pattern_index`, `paint_op`, `rule`, `color[3]`, `alpha`, `line_width`,
`blend_mode`) for the duration of the call. The backend owns tiling, path
clipping, matrix composition and pixel composition. The callback returns an
error if it cannot render the pattern faithfully; Render disposes an
internally opened context and publishes no frame. Existing contexts remain
caller-owned and must be discarded or reset after failure.

Before `open()`, Render walks every pattern resource reached by a
FILL_PATTERN/STROKE_PATTERN command recursively. Preflight rejects an
unfinished borrowed content list, an invalid descriptor or step (including a
cell larger than its absolute x/y step, matching the non-overlapping Raster
executor), a cycle
(including self-reference), nesting deeper than both `max_pattern_depth` and
`QGR_DISPLAY_LIST_MAX_PATTERN_DEPTH`, and structural pattern work above
`max_pattern_work`. Structural work is the sum of command counts of every
visited pattern content list; a shared resource referenced twice counts
twice, and top-level page commands do not count. Structural/cycle/depth
rejections return `ERR_UNSUPPORTED`; work-budget rejection returns
`ERR_RESOURCE_LIMIT`. In every rejection case the backend is not opened and
the caller's frame is cleared.

`FILL_PATTERN` and `STROKE_PATTERN` use the same deferred-clip and shared
fill/stroke path ordering as solid paints. Cancellation is checked before
each command and after the walk; a cancel or callback failure disposes the
context and returns no frame. `qwrender_graphics_existing` performs the same
pattern preflight and dispatch without open/finish/pixel transfer.

## Dispatch

- `qwrender_request_init` fills a `QwRenderRequest` with `struct_size`, scale
  1, zero origins and an opaque-white `0xAABBGGRR` background.
- `qwrender_graphics` validates the finished list, request geometry and
  backend command/scope limits before calling `open`. It walks commands in
  legacy Raster order, including deferred clipping, shared fill/stroke paths
  and recursive soft-mask child ranges. Every failure clears `out_frame`.
- `QwRenderFrame` owns a fresh top-down RGBA8 buffer. `backend_id`,
  `backend_name` and `dispatch_id` identify the path actually used.
  `qwrender_frame_free` clears the frame and releases the buffer.
- `qwrender_graphics_existing(backend, ctx, graphics, &ops_applied)` is the
  advanced backend-owner entry: it validates and walks the same command
  stream into an already-open backend context without calling
  open/finish/dispose, allocating/transferring pixels or changing stats.
  The caller keeps ownership of the context on all outcomes.
- `QwRenderStats` is per-thread. `calls` includes unavailable results,
  `backend_calls` counts actual `open` dispatches, and `commands` counts
  top-level commands handed to the backend. `qwrender_stats_reset` clears the
  calling thread's counters only.

## Backend lifecycle

- A backend is valid when its `struct_size`, ABI version, non-zero id/name,
  positive scope limits and every callback are present.
- `qwrender_backend_register` accepts one backend at a time; registering the
  identical pointer again succeeds, while a different active pointer returns
  `ERR_BACKEND_BUSY`. `qwrender_backend_unregister` removes only a matching
  pointer.
- With no registered backend, a valid dispatch returns
  `ERR_BACKEND_UNAVAILABLE`, increments `calls` and `unavailable`, does not
  call a backend and does not reuse any previous frame.
- `mask_open` creates an opaque white child context; `mask_commit` installs
  its alpha/luminance mask on the parent and always releases the child.
  `mask_abort` releases a failed/cancelled child.
- Backend `finish` consumes the render context in every outcome: on success
  it hands the new pixel buffer to `out_frame`, and on failure it still
  releases the context and partial buffer. `dispose` is called only when
  Render abandons the context before `finish`.

Registration is not thread-safe. Once registered, concurrent calls on
different threads may render freely using their own backend contexts.
