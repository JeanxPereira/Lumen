#pragma once

// The catalogue over the person's folders, composed as the TV app's (Evidence: VideosUI, Tv*26B131.md): a sidebar, a page of shelves, the
// films and the shows in grids, and the page of a title with its seasons and episodes. The pictures come from the films themselves, from what
// lies beside them or from the add-ons (Photon), whose catalogues follow the person's own shelves. Search is a row of the sidebar as it is there;
// what its page looks like is not read, and is Lumen's own, as is the page of a film's versions, from which a stream is chosen.
//
// Open seams: ShelfPan (a shelf turns by its arrows alone; a touchpad's pan across it does nothing), ShelfArrowMaterial (a flat fill: the material under Apple's arrows is not read), BannerExtension (the banner runs on under the sidebar in place of Apple's mirrored edge), PagePush (pages change at once: the slide is not read).
#include "Catalogue/Folders.h"
#include "Controls/Style.h"
#include "Library.h"
#include "Media/Stills.h"
#include "Photon/AddOns.h"
#include "Photon/Catalogues.h"
#include "Photon/FindStreams.h"
#include "Photon/Search.h"
#include "Photon/Streams.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/Input.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lumen {

struct CatalogueModel;

class CatalogueScreen {
public:
    struct Actions {
        std::function<void(const std::filesystem::path&, bool fromStart)> open;
        std::function<void(Photon::Wanted)> openTold;                      // a film of an add-on's
        std::function<void()> giveUp;                                      // which is no longer wanted
        std::function<void()> addFolder;                                   // the folder dialog
        std::function<void(Glassier::Components::MenuRequest)> menu;
        std::function<void()> useCinemeta;                                 // turned on, among the add-ons
        std::function<void()> redraw;                                      // a frame wanted, from any thread
    };
    // `addOns` outlives it.
    CatalogueScreen(std::filesystem::path assets, const Photon::AddOns& addOns, Actions actions);
    ~CatalogueScreen();
    CatalogueScreen(const CatalogueScreen&) = delete;
    CatalogueScreen& operator=(const CatalogueScreen&) = delete;

    // The films played, the last one first; the page stays where it was.
    void Show(std::vector<Seen> films);
    // The folders read again, and the add-ons asked, on threads.
    void Read();
    // The add-on's film that was asked for is not opened any more; `why`, for the person: empty when it did open or is not wanted.
    void Refused(std::string why);
    void GiveUp();
    void SetTitleBar(double height);
    bool Update(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release();

    bool Pointer(Glassier::Runtime::PointerPhase phase, const Glassier::Platform::PointerEvent& event);
    void Scroll(const Glassier::Platform::ScrollEvent& event);
    // Escape and Backspace go back from a title's page; Return plays it. Control and F search.
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase, Glassier::Runtime::KeyModifiers modifiers);
    // Typed: the search's, on its page.
    void Text(const std::string& utf8);
    bool OverText(Glassier::Point point) const;
    bool Moving() const;
    std::optional<double> Wake() const;

private:
    void Deliver();
    void DeliverAddOns();
    // A video of the title told, as the add-ons are asked for it; none when no title is.
    std::optional<Photon::Wanted> WantedOf(const std::string& video) const;
    void PlayTold(const std::string& video, bool fromStart = false);
    // The page of a film's versions, and one of them played.
    void Choose(Photon::Wanted wanted);
    void PlayVersion(const Photon::Stream& stream);
    void Open(Photon::Wanted wanted);
    void LookNext();   // the add-ons asked what comes after the last episode seen of each show
    void Find();   // the add-ons asked for the words

    std::filesystem::path assets_;
    Actions actions_;
    std::shared_ptr<CatalogueModel> model_;
    std::unique_ptr<Glassier::Components::HostingView> page_, sidebar_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
    std::unique_ptr<Glassier::Components::ControlLayers> glass_;
    bool made_ = false;
    const Photon::AddOns& addOns_;
    std::vector<Photon::Film> ended_;  // the shows' last episodes, seen to their end, whose next is not known yet
    std::uint64_t revision_ = 0;       // the add-ons' when they were last asked; 0: the library was not opened
    std::unique_ptr<Stills> stills_;   // last: their threads ask for frames
    std::unique_ptr<Stills> fetched_;  // the pictures that have to be fetched, some at a time
    Photon::Catalogues catalogues_;
    Photon::Search search_;
    Photon::Streams streams_;
    Folders folders_;
};

} // namespace Lumen
