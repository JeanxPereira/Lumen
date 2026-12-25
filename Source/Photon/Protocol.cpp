#include "Photon/Protocol.h"

#include "Photon/Torrents.h"

#include <Glassier/Asset/Json.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <tuple>
#include <utility>

namespace Lumen::Photon {

using Glassier::Asset::Value;

namespace {

constexpr std::string_view kManifest = "/manifest.json";

bool Fail(std::string* error, std::string why) {
    if (error != nullptr) *error = std::move(why);
    return false;
}

const Value* Of(const Value& entry, std::string_view key, Value::Kind kind) {
    const Value* value = entry.Find(key);
    return value != nullptr && value->kind == kind ? value : nullptr;
}

std::string TextOf(const Value& entry, std::string_view key) {
    const Value* value = Of(entry, key, Value::Kind::String);
    return value != nullptr ? value->text : std::string();
}

// A number some addons write as text and some as a number (releaseInfo, runtime, imdbRating).
std::string LooseText(const Value& entry, std::string_view key) {
    const Value* number = Of(entry, key, Value::Kind::Real);
    if (number == nullptr) return TextOf(entry, key);
    if (number->real == std::floor(number->real) && std::abs(number->real) < 1e15) return std::to_string(static_cast<std::int64_t>(number->real));
    std::string text = std::to_string(number->real);
    text.erase(text.find_last_not_of('0') + 1);
    return text;
}

std::optional<double> NumberOf(const Value& entry, std::string_view key) {
    const Value* value = Of(entry, key, Value::Kind::Real);
    return value != nullptr && value->real >= 0.0 && value->real == std::floor(value->real) ? std::optional(value->real) : std::nullopt;
}

std::optional<int> WholeOf(const Value& entry, std::string_view key) {
    const std::optional<double> number = NumberOf(entry, key);
    return number && *number <= std::numeric_limits<int>::max() ? std::optional(static_cast<int>(*number)) : std::nullopt;
}

// "true" too: older addons write it as text.
bool Flag(const Value& entry, std::string_view key) {
    const Value* value = entry.Find(key);
    return value != nullptr && (value->kind == Value::Kind::Boolean ? value->boolean : value->kind == Value::Kind::String && value->text == "true");
}

std::vector<std::string> Texts(const Value& entry, std::string_view key) {
    std::vector<std::string> texts;
    if (const Value* list = Of(entry, key, Value::Kind::Array))
        for (const Value& item : list->items)
            if (item.kind == Value::Kind::String && !item.text.empty()) texts.push_back(item.text);
    return texts;
}

bool Read(std::string_view json, Value* top, std::string* error) {
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);
    if (!Glassier::Asset::ParseJson(json, top, error)) return false;
    return top->kind == Value::Kind::Dictionary || Fail(error, "the answer is not a JSON object");
}

// The list an answer holds under `key`. ParseJson drops null entries, so {"streams": null}, an empty list by the protocol, arrives as an
// object with nothing but what is said of the cache.
bool ReadList(std::string_view json, std::string_view key, Value* top, const std::vector<Value>** items, std::string* error) {
    static const std::vector<Value> none;
    if (!Read(json, top, error)) return false;
    *items = &none;
    if (const Value* list = top->Find(key)) {
        if (list->kind != Value::Kind::Array) return Fail(error, "\"" + std::string(key) + "\" is not a list");
        *items = &list->items;
        return true;
    }
    const auto ofCache = [](const auto& entry) { return entry.first == "cacheMaxAge" || entry.first == "staleRevalidate" || entry.first == "staleError"; };
    return std::ranges::all_of(top->entries, ofCache) || Fail(error, "the answer has no \"" + std::string(key) + "\"");
}

bool HasPrefix(const std::vector<std::string>& prefixes, std::string_view id) {
    return prefixes.empty() || std::ranges::any_of(prefixes, [&](const std::string& prefix) { return id.starts_with(prefix); });
}

std::vector<Catalog> Catalogs(const Value& top, std::string_view key) {
    std::vector<Catalog> catalogs;
    const Value* list = Of(top, key, Value::Kind::Array);
    if (list == nullptr) return catalogs;
    for (const Value& entry : list->items) {
        Catalog catalog {TextOf(entry, "type"), TextOf(entry, "id"), TextOf(entry, "name"), {}};
        if (catalog.type.empty() || catalog.id.empty()) continue;
        if (std::ranges::any_of(catalogs, [&](const Catalog& other) { return other.type == catalog.type && other.id == catalog.id; })) continue;
        if (const Value* extra = Of(entry, "extra", Value::Kind::Array)) {
            for (const Value& item : extra->items) {
                ExtraProperty property {TextOf(item, "name"), Flag(item, "isRequired"), Texts(item, "options"), 1};
                if (property.name.empty() || catalog.Find(property.name) != nullptr) continue;
                if (const auto limit = WholeOf(item, "optionsLimit")) property.optionsLimit = static_cast<std::size_t>(*limit);
                // The page is never something to choose.
                if (property.name == "skip") property = {"skip", false, {}, 1};
                catalog.extra.push_back(std::move(property));
            }
        } else {
            // The older form: two lists of names, and the genres apart.
            const std::vector<std::string> required = Texts(entry, "extraRequired");
            for (const std::string& name : Texts(entry, "extraSupported"))
                if (catalog.Find(name) == nullptr) catalog.extra.push_back({name, std::ranges::contains(required, name), name == "genre" ? Texts(entry, "genres") : std::vector<std::string>(), 1});
        }
        catalogs.push_back(std::move(catalog));
    }
    return catalogs;
}

bool ToManifest(const Value& top, Manifest* manifest, std::string* error) {
    *manifest = {};
    manifest->id = TextOf(top, "id"), manifest->name = TextOf(top, "name");
    if (manifest->id.empty() || manifest->name.empty()) return Fail(error, "the manifest has no id or no name");
    const Value* resources = Of(top, "resources", Value::Kind::Array);
    if (resources == nullptr) return Fail(error, "the manifest has no resources");
    manifest->version = TextOf(top, "version"), manifest->description = TextOf(top, "description");
    manifest->logo = TextOf(top, "logo"), manifest->background = TextOf(top, "background");
    manifest->types = Texts(top, "types");
    const std::vector<std::string> prefixes = Texts(top, "idPrefixes");
    for (const Value& entry : resources->items) {
        if (entry.kind == Value::Kind::String && !entry.text.empty()) manifest->resources.push_back({entry.text, manifest->types, prefixes});
        // An object speaks for itself: what it leaves out is not taken from the manifest.
        if (entry.kind == Value::Kind::Dictionary && !TextOf(entry, "name").empty()) manifest->resources.push_back({TextOf(entry, "name"), Texts(entry, "types"), Texts(entry, "idPrefixes")});
    }
    manifest->catalogs = Catalogs(top, "catalogs"), manifest->addonCatalogs = Catalogs(top, "addonCatalogs");
    if (const Value* hints = Of(top, "behaviorHints", Value::Kind::Dictionary)) {
        manifest->adult = Flag(*hints, "adult"), manifest->p2p = Flag(*hints, "p2p");
        manifest->configurable = Flag(*hints, "configurable"), manifest->configurationRequired = Flag(*hints, "configurationRequired");
    }
    return true;
}

std::vector<Subtitles> SubtitlesIn(const std::vector<Value>& items) {
    std::vector<Subtitles> all;
    for (const Value& item : items) {
        Subtitles one {LooseText(item, "id"), TextOf(item, "lang"), TextOf(item, "label"), TextOf(item, "url"), TextOf(item, "subtitleFileName")};
        if (one.release.empty()) one.release = TextOf(item, "movieReleaseName");
        if (!one.url.empty() && !one.language.empty()) all.push_back(std::move(one));
    }
    return all;
}

std::optional<Stream> ToStream(const Value& entry) {
    if (entry.kind != Value::Kind::Dictionary) return std::nullopt;
    Stream stream;
    // The first that is there, in stremio-core's order.
    using Kind = Stream::Kind;
    static constexpr std::initializer_list<std::pair<const char*, Kind>> kinds = {{"url", Kind::Url}, {"ytId", Kind::YouTube}, {"rarUrls", Kind::Archive}, {"zipUrls", Kind::Archive}, {"7zipUrls", Kind::Archive}, {"tgzUrls", Kind::Archive}, {"tarUrls", Kind::Archive}, {"nzbUrl", Kind::Usenet}, {"nzbUrls", Kind::Usenet}, {"infoHash", Kind::Torrent}, {"playerFrameUrl", Kind::Frame}, {"externalUrl", Kind::External}};
    const auto found = std::ranges::find_if(kinds, [&](const auto& kind) {
        const Value* value = entry.Find(kind.first);
        return value != nullptr && (value->kind == Value::Kind::Array ? !value->items.empty() : value->kind == Value::Kind::String && !value->text.empty());
    });
    if (found == kinds.end()) return std::nullopt;
    stream.kind = found->second, stream.address = TextOf(entry, found->first);
    if (stream.kind == Kind::Torrent) {
        const bool hash = stream.address.size() == 40 && stream.address.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
        if (!hash) return std::nullopt;
        stream.trackers = Texts(entry, "sources");
    }
    stream.fileIndex = WholeOf(entry, "fileIdx");
    stream.name = TextOf(entry, "name"), stream.description = TextOf(entry, "description");
    if (stream.description.empty()) stream.description = TextOf(entry, "title");
    if (const Value* subtitles = Of(entry, "subtitles", Value::Kind::Array)) stream.subtitles = SubtitlesIn(subtitles->items);
    if (const Value* hints = Of(entry, "behaviorHints", Value::Kind::Dictionary)) {
        stream.bingeGroup = TextOf(*hints, "bingeGroup"), stream.filename = TextOf(*hints, "filename"), stream.videoHash = TextOf(*hints, "videoHash");
        if (const auto size = NumberOf(*hints, "videoSize"); size && *size < 9e15) stream.videoSize = static_cast<std::uint64_t>(*size);
        stream.notWebReady = Flag(*hints, "notWebReady");
        const Value* proxy = Of(*hints, "proxyHeaders", Value::Kind::Dictionary);
        const Value* headers = proxy != nullptr ? Of(*proxy, "request", Value::Kind::Dictionary) : nullptr;
        if (headers != nullptr)
            for (const auto& [name, value] : headers->entries)
                if (value.kind == Value::Kind::String) stream.requestHeaders.emplace(name, value.text);
    }
    return stream;
}

std::vector<Stream> StreamsIn(const std::vector<Value>& items) {
    std::vector<Stream> streams;
    for (const Value& item : items)
        if (std::optional<Stream> stream = ToStream(item)) streams.push_back(std::move(*stream));
    return streams;
}

std::vector<Video> VideosIn(const Value& entry) {
    std::vector<Video> videos;
    const Value* list = Of(entry, "videos", Value::Kind::Array);
    if (list == nullptr) return videos;
    std::map<std::string, bool, std::less<>> known;
    for (const Value& item : list->items) {
        Video video;
        video.id = TextOf(item, "id");
        if (video.id.empty() || !known.emplace(video.id, true).second) continue;
        video.title = TextOf(item, "title");
        if (video.title.empty()) video.title = TextOf(item, "name");
        video.overview = TextOf(item, "overview"), video.thumbnail = TextOf(item, "thumbnail"), video.released = TextOf(item, "released");
        const std::optional<int> season = WholeOf(item, "season"), episode = WholeOf(item, "episode");
        if (season && episode) video.season = season, video.episode = episode;
        if (const Value* streams = Of(item, "streams", Value::Kind::Array)) video.streams = StreamsIn(streams->items);
        videos.push_back(std::move(video));
    }
    const bool series = std::ranges::any_of(videos, [](const Video& video) { return video.season.has_value(); });
    std::ranges::stable_sort(videos, [&](const Video& a, const Video& b) {
        if (a.season && b.season) {
            const auto place = [](const Video& video) { return std::pair(*video.season == 0 ? std::numeric_limits<int>::max() : *video.season, *video.episode); };
            return place(a) < place(b);
        }
        if (a.season || b.season) return a.season.has_value();
        if (a.released.empty() || b.released.empty()) return !a.released.empty() && b.released.empty();
        // A channel's newest first; what a series has outside its seasons, oldest first.
        return series ? a.released < b.released : a.released > b.released;
    });
    return videos;
}

std::optional<Meta> ToMeta(const Value& entry) {
    if (entry.kind != Value::Kind::Dictionary) return std::nullopt;
    Meta meta;
    meta.id = TextOf(entry, "id"), meta.type = TextOf(entry, "type");
    if (meta.id.empty() || meta.type.empty()) return std::nullopt;
    meta.name = TextOf(entry, "name"), meta.poster = TextOf(entry, "poster"), meta.posterShape = TextOf(entry, "posterShape");
    meta.background = TextOf(entry, "background"), meta.logo = TextOf(entry, "logo"), meta.description = TextOf(entry, "description");
    meta.releaseInfo = LooseText(entry, "releaseInfo"), meta.runtime = LooseText(entry, "runtime"), meta.rating = LooseText(entry, "imdbRating");
    meta.released = TextOf(entry, "released"), meta.genres = Texts(entry, "genres");
    meta.directors = Texts(entry, "director"), meta.cast = Texts(entry, "cast");
    // The newer form: links, each to a page of its category.
    for (const auto& [category, names] : {std::pair("Genres", &meta.genres), std::pair("Directors", &meta.directors), std::pair("Cast", &meta.cast)})
        if (const Value* links = Of(entry, "links", Value::Kind::Array); links != nullptr && names->empty())
            for (const Value& link : links->items)
                if (std::string name = TextOf(link, "name"); TextOf(link, "category") == category && !name.empty()) names->push_back(std::move(name));
    if (const Value* hints = Of(entry, "behaviorHints", Value::Kind::Dictionary)) meta.defaultVideo = TextOf(*hints, "defaultVideoId"), meta.live = Flag(*hints, "isLive");
    meta.live = meta.live || meta.type == "tv";
    meta.videos = VideosIn(entry);
    return meta;
}

} // namespace

