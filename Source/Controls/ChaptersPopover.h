#pragma once

// The TV app's chapters in a popover over their button: the list scrolls, a click on a chapter seeks to it and closes the popover.
#include "Media/ChapterPictures.h"
#include "Media/Media.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TvPlayerControls.h>
#include <Glassier/Platform/PopoverHost.h>
#include <Glassier/Platform/WindowHost.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Lumen {

class ChaptersPopover {
public:
    ChaptersPopover(std::shared_ptr<Media> media, std::filesystem::path assets) : media_(std::move(media)), assets_(std::move(assets)) {}
    // The pictures the list shows beside the titles.
    void SetPictures(std::shared_ptr<ChapterPictures> pictures) { pictures_ = std::move(pictures); }

    // Opens it, pointing at `button`; `measure` outlives it. False when the film has no chapters or it cannot open.
    bool Show(Glassier::Platform::WindowHost& host, const Glassier::Rect& button, const Glassier::Components::LabelMeasure& measure, Glassier::Appearance appearance,
              std::function<void()> closed);
    bool Open() const { return popover_ && popover_->Open(); }
    // A chapter's picture came: the open list shows it.
    void Follow();
    void Release();

    // A check's: the next list opens scrolled by a wheel's lines, with a row as the pointer over it shows.
    void SetScrolled(double lines) { scrolled_ = lines; }
    void SetHovered(int row) { row_ = row; }

private:
    Glassier::Render::Layer* Draw(Glassier::Platform::WindowRenderer& to, const Glassier::Rect& content, Glassier::Appearance scheme, double scale, std::string* error);
    void Pointer(const Glassier::Platform::PointerEvent& event);
    int RowAt(Glassier::Point at) const;
    // Where the list is drawn: the scroll's position at whole pixels.
    double Scroll(double scale) const;
    void TakePictures();

    std::shared_ptr<Media> media_;
    std::filesystem::path assets_;
    std::shared_ptr<ChapterPictures> pictures_;
    std::size_t picturesShown_ = 0;
    Glassier::Platform::WindowHost* host_ = nullptr;
    const Glassier::Components::LabelMeasure* measure_ = nullptr;
    std::unique_ptr<Glassier::Platform::PopoverHost> popover_;
    std::unique_ptr<Glassier::Components::ControlLayers> layers_;
    std::vector<Glassier::Components::TvChapter> chapters_;
    Glassier::Components::TvChaptersLayout layout_;
    Glassier::Components::ScrollModel scroll_;
    int hovered_ = -1, pressed_ = -1;
    double scrolled_ = 0.0;
    int row_ = -1;
};

} // namespace Lumen
