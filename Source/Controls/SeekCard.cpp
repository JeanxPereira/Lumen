#include "Controls/SeekCard.h"

#include "Controls/Look.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/TvPlayerControls.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Lumen {

using namespace Glassier;
namespace C = Glassier::Components;
using namespace Glassier::UI;
using Runtime::Element;
using Runtime::State;

struct SeekCard::Model {
    std::string time;
    SeekPictures::Taken taken;
    Size picture;   // none: the time alone
    std::function<void()> changed;
};

namespace {

constexpr double kHeight = 112.0, kWidest = 224.0, kNarrowest = 64.0, kRadius = 8.0, kBetween = 6.0, kTime = 22.0, kEdge = 12.0, kOver = 10.0;

Element Rounded(const Color& color, double ring = 0.0) {
    C::ControlOverlay look;
    look.color = color, look.cornerRadius = kRadius, look.continuous = true, look.ring = ring;
    return C::Shape(C::ShapeKind::RoundedRectangle, std::move(look));
}

} // namespace

SeekCard::SeekCard(const Media& media, Place place, std::filesystem::path assets, std::function<void()> redraw)
    : media_(media), assets_(std::move(assets)), model_(std::make_shared<Model>()), place_(std::move(place)), redraw_(std::move(redraw)) {
    struct View {
        std::shared_ptr<Model> model;
        State<int> revision = 0;
        Element body() const {
            model->changed = [revision = revision] { revision.Set(*revision + 1); };
            (void)*revision;
            C::ControlOverlay time;
            time.text = model->time, time.pointSize = 12.0, time.semibold = true, time.color = kSelection.fill;
            std::vector<Element> parts;
            if (model->taken.picture) {
                C::ControlOverlay look;
                look.picture = model->taken.picture, look.pictureKey = "seek " + std::to_string(model->taken.number), look.cornerRadius = kRadius, look.continuous = true;
                parts.push_back(C::Picture(std::move(look)).Frame(model->picture.width, model->picture.height).Overlay(Rounded({1.0f, 1.0f, 1.0f, 0.25f}, 1.0)));
            }
            parts.push_back(C::TextLine(std::move(time)).Padding(Runtime::EdgeInsets{0.0, 9.0, 0.0, 9.0}).Frame(std::nullopt, kTime).Background(C::Shape(C::ShapeKind::Capsule, Color{0.0f, 0.0f, 0.0f, 0.6f})));
            return VStack({Runtime::HorizontalAlignment::Center, kBetween}, std::move(parts)).Frame(model->picture.width, model->picture.height + kBetween + kTime, {Runtime::HorizontalAlignment::Center, Bottom});
        }
        bool operator==(const View& other) const { return model == other.model; }
    };
    view_ = std::make_unique<C::HostingView>(View{model_}, [this](Size) { return frame_; });
}

bool SeekCard::Update(const Stage& stage, const std::optional<Style::Pointed>& at, std::vector<Render::Layer*>& order, std::string* error) {
    on_ = at.has_value();
    shown_.To(on_ ? 1.0 : 0.0, stage.now);
    const double opacity = shown_.Value(stage.now);
    if (!on_ && pictures_) pictures_->Leave();
    if (!on_ && opacity <= 0.0) return Release(), true;
    if (at) {
        const double seconds = at->value * media_.Duration(), shape = media_.DisplayHeight() > 0 ? static_cast<double>(media_.DisplayWidth()) / media_.DisplayHeight() : 16.0 / 9.0;
        const Size picture{std::round(std::clamp(kHeight * shape, kNarrowest, kWidest)), kHeight};
        const double height = kHeight + kBetween + kTime;
        SeekPictures::Taken taken;
        // In a low window the time stands alone.
        if (media_.HasVideo() && at->at.y - kOver - height >= kEdge) {
            if (!pictures_)
                pictures_ = std::make_unique<SeekPictures>(place_, media_.Duration(), static_cast<int>(std::lround(picture.width * stage.scale)), static_cast<int>(std::lround(picture.height * stage.scale)), redraw_);
            taken = pictures_->At(seconds);
        }
        const double x = std::clamp(at->at.x - picture.width * 0.5, std::min(kEdge, (stage.body.width - picture.width) * 0.5), std::max(stage.body.width - kEdge - picture.width, (stage.body.width - picture.width) * 0.5));
        frame_ = {std::round(x), std::round(at->at.y - kOver - height), picture.width, height};
        std::string time = C::TvTimeString(seconds);
        if (time != model_->time || taken.number != model_->taken.number || picture.width != model_->picture.width) {
            model_->time = std::move(time), model_->taken = std::move(taken), model_->picture = picture;
            if (model_->changed) model_->changed();
        }
    }
    const auto font = Asset::SystemFont(assets_);
    if (!measure_) measure_ = C::MakeSystemLabelMeasure(font, error, assets_);
    if (!measure_ || (!made_ && !view_->PrepareLayers(stage.renderer.Context(), font, assets_, error))) return false;
    made_ = true;
    view_->Layout(stage.body, {kOverFilm, true, stage.scale, measure_});
    view_->UpdateLayers(stage.renderer.Layers(), stage.body, stage.scale, stage.now);
    view_->Root().SetOpacity(static_cast<float>(opacity));
    order.push_back(&view_->Root());
    return true;
}

void SeekCard::Release() {
    if (made_) view_->ReleaseLayers();
    made_ = false;
}

bool SeekCard::Moving() const { return made_ && (shown_.Moving(Now()) || view_->NeedsFrame() || !on_); }

} // namespace Lumen