const ExtraProperty* Catalog::Find(std::string_view wanted) const {
    const auto found = std::ranges::find(extra, wanted, &ExtraProperty::name);
    return found != extra.end() ? &*found : nullptr;
}

bool Catalog::Accepts(const std::vector<Extra>& asked) const {
    return std::ranges::all_of(asked, [&](const Extra& one) { return Find(one.name) != nullptr; }) &&
           std::ranges::all_of(extra, [&](const ExtraProperty& property) { return !property.required || std::ranges::contains(asked, property.name, &Extra::name); });
}

bool Manifest::Supports(const Request& request) const {
    if (request.resource == "catalog" || request.resource == "addon_catalog")
        return std::ranges::any_of(request.resource == "catalog" ? catalogs : addonCatalogs, [&](const Catalog& catalog) { return catalog.type == request.type && catalog.id == request.id && catalog.Accepts(request.extra); });
    const auto resource = std::ranges::find(resources, request.resource, &Resource::name);
    return resource != resources.end() && std::ranges::contains(resource->types, request.type) && HasPrefix(resource->idPrefixes, request.id);
}

bool Stream::Playable() const {
    if (kind == Kind::Torrent) return PlaysTorrents();
    return kind == Kind::Url && (address.starts_with("https://") || address.starts_with("http://"));
}

