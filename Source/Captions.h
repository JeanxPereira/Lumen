#pragma once

// The subtitles over the picture, as macOS draws them with its first caption profile, "Transparent Background" (26B131; Notes:
// AVKit\Subtitles26B131.md): the system font's bold in white on a black box at a half, at the bottom of nine tenths of the picture.

#include "Media/Media.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/PlayerControls.h>
#include <Glassier/Platform/WindowRenderer.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Lumen {

// The cues' parts over a picture shown at `film`, both in the window's points. No part reaches under `floor`, the lowest line the
// subtitles may take (over the controls while they show). The texts of cues that show together are one box, the earliest first; a cue
// of pictures stands where the file places it.
std::vector<Glassier::Components::ControlOverlay> CaptionParts(std::span<const std::shared_ptr<const Subtitle>> cues, const Glassier::Rect& film, double floor, double scale,
                                                               const Glassier::Components::LabelMeasure& measure);

// A text's lines, none wider than `width` at the bold of `size`: broken at its spaces, and inside a word only when the word alone is
// wider.
std::vector<std::string> CaptionLines(const std::string& text, double width, double size, double scale, const Glassier::Components::LabelMeasure& measure);

// What the players' subtitles menus show of a film's tracks.
Glassier::Components::SubtitleChoices SubtitleChoicesOf(const Media& media);
// The names of its sound tracks, as the audio menus show them.
std::vector<std::string> SoundTrackNames(const Media& media);

class Captions {
public:
    Captions(std::shared_ptr<Media> media, std::filesystem::path assets) : media_(std::move(media)), assets_(std::move(assets)) {}

    // The subtitles' layer for a body as they are now; `inset` is what the controls take of its bottom. Null and *error on a failure.
    Glassier::Render::Layer* Update(Glassier::Platform::WindowRenderer& renderer, Glassier::Size body, double scale, double inset, std::string* error);
    void Release();

private:
    std::shared_ptr<Media> media_;
    std::filesystem::path assets_;
    std::unique_ptr<Glassier::Components::ControlLayers> layers_;
    std::unique_ptr<Glassier::Components::LabelMeasure> measure_;
    // What the parts were made for: they are made again only when one of these changes.
    std::vector<std::shared_ptr<const Subtitle>> cues_;
    Glassier::Size body_;
    double scale_ = 0.0, inset_ = -1.0;
};

} // namespace Lumen
