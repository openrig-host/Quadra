#include "QuadraMultiSoundsTab.h"

#include "BoutiqueLookAndFeel.h"
#include "QuadraPluginProcessor.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;

// Engine badge table: i18n key, English fallback, studio tint. Kept to the
// slate/amber/green/blue studio family (no stock JUCE cyan, no purple).
struct BadgeInfo {
  const char *key;
  const char *en;
  juce::uint32 tint;
};

const BadgeInfo &badgeFor(const QuadraSoundEntry &e) {
  static const BadgeInfo kMulti{"quadra:sounds.badge.multi", "MULTI",
                                0xffd99b38};
  static const BadgeInfo kTape{"quadra:sounds.badge.tape", "TAPE",
                               0xff6fb3e0};
  static const BadgeInfo kB3{"quadra:sounds.badge.b3", "B3", 0xffe0913b};
  static const BadgeInfo kEp{"quadra:sounds.badge.ep", "EP", 0xff7bc47f};
  static const BadgeInfo kFm{"quadra:sounds.badge.fm", "FM", 0xffc9b27b};
  static const BadgeInfo kVa{"quadra:sounds.badge.va", "VA", 0xffe08a8a};
  if (e.isMulti)
    return kMulti;
  switch (e.engine) {
  case EngineType::SoundFont:
    return kTape;
  case EngineType::B3Organ:
    return kB3;
  case EngineType::EpPiano:
    return kEp;
  case EngineType::FmSynth:
    return kFm;
  case EngineType::VaSynth:
    return kVa;
  default:
    return kMulti;
  }
}

// Category pill keys, aligned with QuadraSoundCatalog::categories().
const char *kCatKeys[9] = {
    "quadra:sounds.multis",   "quadra:sounds.cat.piano",
    "quadra:sounds.cat.organs", "quadra:sounds.cat.epiano",
    "quadra:sounds.cat.synths", "quadra:sounds.cat.strings",
    "quadra:sounds.cat.brass",  "quadra:sounds.cat.bass",
    "quadra:sounds.cat.leadsfx",
};
const char *kCatEn[9] = {"Multis",         "Piano & Keys",  "Organs",
                         "Electric Piano", "Synths & Pads", "Strings & Orch",
                         "Brass & Winds",  "Bass",          "Leads & FX"};

// Engine pill table: i18n key, English fallback, filter value
// (-1 All, 0 Multis, 1..5 EngineType).
struct EnginePill {
  const char *key;
  const char *en;
  int filter;
};
const EnginePill kEnginePills[7] = {
    {"quadra:sounds.all", "All", -1},
    {"quadra:sounds.multis", "Multis", 0},
    {"quadra:engine.sampler", "Tapedeck", 1},
    {"quadra:engine.b3", "B3 Organ", 2},
    {"quadra:engine.ep", "E-Piano", 3},
    {"quadra:engine.fm", "Poloshirt FM", 4},
    {"quadra:engine.va", "Hairspray VA", 5},
};

void stylePill(juce::TextButton &b) {
  b.setClickingTogglesState(true);
  b.setColour(juce::TextButton::buttonColourId, juce::Colour(kCard));
  b.setColour(juce::TextButton::buttonOnColourId, juce::Colour(kAccent));
  b.setColour(juce::TextButton::textColourOffId, juce::Colour(kMutedText));
  b.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff14171c));
}

} // namespace

// ---------------------------------------------------------------------------
// List model: paints one sound row (badge, name, category + provenance,
// Load pill) and forwards row clicks to the tab.
// ---------------------------------------------------------------------------
class QuadraMultiSoundsTab::SoundListModel : public juce::ListBoxModel {
public:
  explicit SoundListModel(QuadraMultiSoundsTab &owner) : tab(owner) {}

  int getNumRows() override { return tab.filtered.size(); }