std::string ManifestAddress(std::string_view typed, std::string* error) {
    constexpr std::string_view spaces = " \t\r\n";
    const std::size_t first = typed.find_first_not_of(spaces);
    if (first == std::string_view::npos) return Fail(error, "no address"), std::string();
    std::string address(typed.substr(first, typed.find_last_not_of(spaces) - first + 1));
    constexpr std::string_view own = "stremio://";
    if (address.starts_with(own)) address.replace(0, own.size(), "https://");
    if (!address.starts_with("https://") && !address.starts_with("http://")) return Fail(error, "the address is not http or https"), std::string();
    if (std::ranges::any_of(address, [](unsigned char c) { return c <= ' ' || c == 0x7F; })) return Fail(error, "the address has spaces"), std::string();
    address.erase(std::min(address.find('#'), address.size()));
    if (!std::string_view(address).substr(0, address.find('?')).ends_with(kManifest)) return Fail(error, "the address does not end in /manifest.json"), std::string();
    return address;
}

std::string ServerOf(std::string_view address) {
    if (const std::size_t scheme = address.find("://"); scheme != std::string_view::npos) address.remove_prefix(scheme + 3);
    address = address.substr(0, address.find_first_of("/?#"));
    if (const std::size_t person = address.rfind('@'); person != std::string_view::npos) address.remove_prefix(person + 1);
    return std::string(address);
}

