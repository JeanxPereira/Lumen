#include "Photon/AddOnsPane.h"

#include "Photon/Torrents.h"
#include "Photon/Version.h"

#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Platform/Clipboard.h>
#include <Glassier/Platform/OpenAddress.h>
#include <GlassierApp/App.h>

#include <cstddef>
#include <functional>
#include <limits>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace Lumen::Photon {

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::Element;

namespace {

constexpr const char* kDot = " \xC2\xB7 ";
constexpr double kTitle = 13.0, kNote = 11.0;   // the rows' two lines, in points
constexpr std::size_t kNoteLines = 3;

// A title and its notes, a paragraph for each line of `note`.
Element Lines(const std::string& title, const std::string& note, Appearance appearance, std::size_t limit = kNoteLines) {
    std::vector<Element> lines;
    lines.push_back(TextLine(title, kTitle, HierarchicalColor(HierarchicalLevel::Primary, appearance)));
    for (const auto part : std::views::split(note, '\n')) {
        ControlOverlay small;
        small.text = std::string(part.begin(), part.end()), small.pointSize = kNote, small.color = HierarchicalColor(HierarchicalLevel::Secondary, appearance);
        if (!small.text.empty()) lines.push_back(TextBlock(std::move(small), {.limit = limit}));
    }
    return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 2.0}, std::move(lines));
}

// A row: its lines, and its controls at the end.
FormRowSpec RowOf(Element lines, std::vector<Element> controls) {
    std::vector<Element> all;
    Runtime::FlexFrameOptions rest;
    rest.maxWidth = std::numeric_limits<double>::infinity(), rest.alignment = {Runtime::HorizontalAlignment::Leading, Runtime::VerticalAlignment::Center};
    all.push_back(std::move(lines).Frame(rest));
    for (Element& control : controls) all.push_back(std::move(control).FixedSize(true, true));
    return FormCellRow(Runtime::HStack({Runtime::VerticalAlignment::Center, 8.0}, std::move(all)));
}

std::string NoteOf(const Row& row) {
    const std::string server = ServerOf(row.kept.addon.address), offers = Offers(row.kept.addon.manifest);
    const std::string what = offers.empty() ? server : offers + kDot + server;
    if (!row.kept.on) return row.kept.BuiltIn() && row.kept.addon.json.empty() ? row.kept.addon.manifest.description + kDot + server : what;
    switch (row.health) {
    case Health::Asking: return what + kDot + "Asking\xE2\x80\xA6";
    case Health::Slow: return what + kDot + "Slow to answer";
    case Health::Failing: return what + "\n" + row.trouble;
    case Health::Good:
    case Health::Unasked: break;
    }
    return what;
}

void Browse(const Addon& addon) {
    std::string error;
    if (!Platform::OpenAddress(ConfigureAddress(addon.address), &error)) App::ReportFailure("Lumen", error);
}

MenuItem Item(std::string title, bool enabled, std::function<void()> action) {
    MenuItem item;
    item.title = std::move(title), item.enabled = enabled, item.action = std::move(action);
    return item;
}

FormRowSpec KeptRow(AddOns* addOns, const Row& row, bool first, bool last, Appearance appearance) {
    const std::string& address = row.kept.addon.address;
    std::vector<MenuItem> items {Item("Move Up", !first, [addOns, address] { addOns->Move(address, -1); }), Item("Move Down", !last, [addOns, address] { addOns->Move(address, 1); })};
    if (row.kept.addon.manifest.configurable) items.push_back(Item("Open Its Settings\xE2\x80\xA6", true, [addon = row.kept.addon] { Browse(addon); }));
    if (!row.kept.BuiltIn()) items.push_back(MenuItem::Separator()), items.push_back(Item("Remove", true, [addOns, address] { addOns->Remove(address); }));
    std::vector<Element> controls;
    controls.push_back(MenuButton("Options", std::move(items)));
    controls.push_back(Switch(row.kept.on, [addOns, address](bool on) { addOns->Turn(address, on); }));
    return RowOf(Lines(row.kept.addon.manifest.name, NoteOf(row), appearance), std::move(controls));
}

