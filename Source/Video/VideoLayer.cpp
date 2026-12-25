#include "Video/VideoLayer.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Platform/GpuSurface.h>
#include <Glassier/Render/Kernel.h>
#include <LumenKernels.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <span>

namespace Lumen {

namespace {

using namespace Glassier;

// VideoTexels.comp's push constants.
struct Arguments {
    std::uint32_t width, height, chromaWidth, chromaHeight, interleaved, matrix, fullRange, wide;
    ToneMap tone;
};

// CardTexels.comp's.
struct CardArguments {
    std::uint32_t width, height, matrix, fullRange;
    ToneMap tone;
};

constexpr Render::KernelBinding kBindings[] = {{0, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                               {1, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage}};

struct KernelIds {
    Render::KernelId planes = 0, card = 0;
};

const KernelIds& LumenKernels() {
    static std::once_flag once;
    static KernelIds ids;
    std::call_once(once, [] {
        Render::RegisterKernels();
        Render::Kernel kernel;
        kernel.name = "LumenVideoTexels";
        kernel.compute = Kernels::VideoTexelsComp();
        kernel.bindings = kBindings;
        kernel.constantBytes = sizeof(Arguments);
        ids.planes = Render::KernelRegistry::Register(kernel);
        kernel.name = "LumenCardTexels";
        kernel.compute = Kernels::CardTexelsComp();
        kernel.constantBytes = sizeof(CardArguments);
        ids.card = Render::KernelRegistry::Register(kernel);
    });
    return ids;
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
    if (!contents_) contents_ = Render::Contents::Create(context), kernel_ = LumenKernels().planes;
    const Arguments arguments{static_cast<std::uint32_t>(frame->width),       static_cast<std::uint32_t>(frame->height),
                              static_cast<std::uint32_t>(frame->chromaWidth), static_cast<std::uint32_t>(frame->chromaHeight),
                              frame->interleaved ? 1u : 0u,                   static_cast<std::uint32_t>(frame->matrix),
                              frame->fullRange ? 1u : 0u,                     frame->wide ? 1u : 0u,
                              ToneMap(frame->light)};
    Render::Texture* texture = contents_->Compute(kernel_, frame->planes, std::as_bytes(std::span{&arguments, 1}), frame->width, frame->height,
                                                  (arguments.width + 7) / 8, (arguments.height + 7) / 8, error);
    if (texture == nullptr) return false;
    layer_.SetContents(texture, frame->width, frame->height);
    shown_ = frame;
    return true;
}

bool VideoLayer::TakeToned(Render::Context& context, Render::Texture* texture, Platform::GpuSurface& from, const VideoFrame& frame, std::string* error) {
    const CardArguments arguments{static_cast<std::uint32_t>(from.Width()), static_cast<std::uint32_t>(from.Height()),
                                  static_cast<std::uint32_t>(frame.matrix), frame.fullRange ? 1u : 0u, ToneMap(frame.light)};
    return context.UpdateTextureFrom(texture, from, LumenKernels().card, std::as_bytes(std::span{&arguments, 1}), (arguments.width + 7) / 8, (arguments.height + 7) / 8, error);
}

void VideoLayer::Place(const Rect& frame, double radius) {
    Components::SetLayerFrame(layer_, frame);
    layer_.SetCornerRadius(radius), layer_.SetCornerCurve(1), layer_.SetMasksToBounds(radius > 0.0);
    layer_.SetContentsOpaque(radius <= 0.0);   // what is outside the corners shows
}

Rect VideoLayer::Fit(Size body, Size display) {
    if (display.width <= 0.0 || display.height <= 0.0) return {};
    const double k = std::min(body.width / display.width, body.height / display.height);
    const Size size{display.width * k, display.height * k};
    return {(body.width - size.width) * 0.5, (body.height - size.height) * 0.5, size.width, size.height};
}

void VideoLayer::Release() {
    layer_.SetContents(nullptr, 0, 0);
    ReleaseCard();
    contents_.reset();
    shown_.reset();
}

} // namespace Lumen
