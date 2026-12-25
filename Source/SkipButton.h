#pragma once

// The button over a film's opening that goes to its end. It shows for a while when the opening begins, then with the controls. Its look is
// Lumen's own.
#include "FilmCard.h"
#include "Media/Media.h"
#include "Media/Place.h"
#include "Skips.h"

#include <Glassier/Runtime/Input.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

class SkipButton {
public:
    // What may be skipped is looked for on a thread when the chapters do not say it. `media` outlives it; `redraw` asks for a frame, from any
    // thread.
    SkipButton(Media& media, const Place& place, std::filesystem::path assets, std::function<void()> redraw);
    ~SkipButton();
    SkipButton(const SkipButton&) = delete;
    SkipButton& operator=(const SkipButton&) = delete;

    bool Update(const Stage& stage, bool controls, double bottom, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release() { card_->Release(); }
    bool Moving() const { return card_->Moving(); }
    bool Pointer(Glassier::Runtime::PointerPhase phase, Glassier::Point at) { return card_->Pointer(phase, at); }
    // Return skips.
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase);

private:
    struct Board;
    struct Model;
    // The part the film is in; none near its end, where there is nothing left to skip.
    std::optional<Skip> Here() const;
    void Press();

    Media& media_;
    std::shared_ptr<Board> board_;
    std::shared_ptr<Model> model_;
    std::optional<Skip> in_;   // the part it was last in, and since when
    double since_ = 0.0;
    bool shown_ = false;
    std::unique_ptr<FilmCard> card_;
};

} // namespace Lumen
