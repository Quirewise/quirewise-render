#include "quirewise/render/render.h"

#include <stdio.h>

int main(void) {
    QwRenderRequest request;
    QwRenderFrame frame;
    QwRenderStats stats;
    QgrDisplayList *list;
    if (qwrender_abi_version() != QW_RENDER_ABI_VERSION) return 1;
    qwrender_request_init(&request);
    request.width = 1;
    request.height = 1;
    request.origin_y = 1.0;
    if (request.struct_size != sizeof(request) || request.scale != 1.0)
        return 2;
    if (qwrender_backend_available() != 0) return 3;
    list = qgr_display_list_create();
    if (list == NULL || qgr_display_list_finish(list) != QGR_STATUS_OK)
        return 4;
    {
        uint8_t sentinel = 0u;
        frame.pixels = &sentinel;
        if (qwrender_graphics(list, &request, &frame) !=
                QW_RENDER_STATUS_ERR_BACKEND_UNAVAILABLE ||
            frame.pixels != NULL || frame.bytes != 0u)
            return 5;
    }
    qgr_display_list_destroy(list);
    stats.struct_size = sizeof(stats);
    if (qwrender_stats_get(&stats) != QW_RENDER_STATUS_OK ||
        stats.calls != 1u || stats.unavailable != 1u)
        return 6;
    printf("render installed C consumer ok: %s\n",
           QW_RENDER_VERSION_STRING);
    return 0;
}