std::string ConfigureAddress(std::string_view manifest) {
    const std::string_view path = manifest.substr(0, manifest.find('?'));
    return std::string(path.substr(0, path.size() - kManifest.size())) + "/configure";
}

std::string EncodeComponent(std::string_view text) {
    constexpr std::string_view kept = "-_.!~*'()";
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if ((byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || kept.contains(c)) out += c;
        else out += '%', out += digits[byte >> 4], out += digits[byte & 15];
    }
    return out;
}

std::string RequestAddress(std::string_view manifest, const Request& request) {
    // What follows the path (a key some addons keep in the query) stays.
    const std::string_view path = manifest.substr(0, manifest.find('?'));
    std::string address(path.substr(0, path.size() - kManifest.size()));
    address += '/' + EncodeComponent(request.resource) + '/' + EncodeComponent(request.type) + '/' + EncodeComponent(request.id);
    char before = '/';
    for (const Extra& extra : request.extra) address += std::exchange(before, '&') + EncodeComponent(extra.name) + '=' + EncodeComponent(extra.value);
    return address.append(".json").append(manifest.substr(path.size()));
}

bool ParseManifest(std::string_view json, Manifest* manifest, std::string* error) {
    Value top;
    return Read(json, &top, error) && ToManifest(top, manifest, error);
}

