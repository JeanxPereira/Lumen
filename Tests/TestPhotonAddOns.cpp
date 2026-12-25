// The person's list of add-ons (Photon/AddOns.h).
#include "Photon/AddOns.h"

#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace Lumen::Photon;
using namespace std::chrono_literals;

namespace {

Addon Made(const std::string& address, const std::string& name) {
    Addon addon;
    addon.address = address;
    addon.json = R"({"id":"x","name":")" + name + R"(","version":"1.0.0","resources":["stream"],"types":["movie"]})";
    REQUIRE(ParseManifest(addon.json, &addon.manifest, nullptr));
    return addon;
}

std::string Names(const std::vector<Kept>& list) {
    std::string names;
    for (const Kept& kept : list) names += (names.empty() ? "" : " ") + kept.addon.manifest.name + (kept.on ? "" : "(off)");
    return names;
}

} // namespace

TEST_SUITE_BEGIN("add-ons");

TEST_CASE("add-ons: the built-in one is there from the start, off") {
    CHECK(Names(FromValue(nullptr)) == "Cinemeta(off)");
}

TEST_CASE("add-ons: the list is kept with its order, its switches and its manifests") {
    std::vector<Kept> list = FromValue(nullptr);
    Put(list, Made("https://a.example/key=1/manifest.json", "A"));
    Put(list, Made("https://b.example/manifest.json", "B"));
    list[1].on = false;
    Move(list, "https://b.example/manifest.json", -5);
    CHECK(Names(list) == "B Cinemeta(off) A(off)");
    Glassier::Asset::Value value = ToValue(list);
    const std::vector<Kept> again = FromValue(&value);
    CHECK(Names(again) == "B Cinemeta(off) A(off)");
    CHECK(again[2].addon.address == "https://a.example/key=1/manifest.json");
    CHECK(again[2].addon.manifest.Supports({"stream", "movie", "tt1", {}}));
    // The same address once more is the same add-on, on.
    list = again;
    Put(list, Made("https://a.example/key=1/manifest.json", "A2"));
    CHECK(Names(list) == "B Cinemeta(off) A2");
    Move(list, "https://b.example/manifest.json", 1);
    CHECK(Names(list) == "Cinemeta(off) B A2");
    // What is no add-on is passed over, one whose manifest is spoiled is known by its server.
    value.items[0].entries["Manifest"].text = "{";
    value.items[2].entries["Address"].text = "file:///c:/manifest.json";
    CHECK(Names(FromValue(&value)) == "b.example Cinemeta(off)");
}

TEST_CASE("add-ons: only the server of an address is shown") {
    CHECK(ServerOf("https://me:secret@a.example:8080/key=secret/manifest.json?token=secret") == "a.example:8080");
    CHECK(ServerOf("https://a.example?x=me@b") == "a.example");
    CHECK(ConfigureAddress("https://a.example/key=1/manifest.json?t=2") == "https://a.example/key=1/configure");
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("add-ons-server");

namespace {

// Waits for what the list's threads tell.
struct Heard {
    std::mutex mutex;
    std::condition_variable told;
    int times = 0;
    std::function<void()> Teller() {
        return [this] {
            const std::lock_guard<std::mutex> lock(mutex);
            ++times, told.notify_all();
        };
    }
    template <typename Until>
    bool Wait(Until until) {
        const auto end = std::chrono::steady_clock::now() + 10s;
        while (!until()) {
            std::unique_lock<std::mutex> lock(mutex);
            if (told.wait_for(lock, 20ms) == std::cv_status::timeout && std::chrono::steady_clock::now() > end) return false;
        }
        return true;
    }
};

std::string Server() {
    REQUIRE_MESSAGE(std::getenv("GLASSIER_PREFERENCES") != nullptr, "run by Tests/TestAddon/Run.mjs");
    return std::getenv("TEST_ADDON");
}

} // namespace

TEST_CASE("add-ons: one is looked at, taken, kept, turned off and removed") {
    const std::string address = Server() + "/settings/q=1/manifest.json";
    Heard heard;
    {
        AddOns addOns(heard.Teller());
        addOns.Look("  " + address + "\n");
        REQUIRE(heard.Wait([&] { return addOns.Offered().state == Offer::State::Ready; }));
        CHECK(addOns.Rows().size() == 1);   // nothing is kept before it is taken
        addOns.Accept();
        CHECK(addOns.Offered().state == Offer::State::None);
        REQUIRE(addOns.Rows().size() == 2);
        CHECK(addOns.Rows()[1].health == Health::Good);
    }
    AddOns addOns(heard.Teller());
    REQUIRE(addOns.Rows().size() == 2);
    CHECK(addOns.Rows()[1].kept.addon.manifest.name == "Lumen Test Addon");
    CHECK(addOns.Rows()[1].health == Health::Unasked);
    addOns.Check();
    CHECK(heard.Wait([&] { return addOns.Rows()[1].health == Health::Good; }));
    CHECK(addOns.Rows()[0].health == Health::Unasked);   // off: its server heard nothing
    addOns.Turn(address, false);
    CHECK_FALSE(addOns.Rows()[1].kept.on);
    addOns.Remove(address), addOns.Remove(std::string(kCinemeta));
    CHECK(addOns.Rows().size() == 1);
}

TEST_CASE("add-ons: an address that is none says why, and one given up is forgotten") {
    Heard heard;
    AddOns addOns(heard.Teller());
    addOns.Look(Server() + "/nothing/manifest.json");
    REQUIRE(heard.Wait([&] { return addOns.Offered().state == Offer::State::Failed; }));
    CHECK_FALSE(addOns.Offered().trouble.empty());
    addOns.Accept();
    CHECK(addOns.Rows().size() == 1);
    addOns.Look(Server() + "/manifest.json");
    addOns.Dismiss();
    std::this_thread::sleep_for(500ms);
    CHECK(addOns.Offered().state == Offer::State::None);
}

TEST_SUITE_END();
