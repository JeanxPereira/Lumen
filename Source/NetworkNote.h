#pragma once

// What stands over a film from the network that cannot go on: the system's spinner while it waits for more, or why no more comes.
#include "Controls/Style.h"
#include "Media/Media.h"

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Render/Layer.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lumen {

class NetworkNote {
public:
    explicit NetworkNote(std::filesystem::path assets);
    ~NetworkNote();

    // What a film calls for now: nothing (a wait of a moment is not told), the spinner or the reason.
    enum class Kind { None, Waiting, Lost };
    static Kind KindOf(const Media& media);

    // Its layer added to `order` when there is something to tell.
    bool Update(const Stage& stage, const Media& media, std::vector<Glassier::Render::Layer*>& order, std::string* error);
    bool Moving() const { return shown_ == Kind::Waiting; }
    void Release();

private:
    struct Model;
    std::filesystem::path assets_;
    std::shared_ptr<Model> model_;
    std::unique_ptr<Glassier::Components::HostingView> view_;
    std::shared_ptr<const Glassier::Components::LabelMeasure> measure_;
    Kind shown_ = Kind::None;
    bool made_ = false;
};

} // namespace Lumen
