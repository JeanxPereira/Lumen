#pragma once

// What the add-ons find by words: every catalogue of films or series that can be searched is asked. Any thread; an answer is told by `changed`,
// from a thread of its own.

#include "Photon/Catalogues.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lumen::Photon {

class Search {
public:
    explicit Search(std::function<void()> changed);
    ~Search();
    Search(const Search&) = delete;
    Search& operator=(const Search&) = delete;

    // The words that are searched from now on, sent once they have stood for `after`: not every letter typed is a search. None: nothing is.
    void Ask(std::vector<Addon> addOns, std::string words, std::chrono::milliseconds after = std::chrono::milliseconds(350));
    // What was found, in the add-ons' order and their own, each title once. The last words' stays until something is known of the new ones.
    Listings Read() const;
    bool Asking() const;
    // The names of the add-ons that failed.
    std::vector<std::string> Silent() const;

private:
    struct Board;
    std::shared_ptr<Board> board_;
};

} // namespace Lumen::Photon
