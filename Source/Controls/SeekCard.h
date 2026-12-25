#pragma once

// Over the timeline, where the pointer is: the film's picture there and its time. Neither AVKit nor the TV app has one in a window: its
// look is Lumen's own.
#include "Controls/Ramp.h"
#include "Controls/Style.h"
#include "Media/SeekPictures.h"

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

class SeekCard {
public:
    // `redraw` asks for a frame, from any thread. `media` outlives it.
    SeekCard(const Media& media, Place place, std::filesystem::path assets, std::function<void()> redraw);

    // Its layer added to `order` while it is seen.
    bool Update(const Stage& stage, const std::optional<Style::Pointed>& at, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release();
    bool Moving() const;

private:
    struct Model;
    const Media& media_;
    std::filesystem::path assets_;
    std::shared_ptr<Model> model_;
    bool on_ = false, made_ = false;
    Glassier::Rect frame_;
    Ramp shown_{0.0, 0.15, Glassier::Components::EaseInEaseOutPoints};
    std::unique_ptr<Glassier::Components::HostingView> view_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
    Place place_;
    std::function<void()> redraw_;
    std::unique_ptr<SeekPictures> pictures_;   // none until the first is asked for; last: its thread asks for frames
};

} // namespace Lumen
