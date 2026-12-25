// The controls' places for the pointer (Controls/Targets.h).
#include "Controls/Targets.h"

#include <doctest/doctest.h>

#include <vector>

using namespace Lumen;
using Glassier::Runtime::PointerPhase;

namespace {

struct Seen {
    int id;
    PointerPhase phase;
    bool inside;
    bool operator==(const Seen&) const = default;
};

} // namespace

TEST_CASE("targets: the front control is pressed, and a press is its own until the release") {
    std::vector<Seen> seen;
    Targets targets([&](int id, PointerPhase phase, Glassier::Point, bool inside) { seen.push_back({id, phase, inside}); });
    targets.Add(1, {0.0, 0.0, 100.0, 40.0});
    targets.Add(2, {60.0, 0.0, 40.0, 40.0}, true);
    targets.Commit();
    targets.Pointer(PointerPhase::Move, {80.0, 20.0});
    CHECK(targets.Hovered() == 2);
    targets.Pointer(PointerPhase::Move, {61.0, 1.0});   // the circle's corner is the one behind
    CHECK(targets.Hovered() == 1);
    targets.Pointer(PointerPhase::Down, {80.0, 20.0});
    seen.clear();
    targets.Pointer(PointerPhase::Drag, {10.0, 20.0});
    targets.Pointer(PointerPhase::Up, {10.0, 200.0});
    REQUIRE(seen.size() >= 2);
    CHECK(seen[0] == Seen{2, PointerPhase::Drag, false});
    CHECK(seen[1] == Seen{2, PointerPhase::Up, false});
    CHECK_FALSE(targets.Hovered());
}

TEST_CASE("targets: a control that goes under a held press stays until the release, and one that comes under a resting pointer is hovered") {
    std::vector<Seen> seen;
    Targets targets([&](int id, PointerPhase phase, Glassier::Point, bool inside) { seen.push_back({id, phase, inside}); });
    targets.Pointer(PointerPhase::Move, {10.0, 10.0});
    CHECK_FALSE(targets.Hovered());
    targets.Add(1, {0.0, 0.0, 20.0, 20.0});
    targets.Commit();
    CHECK(targets.Hovered() == 1);
    targets.Pointer(PointerPhase::Down, {10.0, 10.0});
    targets.Commit();
    seen.clear();
    targets.Pointer(PointerPhase::Up, {10.0, 10.0});
    REQUIRE_FALSE(seen.empty());
    CHECK(seen[0] == Seen{1, PointerPhase::Up, true});
    targets.Commit();
    CHECK_FALSE(targets.Hovered());
    seen.clear();
    targets.Pointer(PointerPhase::Down, {10.0, 10.0});
    CHECK(seen.empty());
}
