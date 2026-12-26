# Quirewise Render

Version 0.1.0 / ABI 1 · Apache-2.0 · C11 · requires [Quirewise Graphics](https://github.com/Quirewise/quirewise-graphics).

Format-independent scheduler for finished `QgrDisplayList` pages. Pure C11,
no PDF/view/font/codec dependency. It owns the ordered command walk
(save/restore, path painting, deferred clipping, images, gradients, meshes,
soft-mask recursion and transparency groups) and calls a registered pixel
backend through `QwRenderBackend`. An optional `QwRenderGlyphBackend`
also receives placed outline runs, and an optional `QwRenderPatternBackend`
(backend ABI 3) receives tiling-pattern resources and paint snapshots.
Render preflights pattern steps, cycles, nesting depth and structural work
before opening a backend. The public header exposes only Graphics value types and
opaque backend context pointers.

## Registration and dispatch

```c
QwRenderRequest request;
qwrender_request_init(&request);
request.width = page_width;
request.height = page_height;
request.scale = 1.0;
request.origin_x = crop_x0;
request.origin_y = crop_y1;

/* For example, Raster's backend from a Graphics-ON PDF SDK build. */
qwrender_backend_register(qw_pdf_raster_graphics_backend());
QwRenderFrame frame;
QwRenderStatus status = qwrender_graphics(graphics, &request, &frame);
if (status == QW_RENDER_STATUS_OK) {
    /* frame.pixels: width*height*4 top-down RGBA8, malloc-owned */
    qwrender_frame_free(&frame);
}
```

Registration is explicit and process-wide; use `qwrender_backend_unregister`
to disconnect. Rendering with no registered backend returns
`QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE` and clears the output frame. There
is no fallback to legacy PDF execution and no last-frame cache. Per-thread
`QwRenderStats` and the frame's `backend_id/name/dispatch_id` report which path
was actually taken.

## Build and install

```cmake
find_package(QuirewiseRender CONFIG REQUIRED)
target_link_libraries(app PRIVATE Quirewise::Render)
```

From a checkout next to quirewise-graphics, build with

~~~sh
cmake -S . -B build -DQUIREWISE_GRAPHICS_SOURCE_DIR=../quirewise-graphics
cmake --build build
ctest --test-dir build --output-on-failure
~~~

Build standalone with `-DQUIREWISE_GRAPHICS_SOURCE_DIR=../quirewise-graphics`
or let CMake find an installed `QuirewiseGraphics` package. Shared builds
export only the `qwrender_*` ABI. This library does not embed or link any PDF
component.

## Attribution

Quirewise Render is licensed under [Apache-2.0](LICENSE). Earlier Quirewise code retains the following notice.

```text
MIT License

Copyright (c) 2026 Quirewise contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