bool ParseMetas(std::string_view json, std::vector<Meta>* metas, std::string* error) {
    Value top;
    const std::vector<Value>* items = nullptr;
    if (!ReadList(json, "metas", &top, &items, error)) return false;
    metas->clear();
    for (const Value& item : *items)
        if (std::optional<Meta> meta = ToMeta(item)) metas->push_back(std::move(*meta));
    return true;
}

bool ParseMeta(std::string_view json, Meta* meta, std::string* error) {
    Value top;
    if (!Read(json, &top, error)) return false;
    const Value* entry = top.Find("meta");
    std::optional<Meta> read = entry != nullptr ? ToMeta(*entry) : std::nullopt;
    if (!read) return Fail(error, "the addon does not know this item");
    *meta = std::move(*read);
    return true;
}

bool ParseStreams(std::string_view json, std::vector<Stream>* streams, std::string* error) {
    Value top;
    const std::vector<Value>* items = nullptr;
    if (!ReadList(json, "streams", &top, &items, error)) return false;
    *streams = StreamsIn(*items);
    return true;
}

bool ParseSubtitles(std::string_view json, std::vector<Subtitles>* subtitles, std::string* error) {
    Value top;
    const std::vector<Value>* items = nullptr;
    if (!ReadList(json, "subtitles", &top, &items, error)) return false;
    *subtitles = SubtitlesIn(*items);
    return true;
}

bool ParseAddons(std::string_view json, std::vector<Listed>* addons, std::string* error) {
    Value top;
    const std::vector<Value>* items = nullptr;
    if (!ReadList(json, "addons", &top, &items, error)) return false;
    addons->clear();
    for (const Value& item : *items) {
        Listed listed {ManifestAddress(TextOf(item, "transportUrl"), nullptr), {}};
        const Value* manifest = Of(item, "manifest", Value::Kind::Dictionary);
        if (!listed.url.empty() && manifest != nullptr && ToManifest(*manifest, &listed.manifest, nullptr)) addons->push_back(std::move(listed));
    }
    return true;
}

std::optional<std::string> VideoToPlay(const Meta& meta) {
    if (!meta.defaultVideo.empty()) return meta.defaultVideo;
    // A live channel's videos are its programmes: what plays is the channel.
    return meta.videos.empty() || meta.live ? std::optional(meta.id) : std::nullopt;
}

const Video* NextVideo(const Meta& meta, std::string_view video, std::string_view now) {
    if (meta.live) return nullptr;
    const auto current = std::ranges::find(meta.videos, video, &Video::id);
    if (current == meta.videos.end() || current + 1 == meta.videos.end()) return nullptr;
    const Video& next = *(current + 1);
    const bool intoSpecials = next.season.value_or(0) == 0 && current->season.value_or(0) != 0;
    return intoSpecials || next.released > now ? nullptr : &next;
}

const Stream* SameBinge(const Stream& playing, const std::vector<Stream>& next) {
    if (playing.bingeGroup.empty()) return nullptr;
    const auto found = std::ranges::find(next, playing.bingeGroup, &Stream::bingeGroup);
    return found != next.end() ? &*found : nullptr;
}

Request SubtitlesRequest(std::string type, std::string video, const Stream& stream) {
    Request request {"subtitles", std::move(type), std::move(video), {}};
    if (!stream.videoHash.empty()) request.extra.push_back({"videoHash", stream.videoHash});
    if (stream.videoSize) request.extra.push_back({"videoSize", std::to_string(*stream.videoSize)});
    if (!stream.filename.empty()) request.extra.push_back({"filename", stream.filename});
    return request;
}

} // namespace Lumen::Photon
