#pragma once

// The places of a player's controls for the pointer, over Glassier's InputRouter: a press is its control's until the release, the front
// control under the pointer is the one hovered. The controls draw themselves; here they are only where their layout put them.
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <functional>
#include <optional>
#include <vector>

namespace Lumen {

class Targets {
public:
    // A control told of a pointer: its id, the phase, the point in the window and whether the point is on it.
    using Told = std::function<void(int id, Glassier::Runtime::PointerPhase phase, Glassier::Point at, bool inside)>;
    explicit Targets(Told told) : told_(std::move(told)) {}
    Targets(const Targets&) = delete;
    Targets& operator=(const Targets&) = delete;

    // A control's place, over those added before it; an empty one is not there. One control may have several.
    void Add(int id, const Glassier::Rect& frame, bool circle = false);
    // The places added since the last call are the ones there are now. While a press lasts and its control is not among them, the last ones stay.
    void Commit();

    // A pointer's event; true when a control was told.
    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at);
    // The control under the pointer, as of the last event or Commit.
    std::optional<int> Hovered() const { return hovered_; }

private:
    struct Place {
        int id = 0;
        Glassier::Rect frame;
        bool circle = false;
        bool Holds(Glassier::Point at) const;
        bool operator==(const Place& other) const;
    };
    struct Handler;
    std::vector<Place> next_, places_;
    Glassier::Runtime::InputRouter router_;
    Told told_;
    std::optional<int> hovered_, pressed_;
    std::optional<Glassier::Point> at_;   // the pointer, while it is in the window
};

} // namespace Lumen
