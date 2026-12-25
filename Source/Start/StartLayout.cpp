#include "Start/StartLayout.h"

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <optional>
#include <string>

namespace Lumen {

namespace {

using Glassier::Asset::Value;
namespace Preferences = Glassier::Platform::Preferences;

constexpr const char* kNames[] = {"Stage", "Shelf", "Light"};

std::atomic<StartLayout>& Active() {
    static std::atomic<StartLayout> active = [] {
        const std::optional<Value> kept = Preferences::CopyValue("Lumen", "StartScreen");
        if (kept && kept->kind == Value::Kind::String)
            for (std::size_t i = 0; i < std::size(kNames); ++i)
                if (kept->text == kNames[i]) return static_cast<StartLayout>(i);
        return StartLayout::Stage;
    }();
    return active;
}

} // namespace

StartLayout ChosenStartLayout() { return Active(); }

void ChooseStartLayout(StartLayout layout) {
    Active() = layout;
    Value value;
    value.kind = Value::Kind::String, value.text = kNames[static_cast<std::size_t>(layout)];
    std::string error;
    if (!Preferences::SetValue("Lumen", "StartScreen", value, &error)) std::fprintf(stderr, "Lumen: the start screen was not kept: %s\n", error.c_str());
}

std::size_t ShelfColumns(double width) { return static_cast<std::size_t>(std::max(1.0, (width + kShelfGap) / (kShelfCard + kShelfGap))); }

} // namespace Lumen
