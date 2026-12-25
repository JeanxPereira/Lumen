#pragma once

// The subtitles over the picture, as macOS draws them with the caption profile chosen (26B131; Notes: AVKit\Subtitles26B131.md), white
// and at the bottom of nine tenths of the picture.

#include "Media/Media.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/PlayerControls.h>
#include <Glassier/Platform/WindowRenderer.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Lumen {

// The system's caption profiles in the order its menus show them, by name. Transparent Background, the first active: the system font's
// medium on a black box at a half. Large Text: the regular, half as large again, on the same box. Classic: the monospaced font on a black
// band behind each line. Outline Text: the regular, half as large again, outlined in black, on nothing.
enum class CaptionStyle : std::uint8_t { Classic, LargeText, OutlineText, TransparentBackground };
// The active one: the user's, kept where macOS keeps it (MACaptionActiveProfile of com.apple.mediaaccessibility), until another is taken.
CaptionStyle ActiveCaptionStyle();
void SetActiveCaptionStyle(CaptionStyle style);
// The same for this run alone.
void ShowCaptionStyle(CaptionStyle style);

// The cues' parts over a picture shown at `film`, both in the window's points. No part reaches under `floor`, the lowest line the
// subtitles may take (over the TV app's controls while they show). Each cue of text has a box of its own, the earliest at the bottom and
// each later one standing on the one before it; a cue of pictures stands where the file places it.
std::vector<Glassier::Components::ControlOverlay> CaptionParts(std::span<const std::shared_ptr<const Subtitle>> cues, const Glassier::Rect& film, double floor, double scale,
                                                               const Glassier::Components::LabelMeasure& measure, CaptionStyle style = CaptionStyle::TransparentBackground);

// A text's lines, none wider than `width` in the style's font at `size`: broken at its spaces, and inside a word only when the word alone is
// wider.
std::vector<std::string> CaptionLines(const std::string& text, double width, double size, double scale, const Glassier::Components::LabelMeasure& measure,
                                      CaptionStyle style = CaptionStyle::TransparentBackground);

// What the players' subtitles menus show of a film's tracks, and the caption styles.
Glassier::Components::SubtitleChoices SubtitleChoicesOf(const Media& media);
// A subtitles menu's rows, or a menu's with those in a submenu, whose languages are put as GroupTracks has them: the add-ons may have a hundred tracks.
void ArrangeLanguages(std::vector<Glassier::Components::MenuItem>& rows, const Media& media);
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
    CaptionStyle style_ = CaptionStyle::TransparentBackground;
};

} // namespace Lumen
