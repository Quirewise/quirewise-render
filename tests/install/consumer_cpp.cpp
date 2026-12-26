#include "quirewise/render/render.h"

#include <cstdio>

int main() {
    QwRenderRequest request;
    QwRenderStats stats;
    qwrender_request_init(&request);
    stats.struct_size = sizeof(stats);
    if (qwrender_abi_version() != QW_RENDER_ABI_VERSION ||
        request.struct_size != sizeof(request) ||
        qwrender_stats_get(&stats) != QW_RENDER_STATUS_OK)
        return 1;
    std::printf("render installed C++ consumer ok: %s\n",
                QW_RENDER_VERSION_STRING);
    return 0;
}