  void paintListBoxItem(int row, juce::Graphics &g, int width, int height,
                        bool rowIsSelected) override {
    if (row < 0 || row >= tab.filtered.size())
      return;
    const auto &e = tab.entries[(size_t)tab.filtered.getUnchecked(row)];

    if (rowIsSelected) {
      g.setColour(juce::Colour(kCardSelected));
      g.fillRect(0, 0, width, height);
      g.setColour(juce::Colour(kAccent));
      g.fillRect(0, 0, 2, height);
    } else if (row % 2 == 1) {
      g.setColour(juce::Colour(kCard).withAlpha(0.45f));
      g.fillRect(0, 0, width, height);
    }

    const auto &badge = badgeFor(e);
    const juce::String badgeText = TR_ID(badge.key, badge.en);

    // Engine badge pill.
    juce::Rectangle<int> badgeRect(8, (height - 18) / 2, 46, 18);
    g.setColour(juce::Colour(badge.tint).withAlpha(0.16f));
    g.fillRoundedRectangle(badgeRect.toFloat(), 4.0f);
    g.setColour(juce::Colour(badge.tint).withAlpha(0.45f));
    g.drawRoundedRectangle(badgeRect.toFloat().reduced(0.5f), 4.0f, 1.0f);
    g.setColour(juce::Colour(badge.tint));
    g.setFont(BoutiqueLookAndFeel::monoFont(10.0f, true));
    g.drawText(badgeText, badgeRect, juce::Justification::centred);

    // Load pill on the right (the whole row is clickable; this is the
    // visible affordance).
    juce::Rectangle<int> loadRect(width - 60, (height - 20) / 2, 52, 20);
    g.setColour(juce::Colour(kAccent)
                    .withAlpha(rowIsSelected ? 0.95f : 0.30f));
    g.fillRoundedRectangle(loadRect.toFloat(), 5.0f);
    g.setColour(rowIsSelected ? juce::Colour(0xff14171c)
                              : juce::Colour(kAccent));
    g.setFont(BoutiqueLookAndFeel::uiFont(11.0f, true));
    g.drawText(TR_ID("quadra:sounds.load", "Load"), loadRect,
               juce::Justification::centred);

    // Name (bold) + category / provenance (muted) stacked in the middle.
    auto textArea = juce::Rectangle<int>(badgeRect.getRight() + 10, 0,
                                         loadRect.getX() - badgeRect.getRight() - 18,
                                         height);
    g.setColour(juce::Colour(kText));
    g.setFont(BoutiqueLookAndFeel::uiFont(13.0f, true));
    g.drawText(e.name, textArea.removeFromTop(height / 2 + 2),
               juce::Justification::centredLeft);
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::uiFont(11.0f));
    g.drawText(e.category + "  ·  " + e.provenance, textArea,
               juce::Justification::centredLeft);
  }

  void listBoxItemClicked(int row, const juce::MouseEvent &) override {
    tab.loadRow(row);
  }

  void listBoxItemDoubleClicked(int row, const juce::MouseEvent &) override {
    tab.loadRow(row);
  }

private:
  QuadraMultiSoundsTab &tab;
};

// ListBox subclass: Enter loads the selected row (Up/Down stay native).
class QuadraMultiSoundsTab::SoundsListBox : public juce::ListBox {
public:
  SoundsListBox(QuadraMultiSoundsTab &owner, juce::ListBoxModel *model)
      : juce::ListBox("SoundsList", model), tab(owner) {
    setRowHeight(kRowHeight);
    setColour(juce::ListBox::backgroundColourId, juce::Colour(kBackdrop));
    setColour(juce::ListBox::outlineColourId,
              juce::Colour(kBorder).withAlpha(0.0f));
    setMultipleSelectionEnabled(false);
    setClickingTogglesRowSelection(true);
  }

  bool keyPressed(const juce::KeyPress &key) override {
    if (key == juce::KeyPress::returnKey) {
      tab.loadSelectedRow();
      return true;
    }
    return juce::ListBox::keyPressed(key);
  }

private:
  QuadraMultiSoundsTab &tab;
};

