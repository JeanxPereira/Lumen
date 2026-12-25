#pragma once

// What Lumen lays over a film's lower trailing corner for a while, and is pressed: a view that fades in and out, its place in the window, and
// the pointer's events that are its own.
#include "Controls/Ramp.h"
#include "Controls/Style.h"

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Runtime/Input.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lumen {

class FilmCard {
public:
    // The card's size in a window's; it keeps 16 from the trailing edge.
    FilmCard(std::filesystem::path assets, Glassier::Runtime::Element view, std::function<Glassier::Size(Glassier::Size body)> size);

    // Its layer added to `order` while it is seen; `bottom`: what is kept free under it.
    bool Update(const Stage& stage, bool shown, double bottom, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release();
    bool Moving() const;
    // True when the event was the card's: a press on it, until it ends.
    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at);

private:
    std::filesystem::path assets_;
    double bottom_ = 0.0;
    bool on_ = false, made_ = false, taken_ = false;   // taken: a press began on it
    Glassier::Rect frame_;
    Ramp shown_{0.0, 0.25, Glassier::Components::EaseInEaseOutPoints};
    std::unique_ptr<Glassier::Components::HostingView> view_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
};

// Lumen's button on a card, white with black content, or faint; its title is bold.
Glassier::Runtime::Element CardButton(std::string title, bool main, double width, std::function<void()> action);

} // namespace Lumen
