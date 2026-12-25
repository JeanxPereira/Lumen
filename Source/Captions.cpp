#include "Captions.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>

namespace Lumen {

namespace {

using namespace Glassier;

constexpr double kRegion = 0.9;                    // the subtitles' region in the picture, in its middle
constexpr double kFontSize = 0.15 / 3.0 * 0.67;    // of the region's shorter side, to the next whole point
constexpr double kLineSpacing = 0.2;               // between two lines, of a line's height
constexpr double kSmallSize = 12.0;                // up to this size the text and what the box adds are made whole each by itself
constexpr double kStroke = 0.09722222222222222;    // how far an outline reaches out of its letters, of the size; an eighth of it past 60 points
constexpr double kStrokeRoom = 0.1;                // the room a box keeps for it on each side, of a line's height

// A profile's numbers. Of the font's size: the box's corners, and what it has over its text's width and height, both sides together.
struct Look {
    const char* name;
    const char* profile;   // its identifier in the preferences
    double size;           // over the profiles' common size
    double boxOpacity, boxRadius, boxWidth, boxHeight;
    bool band;             // each line on a black band of its own
    bool outline;
};
constexpr Look kLooks[] = {
    {"Classic", "MACaptionProfile-Classic", 1.0, 0.0, 0.23, 0.61, 0.1, true, false},
    {"Large Text", "MACaptionProfile-LargeText", 1.5, 0.5, 0.16, 0.65, 0.1, false, false},
    {"Outline Text", "MACaptionProfile-OutlineText", 1.5, 0.0, 0.0, 0.71, 0.0, false, true},
    {"Transparent Background", "MACaptionProfile-Default", 1.0, 0.5, 0.23, 0.61, 0.1, false, false},
};
const Look& LookOf(CaptionStyle style) { return kLooks[static_cast<std::size_t>(style)]; }

constexpr const char* kDomain = "com.apple.mediaaccessibility";
constexpr const char* kActiveProfile = "MACaptionActiveProfile";

std::atomic<CaptionStyle>& Active() {
    static std::atomic<CaptionStyle> active = [] {
        const std::optional<Asset::Value> saved = Platform::Preferences::CopyValue(kDomain, kActiveProfile);
        if (saved && saved->kind == Asset::Value::Kind::String)
            for (std::size_t i = 0; i < std::size(kLooks); ++i)
                if (saved->text == kLooks[i].profile) return static_cast<CaptionStyle>(i);
        return CaptionStyle::TransparentBackground;
    }();
    return active;
}

// The carets of a line in the style's font.
std::vector<double> Carets(const std::string& line, double size, double scale, const Components::LabelMeasure& measure, CaptionStyle style) {
    if (style == CaptionStyle::Classic) return measure.MonospacedOffsets(line, size, scale);
    if (style == CaptionStyle::TransparentBackground) return measure.MediumOffsets(line, size, scale);
    return measure.CaretOffsets(line, size, scale);
}

double WidthOf(const std::string& line, double size, double scale, const Components::LabelMeasure& measure, CaptionStyle style) {
    const std::vector<double> carets = Carets(line, size, scale, measure, style);
    return carets.empty() ? 0.0 : carets.back();
}

// How far the outline reaches at a size.
double StrokeOf(double size) { return kStroke * (size <= 60.0 ? size : 60.0 + (size - 60.0) * 0.125); }

// The box's side about a text's.
double BoxSide(double text, double added, double size) {
    return size <= kSmallSize ? std::ceil(text) + std::round(added * size) : std::ceil(text + added * size);
}

bool Continues(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

} // namespace

CaptionStyle ActiveCaptionStyle() { return Active(); }

void ShowCaptionStyle(CaptionStyle style) { Active() = style; }

void SetActiveCaptionStyle(CaptionStyle style) {
    Active() = style;
    Asset::Value value;
    value.kind = Asset::Value::Kind::String, value.text = LookOf(style).profile;
    std::string error;
    if (!Platform::Preferences::SetValue(kDomain, kActiveProfile, value, &error)) std::fprintf(stderr, "Lumen: the subtitles' style was not kept: %s\n", error.c_str());
}

std::vector<std::string> CaptionLines(const std::string& text, double width, double size, double scale, const Components::LabelMeasure& measure, CaptionStyle style) {
    std::vector<std::string> lines;
    std::size_t from = 0;
    while (from <= text.size()) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        std::string rest = text.substr(from, end - from);
        from = end + 1;
        while (!rest.empty()) {
            const std::vector<double> carets = Carets(rest, size, scale, measure, style);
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
                                                     const Components::LabelMeasure& measure, CaptionStyle style) {
    std::vector<Components::ControlOverlay> parts;
    if (film.width <= 0.0 || film.height <= 0.0) return parts;
    for (const std::shared_ptr<const Subtitle>& cue : cues) {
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

    const Look& look = LookOf(style);
    const Rect region{film.x + film.width * (1.0 - kRegion) * 0.5, film.y + film.height * (1.0 - kRegion) * 0.5, film.width * kRegion, film.height * kRegion};
    const double size = std::ceil(std::min(region.width, region.height) * kFontSize) * look.size;
    const double middle = region.x + region.width * 0.5;
    // The renderer separates the boxes that lie on one another and puts them edge to edge from the region's bottom up.
    double bottom = std::min(region.y + region.height, floor);
    for (const std::shared_ptr<const Subtitle>& cue : cues) {
        const std::vector<std::string> lines = CaptionLines(cue->text, region.width, size, scale, measure, style);
        if (lines.empty()) continue;
        std::vector<std::string> seams;
        const double line = measure.Measure(lines.front(), size, scale, seams).height;
        std::vector<double> widths;
        for (const std::string& each : lines) widths.push_back(WidthOf(each, size, scale, measure, style));
        const double widest = *std::max_element(widths.begin(), widths.end());
        const double pitch = line * (1.0 + kLineSpacing);
        const double height = line + pitch * static_cast<double>(lines.size() - 1);
        const double room = look.outline ? 2.0 * kStrokeRoom * line : 0.0;
        const double across = BoxSide(widest, look.boxWidth, size) + room, down = BoxSide(height, look.boxHeight, size) + room;
        const Rect box{middle - across * 0.5, bottom - down, across, down};
        bottom = box.y;
        if (look.boxOpacity > 0.0) {
            Components::ControlOverlay part;
            part.frame = box, part.cornerRadius = std::ceil(size * look.boxRadius);
            part.color = {0.0f, 0.0f, 0.0f, 1.0f}, part.opacity = look.boxOpacity;
            parts.push_back(std::move(part));
        }
        const double top = box.y + (down - height) * 0.5;
        const auto frame = [&](std::size_t i) { return Rect{middle - widths[i] * 0.5, top + pitch * static_cast<double>(i), widths[i], line}; };
        // CoreText's background of a run: the line's ascent and descent high, both its ends taken down to a whole pixel.
        for (std::size_t i = 0; look.band && i < lines.size(); ++i) {
            Components::ControlOverlay part;
            part.frame = frame(i);
            const double left = std::floor(part.frame.x * scale) / scale, right = std::floor((part.frame.x + part.frame.width) * scale) / scale;
            part.frame.x = left, part.frame.width = right - left;
            part.color = {0.0f, 0.0f, 0.0f, 1.0f};
            parts.push_back(std::move(part));
        }
        // The outlines of every line first, then the letters.
        for (const bool outline : {true, false}) {
            for (std::size_t i = 0; (!outline || look.outline) && i < lines.size(); ++i) {
                Components::ControlOverlay part;
                part.frame = frame(i);
                part.color = outline ? Color{0.0f, 0.0f, 0.0f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
                part.text = lines[i], part.pointSize = size;
                part.stroke = outline ? 2.0 * StrokeOf(size) : 0.0;
                part.monospaced = style == CaptionStyle::Classic, part.medium = style == CaptionStyle::TransparentBackground;
                parts.push_back(std::move(part));
            }
        }
    }
    return parts;
}

Components::SubtitleChoices SubtitleChoicesOf(const Media& media) {
    Components::SubtitleChoices choices;
    choices.tracks = TrackNames(media.SubtitleTracks());
    choices.shown = media.ShownSubtitles(), choices.restored = media.SubtitlesToShow();
    for (const Look& look : kLooks) choices.styles.push_back(look.name);
    choices.style = static_cast<std::size_t>(ActiveCaptionStyle());
    choices.chooseStyle = [](std::size_t style) { SetActiveCaptionStyle(static_cast<CaptionStyle>(style)); };
    return choices;
}

void ArrangeLanguages(std::vector<Components::MenuItem>& rows, const Media& media) {
    using Components::MenuItem;
    for (MenuItem& row : rows) {
        if (row.title != "Language") {   // SubtitleRows' own name for it
            ArrangeLanguages(row.submenu, media);
            continue;
        }
        std::vector<SubtitleTrack> tracks = media.SubtitleTracks();
        tracks.resize(std::min(tracks.size(), row.submenu.size()));   // one may have come since the rows were made
        const TrackGroups groups = GroupTracks(tracks);
        std::vector<MenuItem> arranged;
        for (const std::size_t track : groups.own) arranged.push_back(std::move(row.submenu[track]));
        const auto put = [&](std::vector<MenuItem>& into, const LanguageGroup& group) {
            MenuItem language;
            if (group.tracks.size() == 1) {
                language = std::move(row.submenu[group.tracks.front()]);
                language.title = group.name + (tracks[group.tracks.front()].failed ? " (did not load)" : "");
                return into.push_back(std::move(language));
            }
            language.title = group.name;
            for (const std::size_t track : group.tracks) language.checked = language.checked || row.submenu[track].checked, language.submenu.push_back(std::move(row.submenu[track]));
            into.push_back(std::move(language));
        };
        if (!arranged.empty() && !(groups.near.empty() && groups.others.empty())) arranged.push_back(MenuItem::Separator());
        for (const LanguageGroup& group : groups.near) put(arranged, group);
        if (groups.near.empty()) {
            for (const LanguageGroup& group : groups.others) put(arranged, group);
        } else if (!groups.others.empty()) {
            MenuItem others;
            others.title = "Other Languages";
            for (const LanguageGroup& group : groups.others) put(others.submenu, group);
            others.checked = std::ranges::any_of(others.submenu, &MenuItem::checked);
            arranged.push_back(MenuItem::Separator());
            arranged.push_back(std::move(others));
        }
        row.submenu = std::move(arranged);
    }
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
    const CaptionStyle style = ActiveCaptionStyle();
    if (cues == cues_ && style == style_ && body.width == body_.width && body.height == body_.height && scale == scale_ && inset == inset_) return &layers_->Root();
    cues_ = std::move(cues), body_ = body, scale_ = scale, inset_ = inset, style_ = style;
    // The picture as it is shown: whole, in the body's middle.
    Rect film{0.0, 0.0, body.width, body.height};
    if (media_->HasVideo() && media_->DisplayWidth() > 0 && media_->DisplayHeight() > 0) {
        const double width = static_cast<double>(media_->DisplayWidth()), height = static_cast<double>(media_->DisplayHeight());
        const double k = std::min(body.width / width, body.height / height);
        film = {(body.width - width * k) * 0.5, (body.height - height * k) * 0.5, width * k, height * k};
    }
    layers_->Update(renderer.Layers(), CaptionParts(cues_, film, body.height - inset, scale, *measure_, style), {}, body, scale);
    return &layers_->Root();
}

void Captions::Release() { layers_.reset(), measure_.reset(), cues_.clear(); }

} // namespace Lumen
