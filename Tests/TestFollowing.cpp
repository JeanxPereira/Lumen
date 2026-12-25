// What comes after an episode: among files made for the test, and by what is told of a series.
#include "Following.h"

#include "Library.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Lumen;

TEST_SUITE_BEGIN("following");

TEST_CASE("following: the next file of a show, by its season's folders, and none after a film or the last one") {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "LumenFollowing";
    std::filesystem::remove_all(root);
    const auto put = [&](const char* name) {
        const std::filesystem::path file = root / name;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file) << "x";
        return file;
    };
    const auto first = put("Shows/The Show/Season 1/The Show S01E01.mkv"), again = put("Shows/The Show/Season 1/The Show S01E01 720p.mkv"), second = put("Shows/The Show/Season 1/The Show S01E02 The Name.mkv");
    const auto third = put("Shows/The Show/Season 2/The Show S02E01.mkv"), special = put("Shows/The Show/Specials/The Show S00E01.mkv");
    const auto loose = put("Loose/Other.S03E07.1080p.mkv"), after = put("Loose/Other.S03E09.1080p.mkv"), film = put("Loose/Film.2019.mkv"), last = put("Loose/Third.S01E04.mkv");
    const auto next = [](const std::filesystem::path& file) {
        const std::optional<Following> found = FollowingFile(file, {});
        return found ? PathText(found->file) + " " + found->episode : std::string("none");
    };
    const auto art = put("Shows/The Show/fanart.jpg"), logo = put("Shows/The Show/clearlogo.png");
    CHECK(next(first) == PathText(second) + " S1, E2");
    CHECK(FollowingFile(first, {})->backdrop == PathText(art));
    CHECK(FollowingFile(second, {})->logo == PathText(logo));
    CHECK(FollowingFile(loose, {})->backdrop.empty());
    CHECK(next(again) == PathText(second) + " S1, E2");
    CHECK(next(second) == PathText(third) + " S2, E1");
    CHECK(next(third) == "none");
    CHECK(next(loose) == PathText(after) + " S3, E9");
    CHECK(next(after) == "none");
    CHECK(next(film) == "none");
    CHECK(next(last) == "none");
    CHECK(next(special) == "none");
    CHECK(SeasonBeside(first, {}) == std::vector<std::filesystem::path>{second});
    CHECK(SeasonBeside(third, {}).empty());
    CHECK(SeasonBeside(after, {}) == std::vector<std::filesystem::path>{loose});
    CHECK(SeasonBeside(film, {}).empty());
    std::filesystem::remove_all(root);
}

TEST_CASE("following: a series goes on with what is told of its next episode, once it is out") {
    Photon::Meta meta;
    meta.videos.resize(3);
    for (int i = 0; i < 3; ++i) {
        Photon::Video& video = meta.videos[static_cast<std::size_t>(i)];
        video.id = "s:1:" + std::to_string(i + 1), video.season = 1, video.episode = i + 1, video.thumbnail = "https://x/" + std::to_string(i + 1), video.released = i == 2 ? "2999" : "2020";
    }
    const std::optional<Photon::Film> next = Photon::FilmAfter({"series", "s", "s:1:1", "Name", 1, 1}, meta, "2026");
    REQUIRE(next.has_value());
    CHECK(next->video == "s:1:2");
    CHECK(next->Words() == "Name \xC2\xB7 S1, E2");
    CHECK(next->still == "https://x/2");
    CHECK_FALSE(Photon::FilmAfter(*next, meta, "2026").has_value());
}

TEST_CASE("following: it is offered from the credits' chapter, else shortly before the end") {
    CHECK(OfferedFrom({{"Opening", 0.0}, {"Opening Credits", 60.0}, {"Part B", 700.0}, {"Ending", 1290.0}, {"Preview", 1380.0}}, 1400.0) == 1290.0);
    CHECK(OfferedFrom({{"Opening Credits", 60.0}, {"Chapter 2", 900.0}}, 2700.0) == 2670.0);
    CHECK(OfferedFrom({{"ED", 1300.0}}, 1400.0) == 1300.0);
    CHECK(OfferedFrom({{"Wounded", 1300.0}}, 1400.0) == 1370.0);
    CHECK(OfferedFrom({}, 300.0) == 290.0);
    CHECK(OfferedFrom({}, 1400.0, 20.0) == 1380.0);
    CHECK_FALSE(OfferedFrom({}, 0.0).has_value());
    Place remote;
    remote.address.url = "https://x/film.mp4";
    CHECK(StandsIn(remote, 30.0));
    CHECK_FALSE(StandsIn(remote, 1300.0));
    CHECK_FALSE(StandsIn({}, 30.0));
}

TEST_CASE("following: episodes go on by themselves for two hours, and after those until more than three have") {
    CHECK(GoesOn({9, 100.0}, 7299.0));
    CHECK(GoesOn({3, 100.0}, 7300.0));
    CHECK_FALSE(GoesOn({4, 100.0}, 7300.0));
    CHECK(GoesOn({0, 100.0}, 90000.0));
}

TEST_SUITE_END();