// ---------------------------------------------------------------------------
// Tab
// ---------------------------------------------------------------------------
QuadraMultiSoundsTab::QuadraMultiSoundsTab(QuadraPluginProcessor &p,
                                           std::function<void(int)> onEditSlotIn)
    : proc(p), onEditSlot(std::move(onEditSlotIn)) {
  entries = QuadraSoundCatalog::buildCatalog(proc);
  targetSlot = proc.getSelectedSlot();

  // Target strip: Edit Slot button (slot cards are custom-painted).
  editSlotButton.setButtonText(TR_ID("quadra:sounds.editSlot", "Edit Slot"));
  stylePill(editSlotButton);
  editSlotButton.setClickingTogglesState(false);
  editSlotButton.onClick = [this] {
    if (onEditSlot)
      onEditSlot(targetSlot);
  };
  addAndMakeVisible(editSlotButton);

  // Engine filter pills.
  for (int i = 0; i < 7; ++i) {
    auto &b = enginePills[i];
    b.setButtonText(TR_ID(kEnginePills[i].key, kEnginePills[i].en));
    stylePill(b);
    b.setRadioGroupId(7401);
    b.onClick = [this, i] {
      engineFilter = kEnginePills[i].filter;
      reapplyFilters();
    };
    addAndMakeVisible(b);
  }

  // Category filter pills (All + 9 normalized categories).
  for (int i = 0; i < 10; ++i) {
    auto &b = categoryPills[i];
    if (i == 0)
      b.setButtonText(TR_ID("quadra:sounds.all", "All"));
    else
      b.setButtonText(TR_ID(kCatKeys[i - 1], kCatEn[i - 1]));
    stylePill(b);
    b.setRadioGroupId(7402);
    b.onClick = [this, i] {
      categoryFilter = i - 1;
      reapplyFilters();
    };
    addAndMakeVisible(b);
  }

  // Search row.
  searchBox.setColour(juce::TextEditor::backgroundColourId,
                      juce::Colour(kCard));
  searchBox.setColour(juce::TextEditor::outlineColourId,
                      juce::Colour(kBorder));
  searchBox.setColour(juce::TextEditor::textColourId, juce::Colour(kText));
  searchBox.setColour(juce::TextEditor::highlightColourId,
                      juce::Colour(kAccent).withAlpha(0.35f));
  searchBox.setFont(BoutiqueLookAndFeel::uiFont(13.0f));
  searchBox.setTextToShowWhenEmpty(
      TR_ID("quadra:sounds.search", "Search sounds across all 5 engines..."),
      juce::Colour(kMutedText));
  searchBox.onTextChange = [this] { reapplyFilters(); };
  addAndMakeVisible(searchBox);

  countLabel.setFont(BoutiqueLookAndFeel::monoFont(11.0f));
  countLabel.setColour(juce::Label::textColourId, juce::Colour(kMutedText));
  countLabel.setJustificationType(juce::Justification::centredRight);
  addAndMakeVisible(countLabel);

  userOnlyToggle.setButtonText(TR_ID("quadra:sounds.userOnly", "User Only"));
  userOnlyToggle.setColour(juce::ToggleButton::textColourId,
                           juce::Colour(kMutedText));
  userOnlyToggle.setColour(juce::ToggleButton::tickColourId,
                           juce::Colour(kAccent));
  userOnlyToggle.onClick = [this] {
    userOnly = userOnlyToggle.getToggleState();
    reapplyFilters();
  };
  addAndMakeVisible(userOnlyToggle);

  clearButton.setButtonText(TR_ID("quadra:sounds.clear", "Clear"));
  stylePill(clearButton);
  clearButton.setClickingTogglesState(false);
  clearButton.onClick = [this] {
    searchBox.clear();
    reapplyFilters();
  };
  addAndMakeVisible(clearButton);

  emptyLabel.setText(TR_ID("quadra:sounds.empty", "No matching sounds"),
                     juce::dontSendNotification);
  emptyLabel.setFont(BoutiqueLookAndFeel::uiFont(14.0f));
  emptyLabel.setColour(juce::Label::textColourId, juce::Colour(kMutedText));
  emptyLabel.setJustificationType(juce::Justification::centred);
  addChildComponent(emptyLabel);

  listModel = std::make_unique<SoundListModel>(*this);
  listBox = std::make_unique<SoundsListBox>(*this, listModel.get());
  addAndMakeVisible(*listBox);

  reapplyFilters();
  startTimer(500);
}

QuadraMultiSoundsTab::~QuadraMultiSoundsTab() {
  stopTimer();
  if (listBox != nullptr)
    listBox->setModel(nullptr);
}

