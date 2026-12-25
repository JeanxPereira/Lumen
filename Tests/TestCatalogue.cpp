// The catalogue from the names of files (Catalogue/).
#include "Catalogue/Artwork.h"
#include "Catalogue/Catalogue.h"
#include "Catalogue/FileName.h"
#include "Catalogue/Folders.h"
#include "Catalogue/Shelf.h"
#include "Library.h"

#include <doctest/doctest.h>

#include <fstream>

using namespace Lumen;

namespace {

Naming Read(const char* path) { return ReadName(path, 2027); }
Naming Film(const char* title, int year = 0) { return {title, year, std::nullopt, 0, 0, {}}; }
Naming Episode(const char* show, int season, int episode, const char* title = "", int year = 0) { return {show, year, season, episode, episode, title}; }

} // namespace

TEST_CASE("file names: films") {
    CHECK(Read("Blade.Runner.2049.2017.1080p.BluRay.x264-GRP.mkv") == Film("Blade Runner 2049", 2017));
    CHECK(Read("Blade Runner 2049.mkv") == Film("Blade Runner 2049"));
    CHECK(Read("Blade Runner 2049 (2017) [1080p].mkv") == Film("Blade Runner 2049", 2017));
    CHECK(Read("2012 (2009).mkv") == Film("2012", 2009));
    CHECK(Read("2001 A Space Odyssey.mkv") == Film("2001 A Space Odyssey"));
    CHECK(Read("1917.mkv") == Film("1917"));
    CHECK(Read("Cidade_de_Deus_2002_720p.mp4") == Film("Cidade de Deus", 2002));
    CHECK(Read("O Auto da Compadecida (2000)/filme.mkv") == Film("O Auto da Compadecida", 2000));
    CHECK(Read("Se7en.1080p.mkv") == Film("Se7en"));
    CHECK(Read("Dr. Strangelove (1964).mkv") == Film("Dr. Strangelove", 1964));
    CHECK(Read("Charlotte's Web.mkv") == Film("Charlotte's Web"));
    CHECK(Read("1080p.mkv") == Film("1080p"));
    CHECK(Read("Filmes/A\xC3\xA7\xC3\xA3o.mkv") == Film("A\xC3\xA7\xC3\xA3o"));
    CHECK(Read("[x].mkv") == Film("[x]"));
    CHECK(Read("") == Naming{});
}

TEST_CASE("file names: episodes") {
    CHECK(Read("Severance.S02E03.Who.Is.Alive.2160p.WEB-DL.mkv") == Episode("Severance", 2, 3, "Who Is Alive"));
    CHECK(Read("The Office (2005) - s01e02 - Diversity Day.mkv") == Episode("The Office", 1, 2, "Diversity Day", 2005));
    CHECK(Read("Show 1x04.avi") == Episode("Show", 1, 4));
    CHECK(Read("Show S01 E05.mkv") == Episode("Show", 1, 5));
    CHECK(Read("Dark/Season 2/03 - Ghosts.mkv") == Episode("Dark", 2, 3, "Ghosts"));
    CHECK(Read("Dark (2017)/Temporada 1/Dark - Epis\xC3\xB3" "dio 4.mkv") == Episode("Dark", 1, 4, "", 2017));
    CHECK(Read("Dark/1\xC2\xAA Temporada/E07.mkv") == Episode("Dark", 1, 7));
    CHECK(Read("Dark S03 1080p/Dark.S03E01.mkv") == Episode("Dark", 3, 1));
    CHECK(Read("Dark/Specials/01 Making Of.mkv") == Episode("Dark", 0, 1, "Making Of"));
    CHECK(Read("[Group] Frieren - 05 [1080p].mkv") == Episode("Frieren", 1, 5));
    CHECK(Read("Dark Season 1 Episode 9.mkv") == Episode("Dark", 1, 9));
    Naming two = Episode("Show", 1, 1);
    two.lastEpisode = 2;
    CHECK(Read("Show.S01E01E02.mkv") == two);
    CHECK(Read("Show.S01E01-E02.mkv") == two);
    CHECK(Read("Show.S01E01-02.mkv") == two);
}

TEST_CASE("file names: what looks like an episode and is not") {
    CHECK(Read("Ocean's 11.mkv") == Film("Ocean's 11"));
    CHECK(Read("Apollo - 13.mkv") == Film("Apollo - 13"));
    CHECK(Read("Movie 1920x1080.mkv") == Film("Movie 1920x1080"));
    CHECK(Read("E.T.mkv") == Film("E T"));
    CHECK(Read("Season of the Witch.mkv") == Film("Season of the Witch"));
}

