#include "Captions.h"
#include "Media/Subtitles.h"

#include <Glassier/Platform/Preferences.h>

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Lumen;

namespace {

// Every byte 10 wide, a line 20 high.
struct Fixed final : Glassier::Components::LabelMeasure {
    Glassier::Size Measure(const std::string& text, double, double, std::vector<std::string>&) const override { return {10.0 * static_cast<double>(text.size()), 20.0}; }
};

std::shared_ptr<const Subtitle> Cue(double start, double end, std::string text) {
    return std::make_shared<const Subtitle>(Subtitle{start, end, std::move(text), {}});
}

} // namespace

TEST_CASE("Subtitles: an event's text loses its overrides and drawings, and keeps its lines") {
    CHECK(SubtitleTextOf("0,0,Default,,0,0,0,,Hello, you") == "Hello, you");
    CHECK(SubtitleTextOf("0,0,Default,,0,0,0,,{\\an8\\i1}One{\\i0}\\N two\\hthree \\n") == "One\ntwo three");
    CHECK(SubtitleTextOf("0,0,Default,,0,0,0,,{\\pos(4,5)}Shown{\\p1}m 0 0 l 5 5{\\p0} still") == "Shown still");
    CHECK(SubtitleTextOf("0,0,Default,,0,0,0,,an open { brace") == "an open { brace");
    CHECK(SubtitleTextOf("not an event").empty());
}

TEST_CASE("Subtitles: the cues that show at a time, the same one read again being one") {
    SubtitleCues cues;
    cues.Add({5.0, 7.0, "second", {}});
    cues.Add({1.0, 6.0, "first", {}});
    cues.Add({1.0, 6.0, "first", {}});
    cues.Add({3.0, 3.0, "empty", {}});
    CHECK(cues.Count() == 2);
    CHECK(cues.At(0.5).empty());
    REQUIRE(cues.At(5.5).size() == 2);
    CHECK(cues.At(5.5)[0]->text == "first");
    CHECK(cues.At(6.0).size() == 1);
    CHECK(cues.At(7.0).empty());
}

TEST_CASE("Subtitles: an open cue ends at the next, and goes with a seek") {
    SubtitleCues cues;
    cues.Add({1.0, Subtitle::kOpen, {}, {SubtitlePicture{}}});
    CHECK(cues.At(100.0).size() == 1);
    cues.Close(4.0);
    CHECK(cues.At(3.0).size() == 1);
    CHECK(cues.At(4.0).empty());
    cues.Add({4.0, Subtitle::kOpen, {}, {SubtitlePicture{}}});
    cues.DropOpen();
    CHECK(cues.Count() == 1);
    for (int i = 10; i < 20; ++i) cues.Add({static_cast<double>(i), i + 1.0, "x", {}});
    cues.Keep(3, 15.0);
    CHECK(cues.Count() == 3);
    CHECK(cues.At(15.5).size() == 1);
}

TEST_CASE("Subtitles: a track's name, a file's tag beside the film, and the track shown first") {
    CHECK(TrackName("", "pt-BR", 1) == "Portuguese (Brazil)");
    CHECK(TrackName("SDH", "eng", 1) == "English (SDH)");
    CHECK(TrackName("English SDH", "eng", 1) == "English SDH");
    CHECK(TrackName("", "und", 3) == "Track 3");
    CHECK(BesideTag("Film", "film") == "");
    CHECK(BesideTag("Film", "Film.pt-BR") == "pt-BR");
    CHECK_FALSE(BesideTag("Film", "Film 2").has_value());
    CHECK_FALSE(BesideTag("Film", "Other").has_value());
    const SubtitleTrack english{"", "eng"}, forced{"", "en", true}, foreign{"", "fre", true}, beside{"", "por", false, true};
    CHECK_FALSE(FirstSubtitles({english}, "eng").has_value());
    CHECK(FirstSubtitles({english, foreign, forced}, "eng") == 2);
    CHECK(FirstSubtitles({english, beside}, "eng") == 1);
}

namespace {

SubtitleTrack Added(const char* language, const char* id = "") {
    SubtitleTrack track{"", language};
    track.added = true, track.id = id, track.rank = LanguageRank(language, {"pt-BR", "eng", "en"});
    return track;
}

} // namespace