void QuadraMultiSoundsTab::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdrop));

  // Target slot strip.
  auto strip = getLocalBounds().removeFromTop(kStripHeight);
  g.setColour(juce::Colour(kBarBg));
  g.fillRect(strip);
  g.setColour(juce::Colour(kBorder));
  g.drawHorizontalLine(kStripHeight - 1, 0.0f, (float)getWidth());

  g.setColour(juce::Colour(kMutedText));
  g.setFont(BoutiqueLookAndFeel::condensedFont(11.0f));
  g.drawText(TR_ID("quadra:sounds.target", "LOAD INTO"),
             strip.getX() + 10, 0, 74, kStripHeight,
             juce::Justification::centredLeft);

  for (int s = 0; s < kNumSlots; ++s) {
    const auto b = slotCardBounds(s);
    const bool active = (s == targetSlot);
    const auto engine = proc.getSlotEngine(s);

    g.setColour(juce::Colour(active ? kCardSelected : kCard));
    g.fillRoundedRectangle(b.toFloat(), 6.0f);

    // 4 px colored accent rail on the left edge.
    g.setColour(juce::Colour(kSlotColours[s]));
    g.fillRect(b.getX() + 1, b.getY() + 7, 4, b.getHeight() - 14);

    g.setColour(juce::Colour(active ? kAccent : kBorder));
    g.drawRoundedRectangle(b.toFloat().reduced(0.5f), 6.0f,
                           active ? 2.0f : 1.0f);

    const auto &entry =
        kEngineComboEntries[static_cast<int>(quadra::clampEngineType(
            static_cast<int>(engine)))];
    const juce::String label =
        juce::String(s + 1) + ": " + TR_ID(entry.id, entry.en);
    g.setColour(juce::Colour(active ? kText : kMutedText));
    g.setFont(BoutiqueLookAndFeel::uiFont(12.5f, active));
    g.drawText(label, b.reduced(14, 0), juce::Justification::centredLeft);
  }

  // Filter rail separator.
  g.setColour(juce::Colour(kBorder));
  g.drawVerticalLine(kRailWidth - 1, (float)kStripHeight, (float)getHeight());
}

void QuadraMultiSoundsTab::resized() {
  auto area = getLocalBounds();
  auto strip = area.removeFromTop(kStripHeight).reduced(8, 7);

  // Edit Slot button, right-aligned in the strip.
  editSlotButton.setBounds(strip.removeFromRight(88).removeFromTop(30));
  strip.removeFromRight(8);
  strip.removeFromLeft(74); // "LOAD INTO" label zone (painted)

  // Left filter rail.
  auto rail = area.removeFromLeft(kRailWidth).reduced(8, 8);
  const int pillH = 24;
  const int pillGap = 4;
  for (int i = 0; i < 7; ++i) {
    enginePills[i].setBounds(rail.removeFromTop(pillH));
    rail.removeFromTop(pillGap);
  }
  rail.removeFromTop(4);
  for (int i = 0; i < 10; ++i) {
    categoryPills[i].setBounds(rail.removeFromTop(pillH));
    rail.removeFromTop(pillGap);
  }

  // Right panel: search row, then the list.
  auto panel = area.reduced(10, 8);
  auto searchRow = panel.removeFromTop(28);
  clearButton.setBounds(searchRow.removeFromRight(54));
  searchRow.removeFromRight(6);
  userOnlyToggle.setBounds(searchRow.removeFromRight(92));
  searchRow.removeFromRight(6);
  countLabel.setBounds(searchRow.removeFromRight(84));
  searchRow.removeFromRight(8);
  searchBox.setBounds(searchRow);
  panel.removeFromTop(8);

  listBox->setBounds(panel);
  emptyLabel.setBounds(panel);
}

juce::Rectangle<int> QuadraMultiSoundsTab::slotCardBounds(int slot) const {
  auto strip = getLocalBounds().removeFromTop(kStripHeight).reduced(8, 7);
  strip.removeFromRight(88 + 8); // Edit Slot button + gap
  strip.removeFromLeft(74);      // label zone
  const int gap = 6;
  const int cardW = (strip.getWidth() - gap * (kNumSlots - 1)) / kNumSlots;
  return {strip.getX() + slot * (cardW + gap), strip.getY(), cardW,
          strip.getHeight()};
}

int QuadraMultiSoundsTab::slotCardAt(juce::Point<int> pos) const {
  for (int s = 0; s < kNumSlots; ++s)
    if (slotCardBounds(s).contains(pos))
      return s;
  return -1;
}

void QuadraMultiSoundsTab::mouseDown(const juce::MouseEvent &e) {
  if (const int s = slotCardAt(e.position.roundToInt()); s >= 0)
    setTargetSlot(s);
}

void QuadraMultiSoundsTab::mouseDoubleClick(const juce::MouseEvent &e) {
  if (const int s = slotCardAt(e.position.roundToInt()); s >= 0) {
    setTargetSlot(s);
    if (onEditSlot)
      onEditSlot(s);
  }
}

void QuadraMultiSoundsTab::timerCallback() {
  // Slot engine names and the match count can change from outside this tab
  // (slot bar, mixer, presets); repaint at a low rate to stay in sync.
  repaint();
}

