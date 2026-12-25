#include "Photon/Client.h"

#include <mutex>
#include <thread>
#include <utility>

namespace Lumen::Photon {

namespace {

template <typename Answer>
Failure Ask(const std::string& address, bool (*parse)(std::string_view, Answer*, std::string*), std::stop_token stop, Answer* answer, const FetchLimits& limits) {
    std::string body, error;
    if (Failure failure = Fetch(address, std::move(stop), &body, limits)) return failure;
    return parse(body, answer, &error) ? Failure {} : Failure {Fault::Unreadable, error};
}

template <typename Answer, typename Item>
void AskAll(const std::vector<Addon>& addons, const Request& request, std::stop_token stop, std::vector<Item> Answer::*items, bool (*parse)(std::string_view, std::vector<Item>*, std::string*), const std::function<void(Answer)>& answered, const FetchLimits& limits) {
    std::mutex one;
    std::vector<std::jthread> asking;
    for (std::size_t i = 0; i < addons.size(); ++i) {
        if (!addons[i].manifest.Supports(request)) continue;
        asking.emplace_back([&, i] {
            Answer answer;
            answer.addon = i;
            answer.failure = Ask(RequestAddress(addons[i].address, request), parse, stop, &(answer.*items), limits);
            const std::lock_guard<std::mutex> lock(one);
            answered(std::move(answer));
        });
    }
}

} // namespace

Failure Install(std::string_view typed, std::stop_token stop, Addon* addon, const FetchLimits& limits) {
    std::string error;
    addon->address = ManifestAddress(typed, &error);
    if (addon->address.empty()) return {Fault::Unreadable, error};
    if (Failure failure = Fetch(addon->address, std::move(stop), &addon->json, limits)) return failure;
    return ParseManifest(addon->json, &addon->manifest, &error) ? Failure {} : Failure {Fault::Unreadable, error};
}

Failure AskCatalog(const Addon& addon, const Request& request, std::stop_token stop, std::vector<Meta>* metas, const FetchLimits& limits) {
    return Ask(RequestAddress(addon.address, request), &ParseMetas, std::move(stop), metas, limits);
}

Failure AskMeta(const std::vector<Addon>& addons, const std::string& type, const std::string& id, std::stop_token stop, Meta* meta, const FetchLimits& limits) {
    Failure last {Fault::NotFound, "no addon knows this item"};
    const Request request {"meta", type, id, {}};
    for (const Addon& addon : addons) {
        if (!addon.manifest.Supports(request)) continue;
        last = Ask(RequestAddress(addon.address, request), &ParseMeta, stop, meta, limits);
        if (!last || last.fault == Fault::Cancelled) return last;
    }
    return last;
}

void AskStreams(const std::vector<Addon>& addons, const std::string& type, const std::string& video, std::stop_token stop, const std::function<void(StreamsAnswer)>& answered, const FetchLimits& limits) {
    AskAll(addons, {"stream", type, video, {}}, std::move(stop), &StreamsAnswer::streams, &ParseStreams, answered, limits);
}

void AskSubtitles(const std::vector<Addon>& addons, const Request& request, std::stop_token stop, const std::function<void(SubtitlesAnswer)>& answered, const FetchLimits& limits) {
    AskAll(addons, request, std::move(stop), &SubtitlesAnswer::subtitles, &ParseSubtitles, answered, limits);
}

} // namespace Lumen::Photon