TEST_CASE("Subtitles: a language by its code, OpenSubtitles' own or its name, among a person's") {
    CHECK(LanguageName("pob") == "Portuguese (Brazil)");
    CHECK(LanguageName("zht") == "Chinese (Traditional)");
    CHECK(LanguageName("xyz") == "xyz");
    const std::vector<std::string> mine{"pt-BR", "en-US"};
    CHECK(LanguageRank("pob", mine) == 0);
    CHECK(LanguageRank("por", mine) == 1);
    CHECK(LanguageRank("Portuguese (Brazil)", mine) == 0);
    CHECK(LanguageRank("eng", mine) == 3);
    CHECK(LanguageRank("fre", mine) == SubtitleTrack::kForeign);
    CHECK(LanguageRank("xyz", {"xyz"}) == SubtitleTrack::kForeign);
    CHECK(std::string(LegacyEncoding("rus")) == "CP1251");
    CHECK(std::string(LegacyEncoding("pob")) == "CP1252");
    CHECK(std::string(LegacyEncoding("zht")) == "BIG5");
    CHECK(std::string(LegacyEncoding("")) == "CP1252");
}

TEST_CASE("Subtitles: the add-ons' tracks by language, a person's first and the others in the alphabet's order") {
    const std::vector<SubtitleTrack> tracks{{"SDH", "eng"}, Added("ita"), Added("eng"), Added("pob"), Added("fre"), Added("por"), Added("pob")};
    CHECK(TrackNames(tracks) == std::vector<std::string>{"English (SDH)", "Italian", "English", "Portuguese (Brazil)", "French", "Portuguese", "Portuguese (Brazil) 2"});
    const TrackGroups groups = GroupTracks(tracks);
    CHECK(groups.own == std::vector<std::size_t>{0});
    REQUIRE(groups.near.size() == 3);
    CHECK(groups.near[0].name == "Portuguese (Brazil)");
    CHECK(groups.near[0].tracks == std::vector<std::size_t>{3, 6});
    CHECK(groups.near[1].name == "Portuguese");
    CHECK(groups.near[2].name == "English");
    REQUIRE(groups.others.size() == 2);
    CHECK(groups.others[0].name == "French");
}

TEST_CASE("Subtitles: the add-on's track chosen before is found again, or one in its language") {
    const std::vector<SubtitleTrack> tracks{{"", "pob"}, Added("por", "1"), Added("pob", "2"), Added("pob", "3")};
    CHECK(FindChosen(tracks, "pob", "3", false) == 3);
    CHECK_FALSE(FindChosen(tracks, "pob", "9", false).has_value());
    CHECK(FindChosen(tracks, "pob", "9", true) == 2);
    CHECK(FindChosen({tracks[0], tracks[1]}, "pob", "", true) == 1);
    CHECK_FALSE(FindChosen(tracks, "fre", "", true).has_value());
}

TEST_CASE("Subtitles: of an add-on's many in one language the one made for the file that plays is first") {
    const char* const file = "A.Film.2019.1080p.BluRay.x264-GROUP.mkv";
    CHECK(Likeness(file, "a film 2019 1080p bluray x264 group.srt") == doctest::Approx(1.0));
    CHECK(Likeness(file, "A.Film.2019.720p.HDTV-OTHER") > 0.0);
    CHECK(Likeness("", file) == 0.0);
    std::vector<SubtitleTrack> tracks;
    for (const char* const release : {"A.Film.2019.720p.HDTV.x264-OTHER.srt", "A.Film.2019.1080p.BluRay.x264-GROUP.srt", "A.Film.2019.1080p.BluRay.x264-GROUP.srt"}) {
        tracks.push_back(Added("pob"));
        tracks.back().release = release, tracks.back().likeness = Likeness(release, file);
    }
    CHECK(GroupTracks(tracks).near.at(0).tracks == std::vector<std::size_t>{1, 2, 0});
    CHECK(FindChosen(tracks, "pob", "", true) == 1);
    tracks[1].failed = true;
    CHECK(TrackNames(tracks) == std::vector<std::string>{"A.Film.2019.720p.HDTV.x264-OTHER.srt", "A.Film.2019.1080p.BluRay.x264-GROUP.srt (did not load)", "A.Film.2019.1080p.BluRay.x264-GROUP.srt 2"});
    tracks[0].release = "A.Film.With.A.Name.That.Goes.On.And.On.2019.2160p.UHD.BluRay.REMUX-GROUP.srt";
    CHECK(TrackNames(tracks)[0] == "A.Film.With.A.Name.That.Goes.On.\xE2\x80\xA6" "D.BluRay.REMUX-GROUP.srt");
}

TEST_CASE("Captions: a line breaks at its last space that fits, and inside a word only when the word alone does not") {
    const Fixed measure;
    CHECK(CaptionLines("one two three", 80.0, 13.0, 1.0, measure) == std::vector<std::string>{"one two", "three"});
    CHECK(CaptionLines("one\ntwo", 80.0, 13.0, 1.0, measure) == std::vector<std::string>{"one", "two"});
    CHECK(CaptionLines("abcdefghij", 40.0, 13.0, 1.0, measure) == std::vector<std::string>{"abcd", "efgh", "ij"});
    // A letter of more than one byte is never cut, even in a width it does not fit.
    CHECK(CaptionLines("\xC3\xA9\xC3\xA9", 10.0, 13.0, 1.0, measure) == std::vector<std::string>{"\xC3\xA9", "\xC3\xA9"});
}

