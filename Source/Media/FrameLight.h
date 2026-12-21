#pragma once

// What a decoded picture says of its light (FFmpeg's frame, a file's Media and its ChapterPictures).

#include "Video/ToneMap.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/mastering_display_metadata.h>
}

namespace Lumen {

// `last` is the film's picture before this one: what a picture leaves unsaid of the mastering display is taken from there.
inline PictureLight LightOf(const AVFrame* frame, const PictureLight& last = {}) {
    PictureLight light;
    if (frame->color_trc == AVCOL_TRC_SMPTE2084) light.transfer = PictureLight::Transfer::Pq;
    else if (frame->color_trc == AVCOL_TRC_ARIB_STD_B67) light.transfer = PictureLight::Transfer::Hlg;
    else return light;
    if (frame->color_primaries == AVCOL_PRI_SMPTE432) light.primaries = PictureLight::Primaries::P3;
    else if (frame->color_primaries == AVCOL_PRI_BT709) light.primaries = PictureLight::Primaries::Bt709;
    light.darkest = last.darkest, light.brightest = last.brightest;
    if (const AVFrameSideData* side = av_frame_get_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA)) {
        const auto* mastering = reinterpret_cast<const AVMasteringDisplayMetadata*>(side->data);
        // Whole nits, and a display of less than one is no display: 1000 then, as HDRProcessing takes it.
        if (mastering->has_luminance != 0 && av_q2d(mastering->max_luminance) > 0.0) {
            const double brightest = av_q2d(mastering->max_luminance);
            light.brightest = brightest >= 1.0 ? static_cast<float>(static_cast<int>(brightest)) : 1000.0f;
            light.darkest = static_cast<float>(av_q2d(mastering->min_luminance));
        }
    }
    return light;
}

} // namespace Lumen
