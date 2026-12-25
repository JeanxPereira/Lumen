#pragma once

// A film in the player's window: the file playing, its picture, its subtitles and both styles of controls over it.
#include "AddOnSubtitles.h"
#include "Captions.h"
#include "Controls/AvControls.h"
#include "Controls/Menus.h"
#include "Controls/SeekCard.h"
#include "Controls/TvControls.h"
#include "Library.h"
#include "Media/Media.h"
#include "SkipButton.h"
#include "UpNext.h"
#include "Video/VideoLayer.h"

#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Lumen {

struct Showing {
    // `redraw` asks for a frame, from any thread.
    Showing(std::shared_ptr<Media> film, Place from, const std::shared_ptr<Menus>& menus, const std::filesystem::path& assets, std::function<void()> redraw);
    ~Showing();
    Showing(const Showing&) = delete;
    Showing& operator=(const Showing&) = delete;

    // The window's size for it: the picture's, no larger than 1280 by 720.
    Glassier::Size Body() const;
    // The film as the library keeps it now, and taken up as it was left; its tracks too, when it is the same file.
    Seen Now() const;
    void TakeUp(const Seen& seen);
    // The add-ons asked for its subtitles; `wish`: those it is to show.
    void AskSubtitles(std::vector<Photon::Addon> addOns, std::optional<ChosenSubtitles> wish);
    void Release();

    std::shared_ptr<Media> media;
    Place place;
    bool keeps = true;   // the library is told of it
    VideoLayer video;
    Captions captions;
    AvControls av;
    TvControls tv;
    std::unique_ptr<AddOnSubtitles> added;   // null: no one is asked
    std::unique_ptr<UpNext> next;            // the episode after it
    std::unique_ptr<SkipButton> skip;        // over its opening
    SeekCard seek;                           // over the timeline
};

// What a film is called: its title tag, else its file's name.
std::string NameOf(const Media& media, const std::filesystem::path& file);

} // namespace Lumen
