#include "Photon/Streams.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen::Photon {

struct Streams::Board {
    mutable std::mutex mutex;
    std::function<void()> changed;
    std::stop_source stop;   // the film's
    std::string key;
    std::shared_ptr<const StreamList> shown = std::make_shared<const StreamList>();
};

namespace {

StreamList ListOf(const std::vector<std::string>& names, const std::vector<std::optional<StreamsAnswer>>& answers, bool nobody, bool asking) {
    StreamList list;
    list.asking = asking;
    for (std::size_t i = 0; i < answers.size(); ++i) {
        if (!answers[i]) continue;
        const Failure& failure = answers[i]->failure;
        if (failure && failure.fault != Fault::NotFound) list.silent.push_back(names[i]);
        StreamGroup group{names[i], {}, {}};
        for (const Stream& stream : answers[i]->streams) {
            if (stream.Playable()) group.streams.push_back(stream), group.sharp.push_back(SharpnessOf(VersionOf(stream)));
            else if (stream.kind == Stream::Kind::Torrent) ++list.torrents;
        }
        if (!group.streams.empty()) list.groups.push_back(std::move(group));
    }
    if (!asking && list.groups.empty()) list.why = WhyNone(answers, nobody);
    return list;
}

} // namespace

std::vector<Sharpness> SharpnessesOf(const std::vector<StreamGroup>& groups) {
    std::vector<Sharpness> there;
    for (const Sharpness each : kSharpnesses)
        if (std::ranges::any_of(groups, [&](const StreamGroup& group) { return std::ranges::contains(group.sharp, each); })) there.push_back(each);
    return there;
}

Streams::Streams(std::function<void()> changed) : board_(std::make_shared<Board>()) { board_->changed = std::move(changed); }

Streams::~Streams() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->changed = nullptr;
    board_->stop.request_stop();
}

void Streams::Ask(std::vector<Addon> addOns, Wanted wanted) {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->stop.request_stop();
    board_->stop = {};
    std::string key = wanted.film.Key() + " " + wanted.film.video;
    const bool again = key == board_->key && !board_->shown->groups.empty();
    board_->key = std::move(key);
    if (!again) {
        auto empty = std::make_shared<StreamList>();
        empty->asking = true;
        board_->shown = std::move(empty);
    }
    std::thread([board = board_, addOns = std::move(addOns), wanted = std::move(wanted), again, stop = board_->stop.get_token()] {
        const Film& film = wanted.film;
        std::vector<std::string> names;
        std::vector<std::optional<StreamsAnswer>> answers;
        const auto tell = [&](bool asking) {
            StreamList list = ListOf(names, answers, !film.within && !Offers(addOns, film.type, film.video), asking);
            const std::lock_guard<std::mutex> lock(board->mutex);
            if (stop.stop_requested()) return;
            board->shown = std::make_shared<const StreamList>(std::move(list));
            if (board->changed) board->changed();
        };
        if (std::vector<Stream> within = StreamsWithin(addOns, wanted, stop); !within.empty()) {
            names.emplace_back(), answers.push_back(StreamsAnswer {0, {}, std::move(within)});
        } else {
            for (const Addon& addOn : addOns) names.push_back(addOn.manifest.name);
            answers.resize(addOns.size());
            AskStreams(addOns, film.type, film.video, stop, [&](StreamsAnswer answer) {
                const std::size_t at = answer.addon;
                answers[at] = std::move(answer);
                if (!again) tell(true);
            });
        }
        tell(false);
    }).detach();
}

std::shared_ptr<const StreamList> Streams::Read() const {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    return board_->shown;
}

} // namespace Lumen::Photon
