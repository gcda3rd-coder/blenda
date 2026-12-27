// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "HostUi.h"

#include <map>

namespace blenda::desktop {

using namespace params;

const juce::PluginDescription* pluginFromDrag(BlendaProcessor& p, const juce::var& v, juce::PluginDescription& out) {
    const auto s = v.toString();
    if (!s.startsWith("blenda-plugin:")) return nullptr;
    const auto id = s.fromFirstOccurrenceOf(":", false, false);
    for (const auto& d : p.pluginHost().instruments())
        if (PluginHost::idOf(d) == id) { out = d; return &out; }
    return nullptr;
}

bool loadIntoSlot(BlendaProcessor& p, int layer, const juce::PluginDescription& d) {
    juce::String error;
    if (!p.pluginHost().load(layer, d, error)) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Couldn't open " + d.name, error);
        return false;
    }
    p.synth().params().setLayer(layer, On, 1.f);
    if (p.onPresetChanged) p.onPresetChanged();
    return true;
}

// ================================================================ plugin windows
namespace {
class PluginWindow final : public juce::DocumentWindow {
public:
    PluginWindow(const juce::String& title, juce::AudioProcessorEditor* ed, std::function<void()> onClose)
        : juce::DocumentWindow(title, theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
          onClose_(std::move(onClose)) {
        setUsingNativeTitleBar(true);
        setContentOwned(ed, true);
        setResizable(ed->isResizable(), false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override { if (onClose_) juce::MessageManager::callAsync(onClose_); }
private:
    std::function<void()> onClose_;
};
} // namespace

void PluginWindows::open(int layer) {
    auto* h = proc_.pluginHost().hosted(layer);
    if (!h || !h->plugin().hasEditor()) return;
    if (auto& w = windows_[size_t(layer)]) { w->setVisible(true); w->toFront(true); return; }
    auto* ed = h->plugin().createEditorIfNeeded();
    if (!ed) return;
    windows_[size_t(layer)] = std::make_unique<PluginWindow>("Slot " + juce::String(layer + 1) + ": " + h->description().name, ed,
                                                             [this, layer] { close(layer); });
}

// ================================================================ PLUGINS (the browser)
static juce::Colour makerColour(const juce::String& maker) {
    const auto h = (uint32_t) maker.toLowerCase().hashCode();
    return juce::Colour::fromHSV(float(h % 360) / 360.f, 0.55f, 0.85f, 1.f);
}

PluginBrowserPage::PluginBrowserPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    search_.setTextToShowWhenEmpty("Search your instruments", theme::textDim);
    search_.onTextChange = [this] { rebuild(); };
    search_.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0c0e12));
    search_.setColour(juce::TextEditor::outlineColourId, theme::line);
    addAndMakeVisible(search_);
    show_.addItem("All instruments", 1);
    show_.addItem("Favourites", 2);
    show_.addItem("Recently used", 3);
    show_.setSelectedId(1, juce::dontSendNotification);
    show_.onChange = [this] { rebuild(); };
    addAndMakeVisible(show_);
    scan_.onClick = [this] {
        juce::Component::SafePointer<PluginBrowserPage> safe(this);
        proc_.pluginHost().startScan([safe] { if (safe) safe->rebuild(); });
        startTimerHz(4);
        rebuild();
    };
    addFolder_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>("A folder with your VST3 plugins", juce::File(), "");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this](const juce::FileChooser& fc) {
                                  if (fc.getResult().isDirectory()) proc_.pluginHost().addFolder(fc.getResult());
                                  rebuild();
                              });
    };
   #if JUCE_IOS
    addFolder_.setVisible(false);   // AUv3 instruments are found by iPadOS itself
   #else
    addAndMakeVisible(addFolder_);
   #endif
    addAndMakeVisible(scan_);
    status_.setColour(juce::Label::textColourId, theme::textDim);
    status_.setFont(theme::font(11.5f));
    addAndMakeVisible(status_);
    view_.setViewedComponent(&tiles_, false);
    view_.setScrollBarsShown(true, false);
    addAndMakeVisible(view_);
    rebuild();
}

PluginBrowserPage::~PluginBrowserPage() { stopTimer(); }

