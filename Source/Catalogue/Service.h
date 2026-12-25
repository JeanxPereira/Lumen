#pragma once

// TMDB, asked for what no file beside a film says: posters, backdrops, logos, the story, who made it, and a show's episodes. Off until the
// person turns it on and gives a key of their own; what is sent is a title's name and year.
//
// What it answers is kept in a folder of Lumen's for each title, under the names Artwork.h reads, and never beside the films.
// https://developer.themoviedb.org/reference
#include "Catalogue/Artwork.h"
#include "Catalogue/Catalogue.h"
#include "Net/Fetch.h"

#include <Glassier/Asset/PropertyList.h>

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>

namespace Lumen {

struct ServiceChoice {
    bool on = false;
    std::string key;    // the API key or the API Read Access Token
    bool operator==(const ServiceChoice&) const = default;
};
// Preferences, domain "Lumen", keys "Service" and "ServiceKey". Any thread.
ServiceChoice ChosenService();
void ChooseService(const ServiceChoice& choice);
// Whether a text has a key's form, before it is sent anywhere.
bool KeyShaped(const std::string& text);

enum class ServiceAnswer { Good, BadKey, Silent };   // Silent: no answer, or one that says to come back later
ServiceAnswer TryKey(const std::string& key);

// The film or show of a search's results that a title is: one of its name, or the first of its year; the only one when nothing else tells.
std::optional<int> ChooseResult(const Glassier::Asset::Value& answer, const Title& title);
// What a film's or a show's details say; `region`'s certificate, else the United States'.
Nfo NfoOf(const Glassier::Asset::Value& details, Title::Kind kind, const std::string& region);
// The best logo's path in the details: the language's, then English, then one without words; an .svg is not one.
std::string LogoOf(const Glassier::Asset::Value& details, const std::string& language);

// Where a title's answers are kept.
std::filesystem::path ServiceFolder(const Title& title);

class Service {
public:
    explicit Service(std::string key);
    // Asks for what the title lacks and was not asked for of late; `episodes`: its seasons', once the title itself was found. `changed` is
    // set when there is something new in its folder.
    ServiceAnswer Ask(const Title& title, bool episodes, bool& changed);

private:
    std::optional<Glassier::Asset::Value> Read(const std::string& path, const std::string& query, ServiceAnswer& answer);
    bool Keep(const std::string& picture, const char* size, const std::filesystem::path& file);

    std::string key_, language_, region_;
    Fetcher fetcher_;
};

// Other addresses than TMDB's (a check).
void SetServiceAddress(std::string address);

} // namespace Lumen
