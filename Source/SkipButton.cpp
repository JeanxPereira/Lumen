#include "SkipButton.h"

#include "Controls/Ramp.h"
#include "Pace.h"

#include <GlassierApp/App.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>

namespace Lumen {

using namespace Glassier;

// What the thread that looks for the opening has of the button; it may outlive it.
struct SkipButton::Board {
    std::mutex mutex;
    std::stop_source stop;
    std::function<void()> redraw;   // null: the button went
    std::vector<Skip> skips;
};

struct SkipButton::Model {
    std::string words = "Skip Intro";
    std::function<void()> press, changed;
};

namespace {

constexpr Size kSize{116.0, 28.0};
constexpr double kAlone = 10.0;   // seconds it shows without the controls

} // namespace

SkipButton::SkipButton(Media& media, const Place& place, std::filesystem::path assets, std::function<void()> redraw) : media_(media), board_(std::make_shared<Board>()), model_(std::make_shared<Model>()) {
    board_->redraw = std::move(redraw), board_->skips = SkipsOf(media.Chapters(), media.Duration());
    model_->press = [this] { Press(); };
    struct View {
        std::shared_ptr<Model> model;
        Runtime::State<int> revision = 0;
        Runtime::Element body() const {
            model->changed = [revision = revision] { revision.Set(*revision + 1); };
            (void)*revision;
            return CardButton(model->words, true, kSize.width, model->press);
        }
        bool operator==(const View& other) const { return model == other.model; }
    };
    card_ = std::make_unique<FilmCard>(std::move(assets), View{model_}, [](Size) { return kSize; });
    // The sound is read of files alone: an add-on's episodes would have to be fetched.
    if (place.Remote() || !media.HasSound() || std::ranges::any_of(board_->skips, [](const Skip& skip) { return skip.words == "Skip Intro"; })) return;
    std::thread([board = board_, file = place.file, stop = board_->stop.get_token()] {
        KeepBehind();
        const std::filesystem::path data = App::DataFolder();
        const std::optional<Skip> found = FindOpening(file, data.empty() ? data : data / "Lumen" / "Sounds", stop);
        const std::lock_guard<std::mutex> lock(board->mutex);
        if (!found || !board->redraw) return;
        board->skips.push_back(*found);
        board->redraw();
    }).detach();
}

SkipButton::~SkipButton() {
    const std::lock_guard<std::mutex> lock(board_->mutex);
    board_->redraw = nullptr, board_->stop.request_stop();
}

std::optional<Skip> SkipButton::Here() const {
    constexpr double kLeft = 1.0;
    const double at = media_.Position();
    const std::lock_guard<std::mutex> lock(board_->mutex);
    const auto here = std::ranges::find_if(board_->skips, [&](const Skip& skip) { return at >= skip.from && at < skip.to - kLeft; });
    return here != board_->skips.end() ? std::optional(*here) : std::nullopt;
}

void SkipButton::Press() {
    if (const std::optional<Skip> here = Here()) media_.Seek(here->to);
}

bool SkipButton::Update(const Stage& stage, bool controls, double bottom, std::vector<Render::Layer*>& order, std::string* error) {
    const std::optional<Skip> here = Here();
    if (here != in_) in_ = here, since_ = stage.now;
    shown_ = here && (controls || stage.now - since_ < kAlone);
    if (here && here->words != model_->words) {
        model_->words = here->words;
        if (model_->changed) model_->changed();
    }
    return card_->Update(stage, shown_, bottom, order, error);
}

bool SkipButton::Key(Runtime::Key key, Runtime::KeyPhase phase) {
    if (key != Runtime::Key::Return || !shown_ || !Here()) return false;
    if (phase == Runtime::KeyPhase::Down) Press();
    return true;
}

} // namespace Lumen
