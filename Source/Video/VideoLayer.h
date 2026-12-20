#pragma once

// A film's picture as a Glassier layer: each decoded frame's planes go to the GPU as they are and a compute kernel writes the
// layer's BGRA texture from them (Kernels/VideoTexels.comp).

#include "Media/Media.h"

#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <memory>
#include <string>

namespace Player {

class VideoLayer {
public:
    // The frame as the layer's contents; one already shown costs nothing. False and *error on a failure.
    bool Show(Glassier::Render::Context& context, const std::shared_ptr<const VideoFrame>& frame, std::string* error);
    // The picture, `display` in shape, as large as fits in the body and in its middle.
    void Fit(Glassier::Size body, Glassier::Size display);
    // What was made on the context is given back.
    void Release();

    Glassier::Render::Layer& Root() { return layer_; }

private:
    Glassier::Render::Layer layer_;
    std::unique_ptr<Glassier::Render::Contents> contents_;
    std::shared_ptr<const VideoFrame> shown_;
    Glassier::Render::KernelId kernel_ = 0;
};

} // namespace Player