void PluginBrowserPage::timerCallback() {
    status_.setText(proc_.pluginHost().scanStatus(), juce::dontSendNotification);
    if (!proc_.pluginHost().scanning()) { stopTimer(); rebuild(); }
}

void PluginBrowserPage::rebuild() {
    auto& host = proc_.pluginHost();
    const auto q = search_.getText().trim();
    auto match = [&](const juce::PluginDescription& d) {
        return q.isEmpty() || d.name.containsIgnoreCase(q) || d.manufacturerName.containsIgnoreCase(q) || d.category.containsIgnoreCase(q);
    };
    items_.clear();
    auto section = [&](const juce::String& title, const juce::Array<juce::PluginDescription>& list) {
        bool any = false;
        for (const auto& d : list)
            if (match(d)) {
                if (!any) { items_.push_back({ true, title, {}, {} }); any = true; }
                items_.push_back({ false, {}, d, {} });
            }
    };
    const auto all = host.instruments();
    juce::Array<juce::PluginDescription> fav;
    for (const auto& d : all) if (host.isFavourite(d)) fav.add(d);
    const int show = show_.getSelectedId();
    if (show == 1 || show == 2) section("Favourites", fav);
    if (show == 1 || show == 3) section("Recently used", host.recentInstruments());
    if (show == 1) {
        std::map<juce::String, juce::Array<juce::PluginDescription>> byMaker;
        for (const auto& d : all) byMaker[d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String("Other")].add(d);
        for (auto& [maker, list] : byMaker) section(maker, list);
    }
    scan_.setEnabled(!host.scanning());
    if (!host.scanning())
        status_.setText(all.isEmpty()
                           #if JUCE_IOS
                            ? juce::String("Press SCAN FOR PLUGINS to find the AUv3 instruments installed on this iPad.")
                           #else
                            ? juce::String("Press SCAN FOR PLUGINS to find your VST3 instruments (scan again after installing new ones).")
                           #endif
                            : juce::String(all.size()) + " instruments. Click one to put it in slot " + juce::String(st_.layer + 1)
                                  + ", or drag it onto any slot. Right-click for favourites.",
                        juce::dontSendNotification);
    layoutTiles();
    tiles_.repaint();
}

void PluginBrowserPage::layoutTiles() {
    const int w = juce::jmax(200, view_.getWidth() - 10);
    const int tw = 168, th = 74, gap = 8;
    const int cols = juce::jmax(1, (w + gap) / (tw + gap));
    int x = 0, y = 0, col = 0;
    for (auto& it : items_) {
        if (it.header) {
            if (col != 0) { y += th + gap; col = 0; }
            it.box = { 0, y, w, 26 };
            y += 30;
            continue;
        }
        x = col * (tw + gap);
        it.box = { x, y, tw, th };
        if (++col >= cols) { col = 0; y += th + gap; }
    }
    if (col != 0) y += th + gap;
    tiles_.setSize(w, juce::jmax(y + 10, view_.getHeight()));
}

void PluginBrowserPage::resized() {
    auto r = getLocalBounds().reduced(12, 10);
    auto bar = r.removeFromTop(30);
    scan_.setBounds(bar.removeFromRight(150).reduced(2));
    if (addFolder_.isVisible()) addFolder_.setBounds(bar.removeFromRight(120).reduced(2));
    bar.removeFromRight(8);
    show_.setBounds(bar.removeFromRight(150).reduced(2));
    bar.removeFromRight(8);
    search_.setBounds(bar.reduced(0, 2));
    r.removeFromTop(4);
    status_.setBounds(r.removeFromBottom(20));
    r.removeFromTop(4);
    view_.setBounds(r);
    layoutTiles();
}

void PluginBrowserPage::paint(juce::Graphics&) {}

int PluginBrowserPage::Tiles::tileAt(juce::Point<int> p) const {
    for (int i = 0; i < (int) owner.items_.size(); ++i)
        if (!owner.items_[size_t(i)].header && owner.items_[size_t(i)].box.contains(p)) return i;
    return -1;
}

