#pragma once

// The addons asked: each is a manifest's address and what it said. All of it blocks, for a thread that can wait.

#include "Photon/Network.h"
#include "Photon/Protocol.h"

#include <chrono>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen::Photon {

struct Addon {
    std::string address;   // ManifestAddress's
    Manifest manifest;
    std::string json;      // the manifest as it came
};

// The addon at an address typed or pasted.
Failure Install(std::string_view typed, std::stop_token stop, Addon* addon, const FetchLimits& limits = {});

// These two are kept (Kept.h): an answer that still holds is not asked for again, and an old one stands in when the add-on does not answer.
// `holds`: for how long at least, whatever the answer says.
Failure AskCatalog(const Addon& addon, const Request& request, std::stop_token stop, std::vector<Meta>* metas, const FetchLimits& limits = {}, std::chrono::seconds holds = {});
// From the first addon, in their order, that knows the item.
Failure AskMeta(const std::vector<Addon>& addons, const std::string& type, const std::string& id, std::stop_token stop, Meta* meta, const FetchLimits& limits = {}, std::chrono::seconds holds = {});

struct StreamsAnswer {
    std::size_t addon = 0;   // its place in the list
    Failure failure;
    std::vector<Stream> streams;
};
struct SubtitlesAnswer {
    std::size_t addon = 0;
    Failure failure;
    std::vector<Subtitles> subtitles;
};
// Every addon that has them is asked at once. `answered` is called for each as it answers, one call at a time and from any thread; the
// function returns after the last. An addon that is slow or fails holds back no other.
void AskStreams(const std::vector<Addon>& addons, const std::string& type, const std::string& video, std::stop_token stop, const std::function<void(StreamsAnswer)>& answered, const FetchLimits& limits = {});
void AskSubtitles(const std::vector<Addon>& addons, const Request& request, std::stop_token stop, const std::function<void(SubtitlesAnswer)>& answered, const FetchLimits& limits = {});

} // namespace Lumen::Photon
