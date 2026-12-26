// Lumen [film]: the film in its window (Player.h), the start screen when none is given. Check.cpp has what looks at it.
#include "CommandLine.h"
#include "Photon/Torrents.h"
#include "Player.h"

#include <GlassierApp/App.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

int main(int argc, char** argv) {
    using namespace Glassier;
    std::string error;
    const std::filesystem::path assets = App::ReadyAssets("Lumen", Lumen::FindAssets(), &error);
    if (assets.empty() && !error.empty()) return App::ReportFailure("Lumen", error), 2;
    if (assets.empty()) return 0;   // the files of macOS were offered, and refused
    std::optional<std::filesystem::path> film = Lumen::FileArgument(argc, argv), torrent;
    if (film && Lumen::Photon::IsTorrentFile(*film)) torrent = std::exchange(film, std::nullopt);
    const std::unique_ptr<Lumen::Player> player = film ? Lumen::Player::Open({.file = *film}, assets, true, &error) : Lumen::Player::Start(assets, true);
    if (!player) return App::ReportFailure("Lumen", error), 1;
    if (torrent) player->Change(*torrent);   // it opens over the start screen: those who share it are to be found
    if (film && !player->Film().AudioFailure().empty()) std::fprintf(stderr, "Lumen: the film plays silent: %s\n", player->Film().AudioFailure().c_str());
    const int code = player->Run({}, player->Content(), &error);
    if (code != 0) App::ReportFailure("Lumen", error);
    return code;
}