TEST_CASE("Captions: the box holds its lines at the bottom of nine tenths of the picture, or over the lowest line allowed") {
    const Fixed measure;
    const std::vector<std::shared_ptr<const Subtitle>> cues{Cue(0.0, 1.0, "first\nthe second")};
    const Glassier::Rect film{0.0, 0.0, 1000.0, 600.0};
    const auto parts = CaptionParts(cues, film, 600.0, 1.0, measure);
    REQUIRE(parts.size() == 3);
    CHECK(parts[1].text == "first");
    CHECK(parts[0].frame.y + parts[0].frame.height == doctest::Approx(570.0));
    CHECK(parts[0].frame.x == doctest::Approx(444.0));
    CHECK(parts[0].frame.width == 112.0);
    CHECK(parts[0].frame.height == 46.0);
    CHECK(parts[2].frame.x == doctest::Approx(450.0));
    CHECK(parts[2].frame.y - parts[1].frame.y == doctest::Approx(24.0));
    // As much over the first line as under the last.
    CHECK(parts[1].frame.y - parts[0].frame.y == doctest::Approx(570.0 - (parts[2].frame.y + parts[2].frame.height)));
    const auto lifted = CaptionParts(cues, film, 500.0, 1.0, measure);
    CHECK(lifted[0].frame.y + lifted[0].frame.height == doctest::Approx(500.0));
    CHECK(CaptionParts({}, film, 600.0, 1.0, measure).empty());
}

TEST_CASE("Captions: cues that show together have a box each, the earliest at the bottom and the later ones standing on it") {
    const Fixed measure;
    const std::vector<std::shared_ptr<const Subtitle>> cues{Cue(0.0, 2.0, "first"), Cue(1.0, 2.0, "the second")};
    const auto parts = CaptionParts(cues, {0.0, 0.0, 1000.0, 600.0}, 600.0, 1.0, measure);
    REQUIRE(parts.size() == 4);
    CHECK(parts[1].text == "first");
    CHECK(parts[0].frame.y + parts[0].frame.height == doctest::Approx(570.0));
    CHECK(parts[3].text == "the second");
    CHECK(parts[2].frame.y + parts[2].frame.height == doctest::Approx(parts[0].frame.y));
}

TEST_CASE("Captions: a style with no box has a band for each line, or an outline under each") {
    const Fixed measure;
    const std::vector<std::shared_ptr<const Subtitle>> cues{Cue(0.0, 1.0, "first\nthe second")};
    const Glassier::Rect film{0.0, 0.0, 1000.0, 600.0};
    const auto classic = CaptionParts(cues, film, 600.0, 1.0, measure, CaptionStyle::Classic);
    REQUIRE(classic.size() == 4);
    CHECK(classic[0].text.empty());
    CHECK(classic[1].frame.y == doctest::Approx(classic[3].frame.y));
    CHECK(classic[1].frame.width == doctest::Approx(classic[3].frame.width));
    CHECK(classic[3].monospaced);
    const auto outline = CaptionParts(cues, film, 600.0, 1.0, measure, CaptionStyle::OutlineText);
    REQUIRE(outline.size() == 4);
    CHECK(outline[1].stroke > 0.0);
    CHECK(outline[1].text == outline[3].text);
    CHECK(outline[3].stroke == 0.0);
    const auto large = CaptionParts(cues, film, 600.0, 1.0, measure, CaptionStyle::LargeText);
    CHECK(large[1].pointSize == doctest::Approx(classic[3].pointSize * 1.5));
}

TEST_CASE("Captions: the style taken is kept in the user's defaults by its profile") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "LumenTestPreferences";
    std::filesystem::create_directories(folder);
#ifdef _WIN32
    _putenv_s("GLASSIER_PREFERENCES", folder.string().c_str());
#else
    setenv("GLASSIER_PREFERENCES", folder.c_str(), 1);
#endif
    REQUIRE(Glassier::Platform::Preferences::DomainFile("com.apple.mediaaccessibility").parent_path() == folder);
    CHECK(ActiveCaptionStyle() == CaptionStyle::TransparentBackground);
    SetActiveCaptionStyle(CaptionStyle::Classic);
    CHECK(ActiveCaptionStyle() == CaptionStyle::Classic);
    const auto saved = Glassier::Platform::Preferences::CopyValue("com.apple.mediaaccessibility", "MACaptionActiveProfile");
    REQUIRE(saved);
    CHECK(saved->text == "MACaptionProfile-Classic");
    std::filesystem::remove_all(folder);
}
