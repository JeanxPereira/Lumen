#pragma once

// The person's add-ons: which they are, in their order, which are on, and how each answered last. The list is kept in the preferences
// (domain "Lumen", key "AddOns") with each manifest as it came, so it is whole without the network. An address can hold a password or a
// key: it is kept there, given to its own server and shown nowhere (ServerOf is).

#include "Photon/Client.h"

#include <Glassier/Asset/PropertyList.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen::Photon {

// Stremio's own catalogue, which knows films and series by IMDb's ids. It is always in the list and is not asked before the person turns it on.
inline constexpr std::string_view kCinemeta = "https://v3-cinemeta.strem.io/manifest.json";

struct Kept {
    Addon addon;
    bool on = true;
    bool BuiltIn() const { return addon.address == kCinemeta; }
};

Glassier::Asset::Value ToValue(const std::vector<Kept>& list);
// What is not an add-on is left out; the built-in one is put first, off, when it is not there.
std::vector<Kept> FromValue(const Glassier::Asset::Value* value);
// An add-on with the address of one in the list takes its place, else it goes last.
void Put(std::vector<Kept>& list, Addon addon);
// Moved by so many places, as far as the list goes.
void Move(std::vector<Kept>& list, std::string_view address, int by);
// What an add-on gives, for its row: "Catalogs, Streams".
std::string Offers(const Manifest& manifest);

enum class Health { Unasked, Asking, Good, Slow, Failing };

struct Row {
    Kept kept;
    Health health = Health::Unasked;
    std::string trouble;   // Failing: why
};

// An add-on whose address was given, until the person takes it or not.
struct Offer {
    enum class State { None, Asking, Ready, NeedsSettings, Failed };
    State state = State::None;
    Addon addon;
    std::string trouble;   // Failed: why
};

// Any thread. Nothing here waits for the network: an answer is told by `changed`, from a thread of its own.
class AddOns {
public:
    explicit AddOns(std::function<void()> changed);
    ~AddOns() { Close(); }
    // Requests on their way are given up, and `changed` is not called after.
    void Close();
    AddOns(const AddOns&) = delete;
    AddOns& operator=(const AddOns&) = delete;

    std::vector<Row> Rows() const;
    // Those that are on and said who they are, in order.
    std::vector<Addon> Active() const;
    // Another number once that list may be another.
    std::uint64_t Revision() const;
    Offer Offered() const;

    // The add-on at an address is asked who it is; nothing is kept before Accept.
    void Look(std::string typed);
    void Accept();
    void Dismiss();

    void Turn(const std::string& address, bool on);
    void Move(const std::string& address, int by);
    // The built-in one stays.
    void Remove(const std::string& address);
    // Those that are on and were not asked for some minutes are asked for their manifests again.
    void Check();

private:
    struct Board;
    static void Ask(const std::shared_ptr<Board>& board, const std::string& address);
    std::shared_ptr<Board> board_;   // shared with the threads that wait for an answer
};

} // namespace Lumen::Photon
