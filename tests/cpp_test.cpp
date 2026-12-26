#include "quirewise/graphics/display_list.h"
#include "quirewise/render/render.h"

#include <cstdio>

int main() {
    QwRenderRequest request;
    QwRenderFrame frame;
    QwRenderStats stats;
    QgrDisplayList *list;
    if (qwrender_abi_version() != QW_RENDER_ABI_VERSION) return 1;
    qwrender_request_init(&request);
    request.width = 1;
    request.height = 1;
    request.origin_y = 1.0;
    if (request.struct_size != sizeof(request) || request.scale != 1.0 ||
        request.background != 0xFFFFFFFFu)
        return 2;
    list = qgr_display_list_create();
    if (list == nullptr || qgr_display_list_finish(list) != QGR_STATUS_OK)
        return 3;
    frame.pixels = nullptr;
    if (qwrender_graphics(list, &request, &frame) !=
            QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE ||
        frame.pixels != nullptr || frame.bytes != 0u)
        return 4;
    qwrender_frame_free(&frame);
    stats.struct_size = sizeof(stats);
    if (qwrender_stats_get(&stats) != QW_RENDER_STATUS_OK ||
        stats.calls != 1u || stats.unavailable != 1u)
        return 5;
    qgr_display_list_destroy(list);
    std::printf("render C++ consumer ok: %s\n",
                QW_RENDER_VERSION_STRING);
    return 0;
}