TEST_CASE("catalogue: one show of its files, one title of two years") {
    const std::filesystem::path root = "films";
    std::vector<Found> files;
    for (const char* file : {"Dark/Specials/01.mkv", "Dark/Season 2/01.mkv", "Dark/Season 1/02.mkv", "dark.S01E01.mkv", "Dune (1984).mkv", "Dune (2021).mkv", "Dune.2021.2160p.mkv", "Alien.mkv"})
        files.push_back({root, root / file});
    const std::vector<Title> titles = Gather(files, 2027);
    REQUIRE(titles.size() == 4);
    CHECK(titles[0].name == "Alien");
    CHECK(titles[1].kind == Title::Kind::Show);
    CHECK(titles[1].id == "show:dark");
    REQUIRE(titles[1].videos.size() == 4);
    CHECK(titles[1].videos[0].episode == 1);
    CHECK(titles[1].videos[1].episode == 2);
    CHECK(Seasons(titles[1]) == std::vector<int>{1, 2, 0});
    CHECK(titles[2].id == "film:dune:1984");
    CHECK(titles[3].videos.size() == 2);
}

TEST_CASE("catalogue: a folder read, and the folders over it say nothing") {
    namespace fs = std::filesystem;
    const fs::path home = fs::temp_directory_path() / "LumenTests (1999)", root = home / u8"S\u00E9ries";
    for (const char8_t* file : {u8"Alien.MKV", u8"Alien-trailer.mkv", u8"notes.txt", u8"song.mp3", u8"A\u00E7\u00E3o/Season 1/01.mkv", u8"\u6771\u4EAC.mp4"}) {
        fs::create_directories((root / file).parent_path());
        std::ofstream(root / file) << "x";
    }
    const std::vector<Title> titles = Gather(FindFilms(root, {}), 2027);
    REQUIRE(titles.size() == 3);
    CHECK(titles[0].name == "Alien");
    CHECK(titles[0].year == 0);
    CHECK(titles[1].name == "A\xC3\xA7\xC3\xA3o");
    CHECK(titles[1].videos[0].season == 1);
    CHECK(FindFilms(home / "none", {}).empty());
    fs::remove_all(home);
}

TEST_CASE("folders: one inside another is read once") {
    const auto at = [](const char* path) { return PathText(std::filesystem::path("home") / path); };
    std::vector<std::string> folders = WithFolder({}, at("Films/Old"));
    folders = WithFolder(folders, at("Shows"));
    CHECK(folders.size() == 2);
    CHECK(WithFolder(folders, at("Shows")) == folders);
    CHECK(WithFolder(folders, at("Shows/Dark")) == folders);
    CHECK(WithFolder(folders, at("Shows 2")).size() == 3);
    CHECK(WithFolder(folders, at("Films")) == std::vector<std::string>{at("Shows"), at("Films")});
}

TEST_CASE("shelf: a page's columns, and the arrows' steps") {
    CHECK(CardWidth(GridStyle::Wide, 1060.0) == 230.0);
    CHECK(ColumnsOf(GridStyle::Wide, 999.0) == 3);
    CHECK(ColumnsOf(GridStyle::Library, 1320.0) == 4);
    // Ten cards, four at a time: 250 a card, 1000 a page; the end is 2480 - 980.
    CHECK(ShelfEnd(230.0, 10, 1060.0) == 1500.0);
    CHECK(TurnShelf(0.0, true, 230.0, 10, 1060.0) == 1000.0);
    CHECK(TurnShelf(1000.0, true, 230.0, 10, 1060.0) == 1500.0);
    // From an end that is no multiple, to the multiple the IEEE remainder gives.
    CHECK(TurnShelf(1250.0, false, 230.0, 9, 1060.0) == 0.0);
    CHECK(TurnShelf(1000.0, false, 230.0, 10, 1060.0) == 0.0);
    CHECK(ShelfEnd(230.0, 3, 1060.0) == 0.0);
}

TEST_CASE("shelf: a show goes on with the episode after the last one seen") {
    Title show{Title::Kind::Show, "show:a", "A", 0, {{"1", 1, 1, 1, ""}, {"2", 1, 2, 2, ""}, {"3", 2, 1, 1, ""}}};
    const auto seen = [](const char* path, double position) { return Seen{path, "A", position, 2700.0, 0, std::nullopt, false}; };
    CHECK(NextVideo(show, {}) == 0);
    CHECK(NextVideo(show, {seen("x", 0.0), seen("2", 100.0), seen("1", 2700.0)}) == 1);
    CHECK(NextVideo(show, {seen("2", 2700.0), seen("1", 2700.0)}) == 2);
    CHECK(NextVideo(show, {seen("3", 2700.0)}) == 0);
}

TEST_CASE("shelf: an add-on's show goes on with what is out, and not into its specials") {
    Title show{Title::Kind::Show, "add-on series/tt1", "Show", 0, {}};
    const auto add = [&](const char* id, int season, int episode, const char* released) {
        Video video{{}, season, episode, episode, {}};
        video.id = id, video.released = released;
        show.videos.push_back(video);
    };
    add("a", 1, 1, "2020-01-01T00:00:00.000Z"), add("b", 1, 2, "2020-01-08T00:00:00.000Z"), add("c", 0, 1, "2020-01-01T00:00:00.000Z");
    const auto seen = [](const char* id, double position) { return Seen{{}, "Show", position, 2700.0, 0, std::nullopt, false, Photon::Film{"series", "tt1", id}}; };
    CHECK(NextVideo(show, {seen("b", 100.0)}) == 1);
    CHECK(NextVideo(show, {seen("a", 2700.0)}) == 1);
    CHECK(NextVideo(show, {seen("b", 2700.0)}) == 0);
    show.videos[1].released = "2999-01-01T00:00:00.000Z";
    CHECK(NextVideo(show, {seen("a", 2700.0)}) == 0);
}

