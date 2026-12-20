#include "Video/VideoLayer.h"

namespace Player {

// Not written for Linux: every picture comes in memory there.
struct VideoLayer::Card {};

VideoLayer::VideoLayer() = default;
VideoLayer::~VideoLayer() = default;

CardDevice CardDeviceOf(Glassier::Platform::WindowRenderer&) { return {}; }

bool VideoLayer::ShowCard(Glassier::Platform::WindowRenderer&, const VideoFrame&, Glassier::Size, std::string* error) {
    if (error != nullptr) *error = "VideoLayer: a picture on the card has no way to the layer on Linux";
    return false;
}

void VideoLayer::ReleaseCard() {}

} // namespace Player
