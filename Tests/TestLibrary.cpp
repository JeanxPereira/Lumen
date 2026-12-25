// The films played before (Library.h).
#include "Library.h"

#include <doctest/doctest.h>

using namespace Lumen;

TEST_CASE("library: a film is taken up where it was left, but not at its start or its credits") {
    const auto at = [](double position, double duration) { return ResumeAt({"a", "A", position, duration, 0, std::nullopt, false}); };
    CHECK(at(14.0, 7200.0) == 0.0);
    CHECK(at(3000.0, 7200.0) == 3000.0);
    CHECK(at(6539.0, 7200.0) == 6539.0);   // the last 11 minutes of a long one
    CHECK(at(6540.0, 7200.0) == 0.0);
    CHECK(at(2459.0, 2700.0) == 2459.0);   // the last 4 of an episode
    CHECK(at(2460.0, 2700.0) == 0.0);
    CHECK(at(89.0, 100.0) == 89.0);
    CHECK(at(90.0, 100.0) == 0.0);
    CHECK(at(50.0, 0.0) == 50.0);          // a length the file does not say
    CHECK(PartPlayed({"a", "A", 50.0, 100.0, 0, std::nullopt, false}) == doctest::Approx(0.5));
    CHECK(PartPlayed({"a", "A", 50.0, 0.0, 0, std::nullopt, false}) == 0.0);
}

TEST_CASE("library: a film seen to its end stays seen when it is begun again") {
    std::vector<Seen> films;
    const auto play = [&](double position) {
        PutFirst(films, {"a", "A", position, 2700.0, 0, std::nullopt, false}, 3);
        return WatchedOf(films[0]);
    };
    CHECK(play(5.0) == Watched::No);
    CHECK(play(1000.0) == Watched::Partly);
    CHECK(play(2690.0) == Watched::Yes);
    CHECK(play(1000.0) == Watched::Partly);
    CHECK(play(0.0) == Watched::Yes);
}

TEST_CASE("library: the last film is first, once, and the oldest go") {
    std::vector<Seen> films;
    for (const char* path : {"a", "b", "c", "a"}) PutFirst(films, {path, path, 1.0, 2.0, 0, std::nullopt, false}, 3);
    REQUIRE(films.size() == 3);
    CHECK(films[0].path == "a");
    CHECK(films[1].path == "c");
    PutFirst(films, {"d", "d", 1.0, 2.0, 0, std::nullopt, false}, 3);
    CHECK(films.size() == 3);
    CHECK(films.back().path == "c");
}

TEST_CASE("library: the films come back as they were kept") {
    const std::vector<Seen> films = {{"D:\\Filmes\\A\xC3\xA7\xC3\xA3o.mkv", "A\xC3\xA7\xC3\xA3o", 12.5, 100.0, 1, 2, true}, {"b", "", 0.0, 0.0, 0, std::nullopt, false}};
    CHECK(FromValue(ToValue(films)) == films);
    Glassier::Asset::Value list = ToValue(films);
    list.items.push_back({});   // not a film
    CHECK(FromValue(list) == films);
    CHECK(PathText(PathOf(films[0].path)) == films[0].path);
}

namespace {

Seen Episode(const char* id, int number, double position, const char* file = "", const char* group = "") {
    Photon::Film film{"series", "tt1", id, "Show", 1, number};
    film.file = file, film.group = group;
    return {{}, film.Words(), position, 2700.0, 0, std::nullopt, false, film};
}

} // namespace

TEST_CASE("library: an add-on's film is kept by its ids, whatever its stream") {
    std::vector<Seen> films;
    PutFirst(films, Episode("tt1:1:1", 1, 2690.0, "a.mkv"), 9);
    PutFirst(films, Episode("tt1:1:2", 2, 100.0, "b.mkv"), 9);
    PutFirst(films, Episode("tt1:1:1", 1, 50.0, "c.mkv"), 9);
    REQUIRE(films.size() == 2);
    CHECK(films[0].from->file == "c.mkv");
    CHECK(films[0].played);
    CHECK(films[0].title == "Show \xC2\xB7 S1, E1");
    films.push_back({"D:\\a.mkv", "A", 1.0, 2.0, 0, std::nullopt, false});
    films[0].from->poster = "https://a/p.jpg", films[0].from->within = true;
    CHECK(FromValue(ToValue(films)) == films);
    // A film of theirs is one whatever its video; an episode is not.
    CHECK(Photon::KeyOf("movie", "tt2", "x") == Photon::KeyOf("movie", "tt2", "y"));
    CHECK(Photon::KeyOf("series", "tt1", "x") != Photon::KeyOf("series", "tt1", "y"));
}

TEST_CASE("library: a show goes on in the version it was seen in") {
    const std::vector<Seen> films = {Episode("tt1:1:2", 2, 100.0, "b.mkv", "1080p"), Episode("tt1:1:1", 1, 2690.0, "a.mkv", "720p")};
    Photon::Film next{"series", "tt1", "tt1:1:3"}, again{"series", "tt1", "tt1:1:1"}, other{"series", "tt9", "tt9:1:1"};
    next.file = "b.mkv";   // as it is copied from the last one
    for (Photon::Film* const film : {&next, &again, &other}) GoOnWith(*film, films);
    CHECK(next.file.empty());
    CHECK(next.group == "1080p");
    CHECK(again.file == "a.mkv");
    CHECK(again.group == "720p");
    CHECK(other.group.empty());
}

TEST_CASE("library: a show goes on with the add-on's subtitles in the language of its last episode") {
    std::vector<Seen> films = {Episode("tt1:1:2", 2, 100.0), Episode("tt1:1:1", 1, 2690.0)};
    films[0].added = ChosenSubtitles{"pob", "42"};
    CHECK(FromValue(ToValue(films)) == films);
    CHECK(SubtitlesFor({"series", "tt1", "tt1:1:2"}, films) == ChosenSubtitles{"pob", "42"});
    CHECK(SubtitlesFor({"series", "tt1", "tt1:1:3"}, films) == ChosenSubtitles{"pob", ""});
    // One that was seen without them stays so.
    CHECK_FALSE(SubtitlesFor({"series", "tt1", "tt1:1:1"}, films).has_value());
    CHECK_FALSE(SubtitlesFor({"series", "tt9", "tt9:1:1"}, films).has_value());
}

TEST_CASE("library: the time a film has left, or its length when it starts again") {
    const auto text = [](double position, double duration) { return TimeText({"a", "A", position, duration, 0, std::nullopt, false}); };
    CHECK(text(2400.0, 6720.0) == "1 h 12 min left");
    CHECK(text(3120.0, 6720.0) == "1 h left");
    CHECK(text(600.0, 2280.0) == "28 min left");
    CHECK(text(75.0, 100.0) == "Less than a minute left");
    CHECK(text(0.0, 6720.0) == "1 h 52 min");
    CHECK(text(6710.0, 6720.0) == "1 h 52 min");
    CHECK(text(30.0, 0.0).empty());
}
