#include "Controls/ChaptersPopover.h"

#include "Controls/Look.h"
#include "Controls/Ramp.h"

#include <Glassier/Asset/Locations.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;

// It points at the item's top middle, so it stands over the item.
bool ChaptersPopover::Show(Platform::WindowHost& host, const Rect& button, const C::LabelMeasure& measure, std::function<void()> closed) {
    if (Open()) return true;
    chapters_.clear();
    for (const Chapter& chapter : media_->Chapters()) chapters_.push_back({chapter.title, chapter.start});
    if (chapters_.empty()) return false;
    host_ = &host, measure_ = &measure;
    if (!popover_) popover_ = std::make_unique<Platform::PopoverHost>(host);
    layout_ = C::LayoutTvChapters(chapters_, measure, host.Scale());
    scroll_ = {}, hovered_ = row_, pressed_ = -1;
    scroll_.SetGeometry({layout_.list.width, layout_.list.height}, {layout_.list.width, layout_.rowsHeight});
    const auto wheel = [this](Point at, double lines) {
        Runtime::ScrollEvent event;
        event.position = at, event.lines = lines;
        scroll_.OnScroll(event, Now());
    };
    if (scrolled_ != 0.0) wheel({}, scrolled_);
    TakePictures();
    Platform::PopoverRequest request;
    request.positioning = button;
    request.content = layout_.content;
    request.preferred = Material::PopoverEdge::Bottom;
    request.layers = [this](Platform::WindowRenderer& to, const Rect& content, Appearance scheme, double scale, std::string* error) { return Draw(to, content, scheme, scale, error); };
    request.pointer = [this](const Platform::PointerEvent& event) { Pointer(event); };
    request.wheel = [this, wheel](Point at, double lines) {
        wheel(at, lines);
        hovered_ = RowAt(at);
        popover_->Invalidate();
    };
    request.moving = [this] { return scroll_.Moving(Now()) || scroll_.HideIn(Now()).has_value(); };
    request.closed = std::move(closed);
    std::string failure;
    if (popover_->Show(std::move(request), kOverFilm, [](const std::function<void()>& run) { run(); }, &failure)) return true;
    std::fprintf(stderr, "Lumen: the chapters popover did not open: %s\n", failure.c_str());
    return false;
}

Render::Layer* ChaptersPopover::Draw(Platform::WindowRenderer& to, const Rect& content, Appearance scheme, double scale, std::string* error) {
    if (!layers_) {
        auto made = std::make_unique<C::ControlLayers>();
        if (!made->SetFonts(to.Context(), Asset::SystemFont(assets_), assets_, error)) return nullptr;
        layers_ = std::move(made);
    }
    const double now = Now();
    scroll_.Step(now, 1.0 / scale);
    const Point origin{content.x, content.y};
    std::vector<C::ControlOverlay> parts = C::TvChaptersParts(chapters_, layout_, origin, Scroll(scale), -1, scheme, *measure_, scale);
    // The row under the pointer, Lumen's own look in place of the library's square fill: the selection's in a continuous rounded rectangle 4
    // about the label (concentric with the thumbnail's corners of 8), its texts the selection's.
    if (hovered_ >= 0) {
        constexpr double kAbout = 4.0, kCorner = 12.0;
        const Rect label = C::TvChapterLabelFrame(layout_, static_cast<std::size_t>(hovered_), origin, Scroll(scale));
        const Rect& in = layout_.list;
        for (C::ControlOverlay& part : parts)
            if (!part.text.empty() && part.frame.y >= label.y && part.frame.y < label.y + label.height) part.color = {kSelection.content.r, kSelection.content.g, kSelection.content.b, part.color.a};
        C::ControlOverlay fill;
        fill.frame = {label.x - kAbout, label.y - kAbout, label.width + 2.0 * kAbout, label.height + 2.0 * kAbout};
        fill.cornerRadius = kCorner, fill.continuous = true;
        fill.color = kSelection.fill;
        fill.clip = Rect{origin.x + in.x - kAbout, origin.y + in.y, in.width + 2.0 * kAbout, in.height};
        parts.insert(parts.begin(), std::move(fill));
    }
    if (std::optional<C::ControlOverlay> knob = scroll_.Knob({origin.x + layout_.list.x, origin.y + layout_.list.y}, now, scheme)) parts.push_back(std::move(*knob));
    layers_->Update(to.Layers(), parts, {}, {content.x * 2.0 + content.width, content.y * 2.0 + content.height}, scale);
    return &layers_->Root();
}

void ChaptersPopover::Pointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    const int row = event.type == Type::Leave || event.type == Type::Cancel ? -1 : RowAt(event.position);
    if (event.type == Type::Down && event.button == 0) pressed_ = row;
    if (event.type == Type::Up && event.button == 0 && std::exchange(pressed_, -1) == row && row >= 0) {
        // Whole seconds, as Duration.components.seconds gives them.
        media_->Seek(std::floor(chapters_[static_cast<std::size_t>(row)].start));
        popover_->Close();
        return;
    }
    if (std::exchange(hovered_, row) != row) popover_->Invalidate();
}

int ChaptersPopover::RowAt(Point at) const { return C::TvChapterAt(layout_, chapters_.size(), at, Scroll(host_->Scale())); }

double ChaptersPopover::Scroll(double scale) const { return std::round(scroll_.Position().y * scale) / scale; }

void ChaptersPopover::Follow() {
    if (pictures_ && Open() && picturesShown_ != pictures_->Count()) TakePictures(), popover_->Invalidate();
}

// The pictures decoded by now put on the chapters.
void ChaptersPopover::TakePictures() {
    if (!pictures_) return;
    picturesShown_ = pictures_->Count();
    for (std::size_t i = 0; i < chapters_.size(); ++i)
        if (!chapters_[i].image) chapters_[i].image = pictures_->At(i), chapters_[i].imageKey = "chapter " + std::to_string(i);
}

void ChaptersPopover::Release() {
    if (popover_) popover_->Release();
    layers_.reset(), pictures_.reset(), popover_.reset();
}

} // namespace Lumen
