#pragma once

// The TV style's end of an episode, as the TV app has it: the next one's page over the window, on which the film goes on small in a corner. The
// numbers are VideosUI's (PostPlayTemplateController, macOS 27.2.1); where its words stand, at the bottom's leading end, is not read but
// follows from their margins.
#include "Controls/Ramp.h"
#include "Controls/Style.h"

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

// The next episode as the card and the page show it.
struct Offer {
    std::string episode, title, note;   // the note: when it begins, or why it did not
    std::shared_ptr<const Glassier::Image> picture, backdrop, logo;
    double width = 0.0;                 // the card's, and
    double across = 0.0, down = 0.0;    // the page's size
    double scale = 1.0;
    std::optional<double> left;         // of the countdown, 1 to 0; none: it waits for the person
    bool opening = false, refused = false;
    bool operator==(const Offer&) const = default;
};

struct OfferModel {
    Offer offer;
    std::function<void()> play, putAway;
    std::function<void()> cardChanged, pageChanged;
};

class PostPlay {
public:
    static constexpr double kCountdown = 10.0;   // seconds
    static constexpr int kSteps = 140;           // the ring's, one for each pixel it goes round
    static constexpr double kBeforeEnd = 20.0;   // when no chapter says where the credits begin

    PostPlay(std::filesystem::path assets, std::shared_ptr<OfferModel> model);

    // The page's layer added to `order` while it is seen: what lies under the film.
    bool Update(const Stage& stage, bool on, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release();
    bool Shown() const { return made_; }
    bool Moving() const;
    // The film, which has the frame `full` without the page, and its corners' radius.
    Glassier::Rect Film(const Glassier::Rect& full, Glassier::Size body, double now) const;
    double Radius(double now) const { return 8.0 * shrunk_.Value(now); }
    bool Settled(double now) const { return !shrunk_.Moving(now); }

    // The page takes every event while it is there; a click on `film` puts it away, null when there is none.
    void Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at, const Glassier::Rect* film);

private:
    std::filesystem::path assets_;
    std::shared_ptr<OfferModel> model_;
    bool on_ = false, made_ = false, pressed_ = false;   // pressed: on the film
    Ramp shrunk_{0.0, 0.33, Glassier::Components::EaseInEaseOutPoints};
    std::unique_ptr<Glassier::Components::HostingView> view_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
};

} // namespace Lumen
