#include "Video/VideoLayer.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Render/Kernel.h>
#include <PlayerKernels.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <span>

namespace Player {

namespace {

using namespace Glassier;

// VideoTexels.comp's push constants.
struct Arguments {
    std::uint32_t width, height, chromaWidth, chromaHeight, interleaved, matrix, fullRange;
};

constexpr Render::KernelBinding kBindings[] = {{0, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                               {1, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage}};

Render::KernelId Kernel() {
    static std::once_flag once;
    static Render::KernelId id = 0;
    std::call_once(once, [] {
        Render::RegisterKernels();
        Render::Kernel kernel;
        kernel.name = "PlayerVideoTexels";
        kernel.compute = Kernels::VideoTexelsComp();
        kernel.bindings = kBindings;
        kernel.constantBytes = sizeof(Arguments);
        id = Render::KernelRegistry::Register(kernel);
    });
    return id;
}

} // namespace

bool VideoLayer::Show(Platform::WindowRenderer& renderer, const std::shared_ptr<const VideoFrame>& frame, Size pixels, std::string* error) {
    if (!frame) return true;
    if (frame->card) {
        if (!ShowCard(renderer, *frame, pixels, error)) return false;
        shown_ = frame;
        return true;
    }
    if (frame == shown_) return true;
    Render::Context& context = renderer.Context();
    if (!contents_) contents_ = Render::Contents::Create(context), kernel_ = Kernel();
    const Arguments arguments{static_cast<std::uint32_t>(frame->width),       static_cast<std::uint32_t>(frame->height),
                              static_cast<std::uint32_t>(frame->chromaWidth), static_cast<std::uint32_t>(frame->chromaHeight),
                              frame->interleaved ? 1u : 0u,                   static_cast<std::uint32_t>(frame->matrix),
                              frame->fullRange ? 1u : 0u};
    Render::Texture* texture = contents_->Compute(kernel_, frame->planes, std::as_bytes(std::span{&arguments, 1}), frame->width, frame->height,
                                                  (arguments.width + 7) / 8, (arguments.height + 7) / 8, error);
    if (texture == nullptr) return false;
    layer_.SetContentsOpaque(true);
    layer_.SetContents(texture, frame->width, frame->height);
    shown_ = frame;
    return true;
}

Size VideoLayer::Fit(Size body, Size display) {
    if (display.width <= 0.0 || display.height <= 0.0) return {};
    const double k = std::min(body.width / display.width, body.height / display.height);
    const Size size{display.width * k, display.height * k};
    Components::SetLayerFrame(layer_, {(body.width - size.width) * 0.5, (body.height - size.height) * 0.5, size.width, size.height});
    return size;
}

void VideoLayer::Release() {
    layer_.SetContents(nullptr, 0, 0);
    ReleaseCard();
    contents_.reset();
    shown_.reset();
}

} // namespace Player
