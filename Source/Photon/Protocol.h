#pragma once

// Stremio's addon protocol, with no network: what a manifest says, the address of each request and what the answers hold.
// An addon is a web server that answers JSON at /{resource}/{type}/{id}.json. Where the written protocol leaves a case open, this does
// what stremio-core does.

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Lumen::Photon {

struct Extra {
    std::string name, value;
    bool operator==(const Extra&) const = default;
};

// One request: {resource}/{type}/{id}[/{extra}].json.
struct Request {
    std::string resource, type, id;
    std::vector<Extra> extra;
    bool operator==(const Request&) const = default;
};

struct Resource {
    std::string name;
    // Both as the entry says when it is an object, else the manifest's. No types: nothing is supported. No prefixes: every id is.
    std::vector<std::string> types, idPrefixes;
};

struct ExtraProperty {
    std::string name;
    bool required = false;
    std::vector<std::string> options;   // what may be chosen (genres); empty: anything
    std::size_t optionsLimit = 1;
};

struct Catalog {
    std::string type, id, name;
    std::vector<ExtraProperty> extra;

    const ExtraProperty* Find(std::string_view name) const;
    // Every extra asked is declared, and every required one is asked.
    bool Accepts(const std::vector<Extra>& asked) const;
};

struct Manifest {
    std::string id, version, name, description, logo, background;
    std::vector<std::string> types;
    std::vector<Resource> resources;
    std::vector<Catalog> catalogs, addonCatalogs;
    bool adult = false, p2p = false, configurable = false, configurationRequired = false;

    // Whether the addon is to be asked this.
    bool Supports(const Request& request) const;
};

struct Subtitles {
    std::string id, language, label, url;
    std::string release = {};   // the file they were made for; OpenSubtitles' addon says it, the protocol does not know it
    bool operator==(const Subtitles&) const = default;
};

struct Stream {
    // Where the film is. Url alone is something FFmpeg opens by itself; Torrents.h reads a Torrent.
    enum class Kind { Url, YouTube, Torrent, Archive, Usenet, Frame, External };
    Kind kind = Kind::Url;
    std::string address;                  // the URL, the YouTube id or the torrent's hash
    std::optional<int> fileIndex;         // inside a torrent
    std::vector<std::string> trackers;    // a torrent's
    std::string name, description;
    std::vector<Subtitles> subtitles;
    // behaviorHints
    std::map<std::string, std::string> requestHeaders;
    std::string bingeGroup, filename, videoHash;
    std::optional<std::uint64_t> videoSize;
    bool notWebReady = false;
    bool operator==(const Stream&) const = default;

    // What this player plays: an http or https address, and a torrent once the person turned them on (Torrents.h).
    bool Playable() const;
};

struct Video {
    std::string id, title, overview, thumbnail, released;   // released: ISO 8601, UTC
    std::optional<int> season, episode;
    std::vector<Stream> streams;   // when there are any, no addon is asked for this video's
};

// A film, a series or a channel. In a catalog's answer the videos are not there.
struct Meta {
    std::string id, type, name, poster, posterShape, background, logo, description, releaseInfo, runtime, rating, released;
    std::vector<std::string> genres, directors, cast;
    std::string defaultVideo;
    bool live = false;
    std::vector<Video> videos;   // in order: seasons, then their episodes, the specials (season 0) last
};

// An addon a catalog of addons lists.
struct Listed {
    std::string url;
    Manifest manifest;
};

// The address of an addon's manifest from what was typed or pasted: spaces around it are dropped and stremio:// is https://. Empty and
// *error when it is not one.
std::string ManifestAddress(std::string_view typed, std::string* error);
// What may be shown of an address, which can hold a password or a key: its server's name.
std::string ServerOf(std::string_view address);
// Where an addon's settings are chosen, in a browser.
std::string ConfigureAddress(std::string_view manifest);
// The address of a request to the addon at `manifest` (a ManifestAddress).
std::string RequestAddress(std::string_view manifest, const Request& request);
// As JavaScript's encodeURIComponent.
std::string EncodeComponent(std::string_view text);

// False and *error when the text is not that answer. An entry of a list that is not valid is left out, and the others stay.
bool ParseManifest(std::string_view json, Manifest* manifest, std::string* error);
bool ParseMetas(std::string_view json, std::vector<Meta>* metas, std::string* error);
bool ParseMeta(std::string_view json, Meta* meta, std::string* error);
bool ParseStreams(std::string_view json, std::vector<Stream>* streams, std::string* error);
bool ParseSubtitles(std::string_view json, std::vector<Subtitles>* subtitles, std::string* error);
bool ParseAddons(std::string_view json, std::vector<Listed>* addons, std::string* error);

// The video whose streams are asked for when nothing was chosen: the default one, or the item itself when it lists no videos. None: a
// series, whose episode has to be chosen.
std::optional<std::string> VideoToPlay(const Meta& meta);
// The episode after this one, released by `now` (ISO 8601, UTC); null at the end, and from the last season into the specials.
const Video* NextVideo(const Meta& meta, std::string_view video, std::string_view now);
// The stream of the next episode that goes on from the one playing: the first of the same binge group. Null without one.
const Stream* SameBinge(const Stream& playing, const std::vector<Stream>& next);
// The request for subtitles for a video, with what the stream says of its file.
Request SubtitlesRequest(std::string type, std::string video, const Stream& stream);

} // namespace Lumen::Photon
