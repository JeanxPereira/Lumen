#pragma once

// The card over a film's credits that offers the next episode, and begins it when the film is over. Its look is Lumen's own.
#include "Controls/Style.h"
#include "FilmCard.h"
#include "Following.h"
#include "Media/Media.h"
#include "Media/Stills.h"

#include <Glassier/Runtime/Input.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Lumen {

class UpNext {
public:
    struct Actions {
        std::function<void(const Following&, bool byItself)> open;   // the film in this one's place
        std::function<bool()> goesOn;                 // whether it may begin by itself
        std::function<void()> giveUp;                 // which is no longer wanted
        std::function<void()> redraw;                 // a frame wanted, from any thread
    };
    // The next one is looked for on a thread. `media` outlives it.
    UpNext(Media& media, const Place& place, std::vector<Photon::Addon> addOns, std::filesystem::path assets, Actions actions);
    ~UpNext();
    UpNext(const UpNext&) = delete;
    UpNext& operator=(const UpNext&) = delete;

    // Its layer added to `order` when it shows; `bottom`: what the controls keep free under it.
    bool Update(const Stage& stage, double bottom, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release() { card_->Release(); }
    bool Moving() const { return card_->Moving(); }

    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at) { return card_->Pointer(phase, at); }
    // Return plays the next one, Escape puts the card away.
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase);

    // None until it was found, or when nothing follows.
    std::optional<Following> Next() const;
    void Play();
    // It is being opened in this film's place.
    bool Opening() const;
    // It did not open; `why`, for the person: empty when it is no longer wanted.
    void Refused(std::string why);

private:
    struct Board;
    struct Model;
    bool Offered() const;
    void PutAway();
    void Open(bool byItself);
    bool Begins() const { return begins_ && PlaysOn() && actions_.goesOn(); }
    void Tell(const Stage& stage);

    Media& media_;
    Actions actions_;
    std::shared_ptr<Board> board_;
    std::shared_ptr<Model> model_;
    std::optional<double> from_;
    const bool begins_;           // by itself, unless the person does not want that
    bool away_ = false;           // put away
    std::pair<bool, bool> told_{false, false};   // what the card last said: it opens, it did not
    std::unique_ptr<FilmCard> card_;
    std::unique_ptr<Stills> stills_;   // last: its thread asks for frames
};

} // namespace Lumen
