#pragma once

// A film's picture as a Glassier layer. A picture that stayed on the graphics card is converted there, by the card's own video
// processor, into a surface Direct3D and Vulkan share, and the layer's texture is taken from it: nothing passes through memory. A picture
// in memory goes up as its planes and a compute kernel writes the texture from them (Kernels/VideoTexels.comp). A high dynamic range
// film is brought to the standard display on the way (ToneMap.h), the card's through Kernels/CardTexels.comp.

#include "Media/Media.h"

#include <Glassier/Platform/WindowRenderer.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <memory>
#include <string>

namespace Lumen {

// The device a decoder can work on so that its pictures reach the layer on the card; empty where that is not written.
CardDevice CardDeviceOf(Glassier::Platform::WindowRenderer& renderer);

class VideoLayer {
public:
    VideoLayer();
    ~VideoLayer();

    // The frame as the layer's contents; one already shown costs nothing. `pixels` is the size the picture is shown at, in pixels: a
    // picture on the card is made no larger than it needs to be. False and *error on a failure.
    bool Show(Glassier::Platform::WindowRenderer& renderer, const std::shared_ptr<const VideoFrame>& frame, Glassier::Size pixels, std::string* error);
    // After Show: where the picture is, its corners rounded.
    void Place(const Glassier::Rect& frame, double radius);
    // One `display` in shape as large as fits in the body, in its middle.
    static Glassier::Rect Fit(Glassier::Size body, Glassier::Size display);
    // What was made on the context is given back.
    void Release();

    Glassier::Render::Layer& Root() { return layer_; }

private:
    // The card's way, per platform.
    struct Card;
    bool ShowCard(Glassier::Platform::WindowRenderer& renderer, const VideoFrame& frame, Glassier::Size pixels, std::string* error);
    void ReleaseCard();
    // The texture from a surface that holds a high dynamic range film's R'G'B'.
    static bool TakeToned(Glassier::Render::Context& context, Glassier::Render::Texture* texture, Glassier::Platform::GpuSurface& from, const VideoFrame& frame,
                          std::string* error);

    Glassier::Render::Layer layer_;
    std::unique_ptr<Glassier::Render::Contents> contents_;
    std::unique_ptr<Card> card_;
    std::shared_ptr<const VideoFrame> shown_;
    int shownWidth_ = 0, shownHeight_ = 0;
    Glassier::Render::KernelId kernel_ = 0;
};

} // namespace Lumen