void PluginBrowserPage::Tiles::paint(juce::Graphics& g) {
    auto& host = owner.proc_.pluginHost();
    if (owner.items_.empty()) {
        g.setColour(theme::textDim);
        g.setFont(theme::font(14.f));
        g.drawFittedText(host.instruments().isEmpty() ? "No instruments yet. Press SCAN FOR PLUGINS." : "Nothing matches.",
                         getLocalBounds().withHeight(80), juce::Justification::centred, 2);
        return;
    }
    // which slots each plugin is in, to mark its tile
    juce::StringArray inSlot[4];
    for (int l = 0; l < 4; ++l) if (auto* h = host.hosted(l)) inSlot[l].add(PluginHost::idOf(h->description()));
    for (int i = 0; i < (int) owner.items_.size(); ++i) {
        const auto& it = owner.items_[size_t(i)];
        if (it.header) {
            g.setColour(theme::textDim);
            g.setFont(theme::font(11.5f, true));
            g.drawText(it.title.toUpperCase(), it.box.withTrimmedLeft(2), juce::Justification::centredLeft);
            g.setColour(theme::line);
            g.drawHorizontalLine(it.box.getBottom() - 4, 0.f, float(getWidth()));
            continue;
        }
        auto b = it.box.toFloat();
        const auto c = makerColour(it.d.manufacturerName);
        theme::drawPanel(g, b, i == hover ? theme::panelHi.brighter(0.08f) : theme::panelHi, 8.f);
        // the badge: the plugin's first letter on its maker's colour
        auto badge = juce::Rectangle<float>(b.getX() + 10, b.getY() + 12, 40, 40);
        g.setGradientFill(juce::ColourGradient(c.brighter(0.2f), badge.getX(), badge.getY(), c.darker(0.4f), badge.getRight(), badge.getBottom(), false));
        g.fillRoundedRectangle(badge, 9.f);
        g.setColour(juce::Colours::white);
        g.setFont(theme::font(20.f, true));
        g.drawText(it.d.name.substring(0, 1).toUpperCase(), badge, juce::Justification::centred);
        g.setColour(theme::text);
        g.setFont(theme::font(13.f, true));
        g.drawFittedText(it.d.name, juce::Rectangle<int>((int) b.getX() + 58, (int) b.getY() + 10, (int) b.getWidth() - 66, 34),
                         juce::Justification::topLeft, 2, 0.9f);
        g.setColour(theme::textDim);
        g.setFont(theme::font(10.5f));
        g.drawText(it.d.manufacturerName + (it.d.pluginFormatName.isNotEmpty() ? "  " + it.d.pluginFormatName : juce::String()),
                   juce::Rectangle<int>((int) b.getX() + 58, (int) b.getBottom() - 22, (int) b.getWidth() - 66, 14), juce::Justification::centredLeft, true);
        if (host.isFavourite(it.d)) {
            g.setColour(theme::accent);
            juce::Path star;
            star.addStar({ b.getRight() - 14, b.getY() + 14 }, 5, 3.f, 7.f);
            g.fillPath(star);
        }
        const auto id = PluginHost::idOf(it.d);
        for (int l = 0; l < 4; ++l)   // in a slot: that slot's colour along the bottom
            if (inSlot[l].contains(id)) {
                g.setColour(theme::layerColour(l));
                g.fillRoundedRectangle(b.getX() + 10 + l * 16.f, b.getBottom() - 6, 12, 3, 1.5f);
            }
    }
}

void PluginBrowserPage::Tiles::mouseMove(const juce::MouseEvent& e) {
    const int t = tileAt(e.getPosition());
    if (t != hover) { hover = t; repaint(); }
}

void PluginBrowserPage::Tiles::mouseDown(const juce::MouseEvent& e) {
    pressed = tileAt(e.getPosition());
    dragged = false;
    if (pressed >= 0 && e.mods.isPopupMenu()) { owner.tileMenu(pressed); pressed = -1; }
}

void PluginBrowserPage::Tiles::mouseDrag(const juce::MouseEvent& e) {
    if (pressed < 0 || dragged || e.getDistanceFromDragStart() < 6) return;
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor(this)) {
        dragged = true;
        c->startDragging(pluginDragDescription(owner.items_[size_t(pressed)].d), this);
    }
}

