#include "Captions.h"

#include <Glassier/Asset/Locations.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Lumen {

namespace {

using namespace Glassier;

constexpr double kRegion = 0.9;                    // the subtitles' region in the picture, in its middle
constexpr double kFontSize = 0.15 / 3.0 * 0.67;    // of the region's shorter side, to the next whole point
constexpr double kLineSpacing = 0.2;               // between two lines, of a line's height
constexpr double kBoxOpacity = 0.5;
// Of the font's size: the box's corners, and what it has over its text's width and height, both sides together.
constexpr double kBoxRadius = 0.23, kBoxWidth = 0.61, kBoxHeight = 0.1;
constexpr double kSmallSize = 12.0;                // up to this size the text and what the box adds are made whole each by itself

double WidthOf(const std::string& line, double size, double scale, const Components::LabelMeasure& measure) {
    const std::vector<double> carets = measure.BoldOffsets(line, size, scale);
    return carets.empty() ? 0.0 : carets.back();
}

// The box's side about a text's.
double BoxSide(double text, double added, double size) {
    return size <= kSmallSize ? std::ceil(text) + std::round(added * size) : std::ceil(text + added * size);
}

bool Continues(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

} // namespace

std::vector<std::string> CaptionLines(const std::string& text, double width, double size, double scale, const Components::LabelMeasure& measure) {
    std::vector<std::string> lines;
    std::size_t from = 0;
    while (from <= text.size()) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        std::string rest = text.substr(from, end - from);
        from = end + 1;
        while (!rest.empty()) {
            const std::vector<double> carets = measure.BoldOffsets(rest, size, scale);
            if (carets.size() <= rest.size() || carets.back() <= width) break;
            // The last space the line may end at, else the last whole letter that fits, else one letter.
            std::size_t cut = std::string::npos, letter = 0;
            for (std::size_t i = 1; i < rest.size() && carets[i] <= width; ++i) {
                if (Continues(rest[i])) continue;
                letter = i;
                if (rest[i] == ' ') cut = i;
            }
            if (cut == std::string::npos) {
                cut = std::max<std::size_t>(letter, 1);
                while (cut < rest.size() && Continues(rest[cut])) ++cut;
            }
            lines.push_back(rest.substr(0, cut));
            const std::size_t next = rest.find_first_not_of(' ', cut);
            rest = next == std::string::npos ? std::string() : rest.substr(next);
        }
        if (!rest.empty()) lines.push_back(std::move(rest));
    }
    return lines;
}