std::string Cautions(const Manifest& manifest) {
    std::string cautions;
    if (manifest.adult) cautions += "\nIt has adult content.";
    if (manifest.p2p) cautions += PlaysTorrents() ? "\nIt gives torrents: those who share one see your IP address." : "\nIt gives torrents, which are off (below).";
    return cautions;
}

FormSectionSpec AddSection(AddOns* addOns, Appearance appearance) {
    const Offer offer = addOns->Offered();
    const Manifest& manifest = offer.addon.manifest;
    const auto paste = [addOns] { addOns->Look(Platform::ClipboardText()); };
    const auto dismiss = [addOns] { addOns->Dismiss(); };
    std::string title = "Add by address", note = "Copy the address of an add-on (it ends in manifest.json), then paste it here.";
    std::vector<Element> controls;
    switch (offer.state) {
    case Offer::State::None: controls.push_back(PushButton("Paste Address", paste)); break;
    case Offer::State::Asking:
        title = "Asking the add-on\xE2\x80\xA6", note.clear();
        controls.push_back(PushButton("Cancel", dismiss));
        break;
    case Offer::State::Failed:
        title = "It was not added", note = offer.trouble;
        controls.push_back(PushButton("Cancel", dismiss)), controls.push_back(PushButton("Paste Address", paste));
        break;
    case Offer::State::NeedsSettings:
        title = manifest.name, note = "It has to be set up first, on its page. Then copy the address it gives and paste it here.";
        controls.push_back(PushButton("Open Page", [addon = offer.addon] { Browse(addon); })), controls.push_back(PushButton("Paste Address", paste));
        break;
    case Offer::State::Ready:
        title = manifest.name, note = Offers(manifest) + kDot + ServerOf(offer.addon.address) + (manifest.description.empty() ? "" : "\n" + manifest.description);
        controls.push_back(PushButton("Cancel", dismiss)), controls.push_back(PushButton("Add", [addOns] { addOns->Accept(); }, true));
        break;
    }
    std::vector<FormRowSpec> rows;
    rows.push_back(RowOf(Lines(title, note, appearance), std::move(controls)));
    if (const std::string cautions = offer.state == Offer::State::Ready ? Cautions(manifest) : std::string(); !cautions.empty())
        rows.push_back(RowOf(Lines("Before you add it", cautions.substr(1), appearance), {}));
    return FormSection("Add", std::move(rows));
}

FormSectionSpec TorrentsSection(const std::function<void()>& changed, Appearance appearance) {
    const auto told = [changed] {
        if (changed) changed();
    };
    std::vector<FormRowSpec> rows;
    std::vector<Element> turn;
    turn.push_back(Switch(PlaysTorrents(), [told](bool on) { ChooseTorrents(on), told(); }));
    rows.push_back(RowOf(Lines("Play torrents", "A torrent comes from the others who share it. While one plays, they see your IP address, and what you have of it is sent to them. Play what you have the right to.", appearance, 0), std::move(turn)));
    if (const std::uint64_t kept = TorrentsKept(); kept > 0) {
        std::vector<Element> clear;
        clear.push_back(PushButton("Clear", [told] { ForgetTorrents(), told(); }));
        rows.push_back(RowOf(Lines("Kept on this computer", SizeText(kept) + kDot + "The oldest go by themselves.", appearance), std::move(clear)));
    }
    return FormSection("Torrents", std::move(rows));
}

} // namespace

Element AddOnsPane::body() {
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    addOns->Check();
    const std::vector<Row> rows = addOns->Rows();
    std::vector<FormRowSpec> kept;
    for (std::size_t i = 0; i < rows.size(); ++i) kept.push_back(KeptRow(addOns, rows[i], i == 0, i + 1 == rows.size(), appearance));
    std::vector<FormSectionSpec> sections;
    sections.push_back(FormSection("Add-ons", std::move(kept)));
    sections.push_back(AddSection(addOns, appearance));
    sections.push_back(TorrentsSection(changed, appearance));
    std::vector<FormRowSpec> about;
    about.push_back(RowOf(Lines("What an add-on learns", "An add-on is a server on the internet and runs nothing in Lumen. While it is on, it sees your IP address and what you open and search with it.", appearance, 0), {}));
    sections.push_back(FormSection(std::nullopt, std::move(about)));
    return GroupedFormView(std::move(sections));
}

} // namespace Lumen::Photon
