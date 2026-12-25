#pragma once

// A film in the player's window: the file playing, its picture, its subtitles and both styles of controls over it.
#include "Captions.h"
#include "Controls/AvControls.h"
#include "Controls/Menus.h"
#include "Controls/TvControls.h"
#include "Library.h"
#include "Media/Media.h"
#include "Video/VideoLayer.h"

#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>

namespace Lumen {

struct Showing {
    // `redraw` asks for a frame, from any thread.
    Showing(std::shared_ptr<Media> film, Place from, const std::shared_ptr<Menus>& menus, const std::filesystem::path& assets, std::function<void()> redraw);
    ~Showing();
    Showing(const Showing&) = delete;
    Showing& operator=(const Showing&) = delete;

    // The window's size for it: the picture's, no larger than 1280 by 720.
    Glassier::Size Body() const;
    // A file as the library keeps it now, and taken up as it was left. A film from an address is not kept (open seam: what names it is not its
    // address, which expires).
    Seen Now() const;
    void TakeUp(const Seen& seen);
    void Release();

    std::shared_ptr<Media> media;
    Place place;
    VideoLayer video;
    Captions captions;
    AvControls av;
    TvControls tv;
};

// What a film is called: its title tag, else its file's name.
std::string NameOf(const Media& media, const std::filesystem::path& file);

} // namespace Lumen