void PluginBrowserPage::Tiles::mouseUp(const juce::MouseEvent& e) {
    if (pressed < 0 || dragged) { pressed = -1; return; }
    const int i = pressed;
    pressed = -1;
    if (e.source.isTouch() && e.getLengthOfMousePress() > 450) { owner.tileMenu(i); return; }   // hold on a touch screen
    if (tileAt(e.getPosition()) != i) return;
    loadIntoSlot(owner.proc_, owner.st_.layer, owner.items_[size_t(i)].d);
    owner.rebuild();
}

void PluginBrowserPage::tileMenu(int index) {
    const auto d = items_[size_t(index)].d;
    auto& host = proc_.pluginHost();
    juce::PopupMenu m;
    m.addSectionHeader(d.name);
    for (int l = 0; l < 4; ++l) m.addItem(l + 1, "Load into slot " + juce::String(l + 1));
    m.addSeparator();
    m.addItem(10, host.isFavourite(d) ? "Remove from favourites" : "Add to favourites");
    m.showMenuAsync({}, [this, d](int r) {
        if (r >= 1 && r <= 4) { loadIntoSlot(proc_, r - 1, d); st_.selectLayer(r - 1); }
        if (r == 10) proc_.pluginHost().setFavourite(d, !proc_.pluginHost().isFavourite(d));
        rebuild();
    });
}

// ================================================================ BLEND
BlendPage::BlendPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    on_.bind(p.globalParam(BlendOn));
    glide_.bind(p.globalParam(BlendGlide));
    addAndMakeVisible(on_);
    addAndMakeVisible(glide_);
}

void BlendPage::resized() {
    auto r = getLocalBounds().reduced(16);
    auto side = r.removeFromRight(150);
    on_.setBounds(side.removeFromTop(34));
    side.removeFromTop(12);
    glide_.setBounds(side.removeFromTop(90));
    const float s = (float) juce::jmin(r.getWidth(), r.getHeight()) - 20;
    square_ = juce::Rectangle<float>(s, s).withCentre(r.toFloat().getCentre());
}

