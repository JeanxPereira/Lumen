#pragma once

// The add-ons' subtitles for a film that plays, added to its tracks as they are found, and the one a person had chosen shown again.

#include "Library.h"
#include "Media/Media.h"
#include "Photon/Client.h"

#include <memory>
#include <optional>
#include <vector>

namespace Lumen {

class AddOnSubtitles {
public:
    // They are asked on a thread. `media` outlives it; `wish`: what is shown once it is found, unless another track was chosen meanwhile.
    AddOnSubtitles(Media& media, std::vector<Photon::Addon> addOns, Photon::Film film, Photon::Stream stream, std::optional<ChosenSubtitles> wish);
    ~AddOnSubtitles();
    AddOnSubtitles(const AddOnSubtitles&) = delete;
    AddOnSubtitles& operator=(const AddOnSubtitles&) = delete;

    // The one shown, or the wish while it may still come true, or when no add-on had it; none when none is shown or it is the film's own.
    std::optional<ChosenSubtitles> Chosen() const;

private:
    struct Board;
    std::shared_ptr<Board> board_;
};

} // namespace Lumen
