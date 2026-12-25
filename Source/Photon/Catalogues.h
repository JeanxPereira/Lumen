#pragma once

// What the add-ons that are on offer to look through: their catalogues of films and series, a page at a time, and what they tell of a title.
// Any thread; an answer is told by `changed`, from a thread of its own.

#include "Photon/Client.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lumen::Photon {

// A catalogue as far as it was read.
struct Listing {
    std::string id;                  // among all; it holds the add-on's address, and is not shown
    std::string addOn, name, type;   // the add-on's name, the catalogue's, and "movie" or "series"
    std::vector<Meta> metas;
    bool ended = false;              // there are no more pages
};
using Listings = std::vector<std::shared_ptr<const Listing>>;

class Catalogues {
public:
    explicit Catalogues(std::function<void()> changed);
    ~Catalogues();
    Catalogues(const Catalogues&) = delete;
    Catalogues& operator=(const Catalogues&) = delete;

    // The add-ons to ask, in their order. What was read of them stays, what did not answer is asked again.
    void Ask(std::vector<Addon> addOns);
    // Those that answered with something, in the add-ons' order and their own.
    Listings Read() const;
    // The next page of one, unless it is on its way.
    void More(const std::string& id);
    // All that is told of a title, from the first add-on that knows it.
    void Look(const std::string& type, const std::string& id);
    // No add-on knew it, or none answered; false again once it is asked for again.
    bool Unknown(const std::string& type, const std::string& id) const;
    // None until then, or when no one knew it.
    std::shared_ptr<const Meta> Looked(const std::string& type, const std::string& id) const;

private:
    struct Board;
    std::shared_ptr<Board> board_;
};

} // namespace Lumen::Photon
