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
