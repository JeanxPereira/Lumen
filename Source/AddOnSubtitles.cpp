#include "AddOnSubtitles.h"

#include "Photon/FindSubtitles.h"

#include <Glassier/Platform/Locale.h>

#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace Lumen {

struct AddOnSubtitles::Board {
    std::mutex mutex;
    std::stop_source stop;
    Media* media = nullptr;                     // null: the film went
    std::vector<std::string> languages;         // a person's, the likeliest first
    std::optional<ChosenSubtitles> wish;        // until it is shown
    std::optional<std::size_t> before;          // what was shown when it was wished
    std::optional<std::size_t> granted;         // the track it was

    bool Untouched() const { return media->ShownSubtitles() == before; }
    // Under the mutex. `all`: no more are to come, and one in its language will do.
    void Grant(bool all) {
        if (!wish) return;
        if (!Untouched()) return wish.reset();
        const std::vector<SubtitleTrack> tracks = media->SubtitleTracks();
        if (const std::optional<std::size_t> track = FindChosen(tracks, wish->language, wish->id, all || wish->id.empty())) {
            wish.reset(), granted = track;
            media->SetSubtitles(track);
        }
    }
};

AddOnSubtitles::AddOnSubtitles(Media& media, std::vector<Photon::Addon> addOns, Photon::Film film, Photon::Stream stream, std::optional<ChosenSubtitles> wish) : board_(std::make_shared<Board>()) {
    board_->media = &media, board_->wish = std::move(wish), board_->before = media.ShownSubtitles();
    board_->languages = Glassier::Platform::UserLanguages();
    if (const std::vector<SoundTrack> sounds = media.SoundTracks(); media.HeardSoundTrack() < sounds.size()) board_->languages.push_back(sounds[media.HeardSoundTrack()].language);
    board_->languages.emplace_back("en");
    std::thread([board = board_, addOns = std::move(addOns), film = std::move(film), stream = std::move(stream), stop = board_->stop.get_token()] {
        Photon::FindSubtitles(addOns, film, stream, stop, [&](std::vector<Photon::Subtitles> found) {
            std::vector<AddedSubtitles> more;
            for (Photon::Subtitles& each : found) {
                SubtitleTrack track;
                track.title = each.label, track.language = each.language, track.id = each.id, track.added = true;
                track.release = each.release, track.likeness = Likeness(each.release, stream.filename);
                track.rank = LanguageRank(each.language, board->languages);
                more.push_back({std::move(track), [each = std::move(each)](std::stop_token given) { return Photon::ReadSubtitles(each, std::move(given)); }});
            }
            const std::lock_guard<std::mutex> lock(board->mutex);
            if (board->media == nullptr) return;
            board->media->AddSubtitles(std::move(more));
            board->Grant(false);
        });
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (board->media != nullptr) board->Grant(true);
    }).detach();
}

AddOnSubtitles::~AddOnSubtitles() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->media = nullptr;
    board_->stop.request_stop();
}

std::optional<ChosenSubtitles> AddOnSubtitles::Chosen() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    if (board_->wish && board_->Untouched()) return board_->wish;
    std::optional<std::size_t> shown = board_->media->ShownSubtitles();
    const std::vector<SubtitleTrack> tracks = board_->media->SubtitleTracks();
    // A server that failed today does not undo the choice.
    if (!shown && board_->granted && tracks[*board_->granted].failed) shown = board_->granted;
    if (!shown || *shown >= tracks.size() || !tracks[*shown].added) return std::nullopt;
    return ChosenSubtitles{tracks[*shown].language, tracks[*shown].id};
}

} // namespace Lumen