std::vector<Components::ControlOverlay> CaptionParts(std::span<const std::shared_ptr<const Subtitle>> cues, const Rect& film, double floor, double scale,
                                                     const Components::LabelMeasure& measure) {
    std::vector<Components::ControlOverlay> parts;
    if (film.width <= 0.0 || film.height <= 0.0) return parts;
    std::string text;
    for (const std::shared_ptr<const Subtitle>& cue : cues) {
        if (!cue->text.empty()) text += (text.empty() ? "" : "\n") + cue->text;
        // The pictures of one cue move together.
        double bottom = 0.0;
        for (const SubtitlePicture& picture : cue->pictures) bottom = std::max(bottom, film.y + (picture.frame.y + picture.frame.height) * film.height);
        const double lift = std::max(bottom - floor, 0.0);
        for (const SubtitlePicture& picture : cue->pictures) {
            Components::ControlOverlay part;
            part.frame = {film.x + picture.frame.x * film.width, film.y + picture.frame.y * film.height - lift, picture.frame.width * film.width, picture.frame.height * film.height};
            part.picture = picture.image, part.pictureKey = picture.key;
            parts.push_back(std::move(part));
        }
    }
    if (text.empty()) return parts;

    const Rect region{film.x + film.width * (1.0 - kRegion) * 0.5, film.y + film.height * (1.0 - kRegion) * 0.5, film.width * kRegion, film.height * kRegion};
    const double size = std::ceil(std::min(region.width, region.height) * kFontSize);
    const std::vector<std::string> lines = CaptionLines(text, region.width, size, scale, measure);
    if (lines.empty()) return parts;
    std::vector<std::string> seams;
    const double line = measure.Measure(lines.front(), size, scale, seams).height;
    std::vector<double> widths;
    for (const std::string& each : lines) widths.push_back(WidthOf(each, size, scale, measure));
    const double widest = *std::max_element(widths.begin(), widths.end());
    const double pitch = line * (1.0 + kLineSpacing);
    const double height = line + pitch * static_cast<double>(lines.size() - 1);
    const double middle = region.x + region.width * 0.5;
    const double across = BoxSide(widest, kBoxWidth, size), down = BoxSide(height, kBoxHeight, size);
    Components::ControlOverlay box;
    box.frame = {std::floor(middle - across * 0.5), std::floor(std::min(region.y + region.height, floor) - down), across, down};
    box.cornerRadius = std::ceil(size * kBoxRadius);
    const double top = box.frame.y + (down - height) * 0.5;
    box.color = {0.0f, 0.0f, 0.0f, 1.0f}, box.opacity = kBoxOpacity;
    parts.push_back(std::move(box));
    for (std::size_t i = 0; i < lines.size(); ++i) {
        Components::ControlOverlay part;
        part.frame = {middle - widths[i] * 0.5, top + pitch * static_cast<double>(i), widths[i], line};
        part.color = {1.0f, 1.0f, 1.0f, 1.0f};
        part.text = lines[i], part.pointSize = size, part.bold = true;
        parts.push_back(std::move(part));
    }
    return parts;
}

Components::SubtitleChoices SubtitleChoicesOf(const Media& media) {
    Components::SubtitleChoices choices;
    for (const SubtitleTrack& track : media.SubtitleTracks()) choices.tracks.push_back(TrackName(track.title, track.language, choices.tracks.size() + 1));
    choices.shown = media.ShownSubtitles(), choices.restored = media.SubtitlesToShow();
    return choices;
}

std::vector<std::string> SoundTrackNames(const Media& media) {
    std::vector<std::string> names;
    for (const SoundTrack& track : media.SoundTracks()) names.push_back(TrackName(track.title, track.language, names.size() + 1));
    return names;
}

Render::Layer* Captions::Update(Platform::WindowRenderer& renderer, Size body, double scale, double inset, std::string* error) {
    if (!layers_) {
        auto layers = std::make_unique<Components::ControlLayers>();
        if (!layers->SetFonts(renderer.Context(), Asset::SystemFont(assets_), assets_, error)) return nullptr;
        measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(assets_), error, assets_);
        if (!measure_) return nullptr;
        layers_ = std::move(layers), inset_ = -1.0;
    }
    std::vector<std::shared_ptr<const Subtitle>> cues = media_->Subtitles();
    if (cues == cues_ && body.width == body_.width && body.height == body_.height && scale == scale_ && inset == inset_) return &layers_->Root();
    cues_ = std::move(cues), body_ = body, scale_ = scale, inset_ = inset;
    // The picture as it is shown: whole, in the body's middle.
    Rect film{0.0, 0.0, body.width, body.height};
    if (media_->HasVideo() && media_->DisplayWidth() > 0 && media_->DisplayHeight() > 0) {
        const double width = static_cast<double>(media_->DisplayWidth()), height = static_cast<double>(media_->DisplayHeight());
        const double k = std::min(body.width / width, body.height / height);
        film = {(body.width - width * k) * 0.5, (body.height - height * k) * 0.5, width * k, height * k};
    }
    layers_->Update(renderer.Layers(), CaptionParts(cues_, film, body.height - inset, scale, *measure_), {}, body, scale);
    return &layers_->Root();
}

void Captions::Release() { layers_.reset(), measure_.reset(), cues_.clear(); }

} // namespace Lumen
