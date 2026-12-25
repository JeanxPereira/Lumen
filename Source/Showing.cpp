#include "Showing.h"

#include "Catalogue/FileName.h"

#include "Media/ChapterPictures.h"

#include <Glassier/Components/TvPlayerControls.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace Lumen {

using namespace Glassier;

namespace {

constexpr Size kLargestBody{1280.0, 720.0};
constexpr Size kSoundBody{480.0, 270.0};   // a sound alone

} // namespace

Showing::Showing(std::shared_ptr<Media> film, Place from, const std::shared_ptr<Menus>& menus, const std::filesystem::path& assets, std::function<void()> redraw)
    : media(std::move(film)), place(std::move(from)), captions(media, assets), av(media, menus, assets), tv(media, menus, assets), seek(*media, place, assets, redraw) {
    // The chapters' pictures, decoded beside the playing, at twice the list's thumbnail. A server may refuse a second connection.
    if (!place.Remote() && !media->Chapters().empty() && media->HasVideo())
        tv.Chapters().SetPictures(std::make_shared<ChapterPictures>(place.file, static_cast<int>(std::lround(Components::TvChapterThumbnail.width * 2.0)),
                                                                    static_cast<int>(std::lround(Components::TvChapterThumbnail.height * 2.0)), std::move(redraw)));
}

// The pictures' thread asks for frames: it ends first.
Showing::~Showing() { tv.Chapters().SetPictures(nullptr); }

Size Showing::Body() const {
    if (!media->HasVideo()) return kSoundBody;
    const Size picture{static_cast<double>(media->DisplayWidth()), static_cast<double>(media->DisplayHeight())};
    if (picture.width <= 0.0 || picture.height <= 0.0) return kLargestBody;
    const double k = std::min({1.0, kLargestBody.width / picture.width, kLargestBody.height / picture.height});
    return {std::round(picture.width * k), std::round(picture.height * k)};
}

Seen Showing::Now() const {
    if (place.film) {
        Seen now{{}, place.film->Words(), media->Position(), media->Duration(), media->HeardSoundTrack(), media->ShownSubtitles(), false, place.film};
        if (added) now.added = added->Chosen();
        // The place of an add-on's among the tracks is another the next time.
        if (const std::vector<SubtitleTrack> tracks = media->SubtitleTracks(); now.subtitles && *now.subtitles < tracks.size() && tracks[*now.subtitles].added) now.subtitles.reset();
        return now;
    }
    return {PathText(place.file), NameOf(*media, place.file), media->Position(), media->Duration(), media->HeardSoundTrack(), media->ShownSubtitles(), false};
}

void Showing::TakeUp(const Seen& seen) {
    if (!seen.from || (place.film && !place.film->file.empty() && place.film->file == seen.from->file)) media->SetSoundTrack(seen.sound), media->SetSubtitles(seen.subtitles);
    if (const double at = ResumeAt(seen); at > 0.0) media->Seek(at);
}

void Showing::AskSubtitles(std::vector<Photon::Addon> addOns, std::optional<ChosenSubtitles> wish) {
    if (place.film) added = std::make_unique<AddOnSubtitles>(*media, std::move(addOns), *place.film, place.stream, std::move(wish));
}

void Showing::Release() {
    if (next) next->Release();
    if (skip) skip->Release();
    av.Release(), tv.Release(), seek.Release(), captions.Release(), video.Release();
}

std::string NameOf(const Media& media, const std::filesystem::path& file) {
    if (std::string title = media.Title(); !title.empty()) return title;
    // As the catalogue reads it; a name that says no title stays as it is.
    const Naming naming = ReadName(Utf8(file.filename()), LatestYear());
    if (naming.title.empty()) return Utf8(file.stem());
    if (!naming.season) return naming.title;
    return naming.title + " \xC2\xB7 " + (*naming.season == 0 ? "Special " : "S" + std::to_string(*naming.season) + ", E") + std::to_string(naming.episode);
}

} // namespace Lumen
