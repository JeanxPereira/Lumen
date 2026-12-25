#pragma once

// Every stream the add-ons have of a film, for a person to choose from. Any thread; an answer is told by `changed`, from a thread of its own.

#include "Photon/FindStreams.h"
#include "Photon/Version.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lumen::Photon {

struct StreamGroup {
    std::string addOn;             // its name; empty for the streams that came with what is told of the title
    std::vector<Stream> streams;   // those this player plays, in the add-on's order
    std::vector<Sharpness> sharp;  // of each of them
};
// Those there are among them, the sharpest first.
std::vector<Sharpness> SharpnessesOf(const std::vector<StreamGroup>& groups);
struct StreamList {
    std::vector<StreamGroup> groups;    // in the add-ons' order, those that have any
    std::vector<std::string> silent;    // the names of the add-ons that failed
    std::size_t torrents = 0;           // how many are left out for being one
    bool asking = false;
    std::string why;                    // for the person, when all answered and there are none
};

class Streams {
public:
    explicit Streams(std::function<void()> changed);
    ~Streams();
    Streams(const Streams&) = delete;
    Streams& operator=(const Streams&) = delete;

    // The film whose streams are listed from now on. The same one again: the list there is stays until every add-on answered, for the addresses
    // in it expire.
    void Ask(std::vector<Addon> addOns, Wanted wanted);
    // Never null.
    std::shared_ptr<const StreamList> Read() const;

private:
    struct Board;
    std::shared_ptr<Board> board_;
};

} // namespace Lumen::Photon