void QuadraMultiSoundsTab::setTargetSlot(int slot) {
  targetSlot = juce::jlimit(0, kNumSlots - 1, slot);
  repaint();
}

void QuadraMultiSoundsTab::setSearchText(const juce::String &text) {
  searchBox.setText(text, false);
  reapplyFilters();
}

void QuadraMultiSoundsTab::setEngineFilter(int filter) {
  engineFilter = filter;
  for (int i = 0; i < 7; ++i)
    enginePills[i].setToggleState(kEnginePills[i].filter == filter,
                                  juce::dontSendNotification);
  reapplyFilters();
}

void QuadraMultiSoundsTab::setCategoryFilter(int filter) {
  categoryFilter = filter;
  for (int i = 0; i < 10; ++i)
    categoryPills[i].setToggleState(i - 1 == filter,
                                    juce::dontSendNotification);
  reapplyFilters();
}

void QuadraMultiSoundsTab::setUserOnly(bool shouldBeUserOnly) {
  userOnly = shouldBeUserOnly;
  userOnlyToggle.setToggleState(userOnly, juce::dontSendNotification);
  reapplyFilters();
}

void QuadraMultiSoundsTab::reapplyFilters() {
  filtered.clear();
  const juce::String query = searchBox.getText().toLowerCase().trim();
  const auto &cats = QuadraSoundCatalog::categories();

  for (int i = 0; i < (int)entries.size(); ++i) {
    const auto &e = entries[(size_t)i];
    if (userOnly && !e.isUser)
      continue;
    if (engineFilter == 0 && !e.isMulti)
      continue;
    if (engineFilter >= 1 &&
        (e.isMulti || e.engine != static_cast<EngineType>(engineFilter)))
      continue;
    if (categoryFilter >= 0 && categoryFilter < cats.size() &&
        e.category != cats[categoryFilter])
      continue;
    if (query.isNotEmpty() && !e.name.toLowerCase().contains(query) &&
        !e.category.toLowerCase().contains(query) &&
        !e.provenance.toLowerCase().contains(query))
      continue;
    filtered.add(i);
  }

  // Pill toggle states follow the current filters (also when driven by
  // clicks, where the radio group already toggled them).
  for (int i = 0; i < 7; ++i)
    enginePills[i].setToggleState(kEnginePills[i].filter == engineFilter,
                                  juce::dontSendNotification);
  for (int i = 0; i < 10; ++i)
    categoryPills[i].setToggleState(i - 1 == categoryFilter,
                                    juce::dontSendNotification);
  userOnlyToggle.setToggleState(userOnly, juce::dontSendNotification);

  countLabel.setText(juce::String(filtered.size()) + " " +
                         TR_ID("quadra:sounds.count", "sounds"),
                     juce::dontSendNotification);
  emptyLabel.setVisible(filtered.isEmpty());
  listBox->updateContent();
  repaint();
}

bool QuadraMultiSoundsTab::loadRow(int row) {
  if (row < 0 || row >= filtered.size())
    return false;
  const auto &e = entries[(size_t)filtered.getUnchecked(row)];
  return QuadraSoundCatalog::loadEntry(proc, targetSlot, e);
}

bool QuadraMultiSoundsTab::loadSelectedRow() {
  return loadRow(listBox->getSelectedRow());
}

void QuadraMultiSoundsTab::refreshLabels() {
  editSlotButton.setButtonText(TR_ID("quadra:sounds.editSlot", "Edit Slot"));
  for (int i = 0; i < 7; ++i)
    enginePills[i].setButtonText(TR_ID(kEnginePills[i].key, kEnginePills[i].en));
  for (int i = 0; i < 10; ++i) {
    if (i == 0)
      categoryPills[i].setButtonText(TR_ID("quadra:sounds.all", "All"));
    else
      categoryPills[i].setButtonText(TR_ID(kCatKeys[i - 1], kCatEn[i - 1]));
  }
  searchBox.setTextToShowWhenEmpty(
      TR_ID("quadra:sounds.search", "Search sounds across all 5 engines..."),
      juce::Colour(kMutedText));
  userOnlyToggle.setButtonText(TR_ID("quadra:sounds.userOnly", "User Only"));
  clearButton.setButtonText(TR_ID("quadra:sounds.clear", "Clear"));
  emptyLabel.setText(TR_ID("quadra:sounds.empty", "No matching sounds"),
                     juce::dontSendNotification);
  reapplyFilters();
}

} // namespace quadra::ui