TEST_CASE("artwork: an .nfo's words") {
    const std::optional<Nfo> film = ReadNfo("\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<!-- made <by> hand -->\n<movie>\n <title>Am&#233;lie &amp; co</title><title>second</title><plot><![CDATA[She <helps>.]]></plot>"
                                            "<mpaa>Rated R</mpaa><premiered>2001-04-25</premiered><genre>Comedy / Romance</genre><genre>Drama</genre><thumb/>"
                                            "<actor><name>Audrey Tautou</name><role>Am\xC3\xA9lie</role></actor><set><name>None</name></set><director>J-P Jeunet</director></movie>");
    REQUIRE(film);
    CHECK(film->title == "Am\xC3\xA9lie & co");
    CHECK(film->plot == "She <helps>.");
    CHECK(film->certificate == "R");
    CHECK(film->year == 2001);
    CHECK(film->genres == std::vector<std::string>{"Comedy", "Romance", "Drama"});
    CHECK(film->cast == std::vector<std::string>{"Audrey Tautou"});
    CHECK(film->directors == std::vector<std::string>{"J-P Jeunet"});
    // Several episodes in one file: the first's.
    CHECK(ReadNfo("<episodedetails><title>One</title></episodedetails><episodedetails><title>Two</title></episodedetails>")->title == "One");
    CHECK(!ReadNfo("https://www.themoviedb.org/movie/194"));
    CHECK(!ReadNfo("</movie>"));
    CHECK(ReadNfo("<movie><title>Cut")->title.empty());
}

TEST_CASE("artwork: pictures by the film's name, and plain names only in a folder of its own") {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "LumenArtwork";
    fs::remove_all(root);
    for (const char* file : {"Films/Alien (1979).mkv", "Films/Alien (1979)-Poster.JPG", "Films/Heat (1995).mkv", "Films/poster.jpg", "Films/Dune (2021)/Dune.mkv", "Films/Dune (2021)/poster.jpg",
                             "Films/Dune (2021)/fanart.png", "Shows/Dark/Season 1/Dark S01E01.mkv", "Shows/Dark/Season 1/Dark S01E01-thumb.jpg", "Shows/Dark/Season 1/poster.jpg", "Shows/Dark/folder.jpg"}) {
        fs::create_directories((root / file).parent_path());
        std::ofstream(root / file) << "x";
    }
    std::ofstream(root / "Shows/Dark/tvshow.nfo") << "<tvshow><title>Dark</title><plot>Winden.</plot></tvshow>";
    std::ofstream(root / "Shows/Dark/Season 1/Dark S01E01.nfo") << "<episodedetails><title>Secrets</title></episodedetails>";
    std::vector<Title> titles = Gather(FindFilms(root, {}), 2027);
    Dress(titles, {});
    REQUIRE(titles.size() == 4);
    const auto named = [&](const std::string& file) { return PathOf(file).filename().string(); };
    CHECK(named(titles[0].poster) == "Alien (1979)-Poster.JPG");
    CHECK(PathOf(titles[1].poster) == root / "Shows/Dark/folder.jpg");
    CHECK(titles[1].plot == "Winden.");
    CHECK(titles[1].videos[0].title == "Secrets");
    CHECK(named(titles[1].videos[0].still) == "Dark S01E01-thumb.jpg");
    CHECK(PathOf(titles[2].poster) == root / "Films/Dune (2021)/poster.jpg");
    CHECK(named(titles[2].backdrop) == "fanart.png");
    CHECK(titles[3].name == "Heat");
    CHECK(titles[3].poster.empty());
    fs::remove_all(root);
}

TEST_CASE("search: the person's titles by the words of their names") {
    std::vector<Title> titles;
    for (const char* name : {"A Cidade Invisível", "Ação Total", "Cidade de Deus", "Ocean's Eleven", "Spider-Man", "The Man from Earth"}) titles.push_back({Title::Kind::Film, name, name, 0, {}});
    const auto found = [&](const char* words) {
        std::string names;
        for (const Title* title : FindTitles(titles, words)) names += (names.empty() ? "" : "|") + title->name;
        return names;
    };
    CHECK(found("cid") == "Cidade de Deus|A Cidade Invisível");
    CHECK(found("deus CIDADE") == "Cidade de Deus");
    CHECK(found("acao") == "Ação Total");
    CHECK(found("INVISÍVEL") == "A Cidade Invisível");
    CHECK(found("man") == "Spider-Man|The Man from Earth");
    CHECK(found("spiderman") == "Spider-Man");
    CHECK(found("oceans") == "Ocean's Eleven");
    CHECK(found("idade").empty());
    CHECK(found(" - ").empty());
}