void BlendPage::paint(juce::Graphics& g) {
    const auto& ps = proc_.synth().params();
    const bool on = ps.global(BlendOn) > 0.5f;
    theme::drawPanel(g, square_, juce::Colour(0xff0c0e12), 12.f);
    // the four corners: each slot's colour, glowing with its share
    const juce::Point<float> corners[4] = { square_.getTopLeft(), square_.getTopRight(), square_.getBottomLeft(), square_.getBottomRight() };
    for (int l = 0; l < 4; ++l) {
        const auto c = theme::layerColour(l);
        const float share = proc_.blendShare(l);
        g.setGradientFill(juce::ColourGradient(c.withAlpha(0.15f + 0.45f * share * (on ? 1.f : 0.3f)), corners[l],
                                               c.withAlpha(0.f), square_.getCentre(), true));
        g.fillRoundedRectangle(square_, 12.f);
        auto label = juce::Rectangle<float>(150, 40).withCentre(corners[l])
                         .translated(l % 2 ? -80.f : 80.f, l < 2 ? 26.f : -26.f);
        g.setColour(c);
        g.setFont(theme::font(13.f, true));
        g.drawText(juce::String(l + 1) + "  " + proc_.layerName(l), label.removeFromTop(20), l % 2 ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
        g.setColour(theme::textDim);
        g.setFont(theme::font(11.f));
        g.drawText(juce::String(juce::roundToInt(share * share * 100)) + "%", label, l % 2 ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
    // grid and the puck
    g.setColour(theme::line);
    for (int k = 1; k < 4; ++k) {
        g.drawVerticalLine((int) (square_.getX() + square_.getWidth() * k / 4), square_.getY(), square_.getBottom());
        g.drawHorizontalLine((int) (square_.getY() + square_.getHeight() * k / 4), square_.getX(), square_.getRight());
    }
    const juce::Point<float> puck (square_.getX() + square_.getWidth() * ps.global(BlendX) * 0.01f,
                                   square_.getY() + square_.getHeight() * ps.global(BlendY) * 0.01f);
    g.setColour((on ? theme::accent : theme::textDim).withAlpha(0.3f));
    g.fillEllipse(juce::Rectangle<float>(38, 38).withCentre(puck));
    g.setColour(on ? theme::accent : theme::textDim);
    g.fillEllipse(juce::Rectangle<float>(18, 18).withCentre(puck));
    g.setColour(theme::textDim);
    g.setFont(theme::font(12.f));
    g.drawFittedText(on ? "Drag the dot to blend your four slots. Automate Blend X / Y from your DAW or map them to knobs."
                        : "Turn BLEND ON, then drag the dot: each slot gets more of the mix the closer the dot is to its corner.",
                     getLocalBounds().reduced(16).removeFromBottom(36), juce::Justification::centredLeft, 2);
}

void BlendPage::moveTo(juce::Point<float> p) {
    auto& ps = proc_.synth().params();
    const float x = juce::jlimit(0.f, 1.f, (p.x - square_.getX()) / square_.getWidth());
    const float y = juce::jlimit(0.f, 1.f, (p.y - square_.getY()) / square_.getHeight());
    if (auto* px = proc_.globalParam(BlendX)) px->setValueNotifyingHost(px->convertTo0to1(x * 100));
    if (auto* py = proc_.globalParam(BlendY)) py->setValueNotifyingHost(py->convertTo0to1(y * 100));
    if (ps.global(BlendOn) < 0.5f) if (auto* po = proc_.globalParam(BlendOn)) po->setValueNotifyingHost(1.f);
    repaint();
}

void BlendPage::mouseDown(const juce::MouseEvent& e) { if (square_.expanded(10).contains(e.position)) moveTo(e.position); }
void BlendPage::mouseDrag(const juce::MouseEvent& e) { moveTo(e.position); }

BlendBar::BlendBar(BlendaProcessor& p) : proc_(p) {
    on_.bind(p.globalParam(BlendOn));
    x_.bind(p.globalParam(BlendX));
    y_.bind(p.globalParam(BlendY));
    glide_.bind(p.globalParam(BlendGlide));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &on_, &x_, &y_, &glide_ }) addAndMakeVisible(c);
}

void BlendBar::resized() {
    auto r = getLocalBounds().reduced(14, 8);
    r.removeFromLeft(80);
    on_.setBounds(r.removeFromLeft(80).withSizeKeepingCentre(76, 30));
    r.removeFromLeft(16);
    for (auto* k : { &x_, &y_, &glide_ }) k->setBounds(r.removeFromLeft(96));
}

void BlendBar::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.drawHorizontalLine(0, 0.f, float(getWidth()));
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.f, true));
    g.drawFittedText("BLEND", getLocalBounds().reduced(14, 8).removeFromLeft(70), juce::Justification::centredLeft, 2);
    // each slot's share right now
    auto meters = getLocalBounds().reduced(14, 14).removeFromRight(juce::jmin(420, getWidth() / 2));
    const int w = meters.getWidth() / 4;
    for (int l = 0; l < 4; ++l) {
        auto m = meters.removeFromLeft(w).reduced(6, 0);
        const auto c = theme::layerColour(l);
        g.setColour(theme::text.withAlpha(0.8f));
        g.setFont(theme::font(11.f, true));
        g.drawText(juce::String(l + 1) + "  " + proc_.layerName(l), m.removeFromTop(18), juce::Justification::centredLeft, true);
        auto bar = m.removeFromTop(8).toFloat();
        g.setColour(theme::line);
        g.fillRoundedRectangle(bar, 3.f);
        const float share = (proc_.pluginHost().hosted(l) || proc_.slotHasSound(l)) ? proc_.blendShare(l) : 0.f;
        g.setColour(c);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * share * share), 3.f);
    }
}

// ================================================================ patches
void savePatchDialog(BlendaProcessor& proc, juce::Component* parent) {
    auto* w = new juce::AlertWindow("Save patch", "Saves all four slots - the plugins and their settings - with Blenda's mix, blend, "
                                    "effects and sequencer. Patches are kept in Documents/Blenda/Patches.",
                                    juce::MessageBoxIconType::NoIcon, parent);
    w->addTextEditor("name", proc.presetName() == "New patch" ? juce::String() : proc.presetName(), "Name");
    w->addTextEditor("folder", proc.presetCategory(), "Folder (optional, e.g. Pads, Keys)");
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([&proc, w](int r) {
        if (r != 1) return;
        const auto name = w->getTextEditorContents("name").trim();
        if (name.isEmpty()) return;
        if (!proc.savePatch(name, w->getTextEditorContents("folder")).existsAsFile())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save patch", "The patch could not be saved.");
    }), true);
}

