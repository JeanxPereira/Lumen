#pragma once

// The catalogue over the person's folders, composed as the TV app's (Evidence: VideosUI, Tv*26B131.md): a sidebar, a page of shelves, the
// films and the shows in grids, and the page of a title with its seasons and episodes. The pictures come from the films themselves.
//
// Open seams: CatalogueArtwork (posters, logos and a synopsis, from files beside a film or a service), ShelfPan (a shelf turns by its arrows
// alone; a touchpad's pan across it does nothing), ShelfArrowMaterial (a flat fill: the material under Apple's arrows is not read),
// BannerExtension (the banner runs on under the sidebar in place of Apple's mirrored edge), PagePush (pages change at once: the slide is not read).
#include "Catalogue/Folders.h"
#include "Controls/Style.h"
#include "Library.h"
#include "Media/Stills.h"

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Platform/WindowHost.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/Input.h>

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
        std::function<void()> addFolder;                                   // the folder dialog
        std::function<void(Glassier::Components::MenuRequest)> menu;
        std::function<void()> redraw;                                      // a frame wanted, from any thread
    };
    CatalogueScreen(std::filesystem::path assets, Actions actions);
    ~CatalogueScreen();
    CatalogueScreen(const CatalogueScreen&) = delete;
    CatalogueScreen& operator=(const CatalogueScreen&) = delete;

    // The films played, the last one first; the page stays where it was.
    void Show(std::vector<Seen> films);
    // The folders read again, on a thread.
    void Read() { folders_.Read(); }
    void SetTitleBar(double height);
    bool Update(const Stage& stage, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    void Release();

    bool Pointer(Glassier::Runtime::PointerPhase phase, const Glassier::Platform::PointerEvent& event);
    void Scroll(const Glassier::Platform::ScrollEvent& event);
    // Escape and Backspace go back from a title's page; Return plays it.
    bool Key(Glassier::Runtime::Key key, Glassier::Runtime::KeyPhase phase);
    bool Moving() const;
    std::optional<double> Wake() const;

private:
    void Deliver();

    std::filesystem::path assets_;
    Actions actions_;
    std::shared_ptr<CatalogueModel> model_;
    std::unique_ptr<Glassier::Components::HostingView> page_, sidebar_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
    std::unique_ptr<Glassier::Components::ControlLayers> glass_;
    bool made_ = false;
    std::unique_ptr<Stills> stills_;   // last: their threads ask for frames
    Folders folders_;
};

} // namespace Lumen
