#include "Controls/Targets.h"

#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Lumen {

using namespace Glassier;
using Runtime::PointerPhase;

struct Targets::Handler final : Runtime::InputHandler {
    Handler(Targets& targets, const Place& of) : owner(targets), place(of) {}
    bool Contains(Point point, Size) const override { return place.Holds({place.frame.x + point.x, place.frame.y + point.y}); }
    void OnPointer(PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        const Point at{place.frame.x + point.x, place.frame.y + point.y};
        if (phase == PointerPhase::Leave) {
            if (owner.hovered_ == place.id) owner.hovered_.reset();
        } else if (phase == PointerPhase::Move) owner.hovered_ = place.id;
        else if (phase == PointerPhase::Down) owner.hovered_ = owner.pressed_ = place.id;
        else if (phase != PointerPhase::Drag) owner.pressed_.reset();
        const bool inside = std::ranges::any_of(owner.places_, [&](const Place& p) { return p.id == place.id && p.Holds(at); });
        owner.told_(place.id, phase, at, inside);
    }
    Targets& owner;
    Place place;
};

bool Targets::Place::Holds(Point at) const {
    if (at.x < frame.x || at.y < frame.y || at.x >= frame.x + frame.width || at.y >= frame.y + frame.height) return false;
    const double dx = at.x - frame.x - frame.width * 0.5, dy = at.y - frame.y - frame.height * 0.5;
    return !circle || dx * dx + dy * dy <= frame.width * frame.width * 0.25;
}

bool Targets::Place::operator==(const Place& other) const {
    return id == other.id && circle == other.circle && frame.x == other.frame.x && frame.y == other.frame.y && frame.width == other.frame.width && frame.height == other.frame.height;
}

void Targets::Add(int id, const Rect& frame, bool circle) {
    if (frame.width > 0.0 && frame.height > 0.0) next_.push_back({id, frame, circle});
}

void Targets::Commit() {
    std::vector<Place> now = std::exchange(next_, {});
    const auto has = [&](int id) { return std::ranges::any_of(now, [&](const Place& p) { return p.id == id; }); };
    if (now == places_ || (pressed_ && !has(*pressed_))) return;
    places_ = std::move(now);
    Runtime::DrawList list;
    for (std::size_t i = 0; i < places_.size(); ++i) {
        Runtime::DrawItem item;
        // A control's places in their order keep their nodes, whatever else comes or goes.
        const auto before = std::count_if(places_.begin(), places_.begin() + static_cast<std::ptrdiff_t>(i), [&](const Place& p) { return p.id == places_[i].id; });
        item.node = static_cast<std::uint64_t>(places_[i].id) * 16 + static_cast<std::uint64_t>(before) + 1;
        item.frame = places_[i].frame, item.input = std::make_shared<Handler>(*this, places_[i]);
        list.push_back(std::move(item));
    }
    router_.SetList(list, {});
    if (pressed_) return;
    // What came or went under a pointer at rest.
    hovered_.reset();
    if (at_) router_.Pointer(PointerPhase::Move, *at_);
}

bool Targets::Pointer(PointerPhase phase, Point at) {
    if (phase == PointerPhase::Leave || phase == PointerPhase::Cancel) at_.reset();
    else at_ = at;
    return router_.Pointer(phase, at);
}

} // namespace Lumen