PatchBrowser::PatchBrowser(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) {
    search_.setTextToShowWhenEmpty("Search patches", theme::textDim);
    search_.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0c0e12));
    search_.setColour(juce::TextEditor::outlineColourId, theme::line);
    search_.onTextChange = [this] { rebuild(); };
    addAndMakeVisible(search_);
    list_.setRowHeight(30);
    list_.setColour(juce::ListBox::backgroundColourId, theme::panel);
    addAndMakeVisible(list_);
    save_.onClick = [this] { savePatchDialog(proc_, this); };
    newPatch_.onClick = [this] { proc_.newPatch(); };
    newPatch_.setTooltip("Start again with four empty slots");
    addAndMakeVisible(save_);
    addAndMakeVisible(newPatch_);
    rebuild();
}

void PatchBrowser::refresh() { proc_.rescanPatches(); rebuild(); }

void PatchBrowser::rebuild() {
    rows_.clear();
    const auto q = search_.getText().trim();
    juce::String group = "-";
    for (const auto& f : proc_.patches()) {
        if (q.isNotEmpty() && !f.getFileNameWithoutExtension().containsIgnoreCase(q)) continue;
        const auto g = f.getParentDirectory() == BlendaProcessor::patchFolder() ? juce::String("My patches") : f.getParentDirectory().getFileName();
        if (g != group) { rows_.push_back({ true, g, {} }); group = g; }
        rows_.push_back({ false, f.getFileNameWithoutExtension(), f });
    }
    list_.updateContent();
    list_.repaint();
}

void PatchBrowser::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool) {
    if (row < 0 || row >= (int) rows_.size()) return;
    const auto& r = rows_[size_t(row)];
    if (r.header) {
        g.setColour(theme::textDim);
        g.setFont(theme::font(10.5f, true));
        g.drawText(r.text.toUpperCase(), 8, 0, w - 12, h, juce::Justification::bottomLeft);
        return;
    }
    const bool cur = r.text == proc_.presetName();
    g.setColour(cur ? theme::accent.withAlpha(0.22f) : (row % 2 ? theme::panel : theme::panelHi));
    g.fillRect(0, 0, w, h - 1);
    g.setColour(cur ? theme::accent : theme::text);
    g.setFont(theme::font(13.f, cur));
    g.drawText(r.text, 12, 0, w - 16, h, juce::Justification::centredLeft, true);
}

void PatchBrowser::listBoxItemClicked(int row, const juce::MouseEvent&) {
    if (row < 0 || row >= (int) rows_.size() || rows_[size_t(row)].header) return;
    proc_.loadPatch(rows_[size_t(row)].file);
    list_.repaint();
}

void PatchBrowser::resized() {
    auto r = getLocalBounds().reduced(8, 6);
    r.removeFromTop(20);
    search_.setBounds(r.removeFromTop(28));
    r.removeFromTop(6);
    auto bottom = r.removeFromBottom(34);
    newPatch_.setBounds(bottom.removeFromRight(70).reduced(2, 3));
    save_.setBounds(bottom.reduced(2, 3));
    r.removeFromBottom(4);
    list_.setBounds(r);
}

void PatchBrowser::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.drawVerticalLine(0, 0.f, float(getHeight()));
    theme::drawHeader(g, getLocalBounds().reduced(12, 4).removeFromTop(18), "Patches");
    if (rows_.empty()) {
        g.setColour(theme::textDim);
        g.setFont(theme::font(12.f));
        g.drawFittedText("Your saved patches show up here. Load plugins into the slots, blend them, then SAVE PATCH.",
                         getLocalBounds().reduced(16, 80).removeFromTop(80), juce::Justification::centredTop, 4);
    }
}

} // namespace blenda::desktop
