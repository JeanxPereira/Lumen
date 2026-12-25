#pragma once

// The next episode offered over a film's credits, and begun by itself. Over AVKit's controls a card does it, of Lumen's own look, when the film
// is over; in the TV style a page, once its countdown is (PostPlay.h).
#include "Controls/Style.h"
#include "FilmCard.h"
#include "Following.h"
#include "Media/Media.h"
#include "Media/Stills.h"
#include "PostPlay.h"

#include <Glassier/Runtime/Input.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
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

    // First in a frame: what is offered now, and the page's layer, which lies under the film. `page`: in place of the card.
    bool UpdatePage(const Stage& stage, bool page, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    // The card's layer added to `order` when it shows; `bottom`: what the controls keep free under it.
    bool Update(const Stage& stage, double bottom, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release() { card_->Release(), page_->Release(); }
    bool Moving() const { return card_->Moving() || page_->Moving(); }
    // The seconds until the countdown next shows.
    std::optional<double> Wake() const;
    const PostPlay& Page() const { return *page_; }

    // `film`: where the film is, on the page.
    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at, const Glassier::Rect& film);
    // Return plays the next one, Escape puts the offer away.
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
    bool Offered() const;
    void PutAway();
    void Open(bool byItself);
    bool Begins() const { return begins_ && PlaysOn() && actions_.goesOn(); }
    bool Counts() const { return paged_ && Offered() && !opening_ && !refused_ && Begins(); }
    // Where the credits begin, by their sound, looked for on a thread once the film is half over.
    void SeekCredits();
    void AskPictures(const Following& next);
    void Tell(const Stage& stage);

    Media& media_;
    Actions actions_;
    std::shared_ptr<Board> board_;
    std::shared_ptr<OfferModel> model_;
    std::optional<double> from_, pageFrom_;       // the second each is offered from
    std::filesystem::path unread_;               // the film's file, while its credits are to be looked for
    const bool begins_;           // by itself, unless the person does not want that
    bool paged_ = false;          // the page and not the card
    bool away_ = false;           // put away
    bool opening_ = false, refused_ = false;
    std::string why_;             // it did not open
    double counted_ = 0.0;        // the countdown's seconds, and
    std::optional<double> countedAt_;   // when they were last added to; none: it stands
    std::unique_ptr<PostPlay> page_;
    std::unique_ptr<FilmCard> card_;
    std::unique_ptr<Stills> stills_;   // last: its thread asks for frames
};

} // namespace Lumen
