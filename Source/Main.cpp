// Lumen <film>: the film in its window (Player.h). Check.cpp has what looks at it.
#include "CommandLine.h"
#include "Player.h"

#include <GlassierApp/App.h>

#include <cstdio>
#include <memory>
#include <string>

int main(int argc, char** argv) {
    using namespace Glassier;
    const auto film = Lumen::FileArgument(argc, argv);
    if (!film) return App::ReportFailure("Lumen", "No file was given: start the program with a film's path, or drop the file on the program."), 2;
    const std::filesystem::path assets = Lumen::FindAssets();
    if (assets.empty()) return App::ReportFailure("Lumen", "Glassier's Assets were not found above the program, nor named by GLASSIER_ASSETS."), 2;
    std::string error;
    const std::unique_ptr<Lumen::Player> player = Lumen::Player::Open(*film, assets, &error);
    if (!player) return App::ReportFailure("Lumen", error), 1;
    if (!player->Film().AudioFailure().empty()) std::fprintf(stderr, "Lumen: the film plays silent: %s\n", player->Film().AudioFailure().c_str());
    const int code = player->Run({}, player->Content(), &error);
    if (code != 0) App::ReportFailure("Lumen", error);
    return code;
}
