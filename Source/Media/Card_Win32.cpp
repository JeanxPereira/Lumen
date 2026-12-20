#include "Media/Card.h"

#include <windows.h>

#include <d3d11.h>

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
}

namespace Player {

AVBufferRef* CardContextOn(const CardDevice& device) {
    if (device.d3d11 == nullptr) return nullptr;
    AVBufferRef* made = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    if (made == nullptr) return nullptr;
    auto* context = reinterpret_cast<AVHWDeviceContext*>(made->data);
    auto* d3d = static_cast<AVD3D11VADeviceContext*>(context->hwctx);
    d3d->device = static_cast<ID3D11Device*>(device.d3d11);
    d3d->device->AddRef();   // FFmpeg releases it with the context
    if (av_hwdevice_ctx_init(made) < 0) av_buffer_unref(&made);
    return made;
}

void CardLock(AVBufferRef* context, bool lock) {
    auto* d3d = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(context->data)->hwctx);
    if (lock) d3d->lock(d3d->lock_ctx);
    else d3d->unlock(d3d->lock_ctx);
}

} // namespace Player
