#pragma once

// The settings window's Add-ons pane: the list with what each gives and how it answers, and an add-on added by its address.

#include "Photon/AddOns.h"

#include <Glassier/Runtime/View.h>

namespace Lumen::Photon {

struct AddOnsPane {
    AddOns* addOns = nullptr;
    Glassier::Runtime::Element body();
    // What it shows is the list's: the window makes it again when that changes.
    bool operator==(const AddOnsPane&) const { return false; }
};

} // namespace Lumen::Photon
