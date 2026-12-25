#pragma once

// The settings window's Add-ons pane: the list with what each gives and how it answers, an add-on added by its address, and whether
// torrents are played.

#include "Photon/AddOns.h"

#include <Glassier/Runtime/View.h>

#include <functional>

namespace Lumen::Photon {

struct AddOnsPane {
    AddOns* addOns = nullptr;
    std::function<void()> changed = {};   // whether torrents are played, or what is kept of them
    Glassier::Runtime::Element body();
    // What it shows is the list's: the window makes it again when that changes.
    bool operator==(const AddOnsPane&) const { return false; }
};

} // namespace Lumen::Photon
