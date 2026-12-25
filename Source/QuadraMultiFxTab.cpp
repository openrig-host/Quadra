#include "QuadraMultiFxTab.h"

#include "BoutiqueLookAndFeel.h"
#include "GraphicEQComponent.h"
#include "QuadraFxChainPreset.h"
#include "QuadraPluginProcessor.h"
#include "QuadraUiStyle.h"

namespace quadra::ui {

namespace {
using namespace quadra::ui::style;

constexpr int kNavButtonW = 28;
constexpr int kSaveChainButtonW = 92;
constexpr int kInitButtonW = 48;
constexpr int kOutComboW = 88;
constexpr int kBypassButtonW = 44;
constexpr int kMaxKnobSize = 64;

const char *kTargetIds[QuadraMultiFxTab::kNumTargets] = {
    "quadra:fx.aux1", "quadra:fx.aux2", "quadra:fx.aux3", "quadra:fx.master"};
const char *kTargetEn[QuadraMultiFxTab::kNumTargets] = {"AUX 1", "AUX 2",
                                                        "AUX 3", "MASTER"};

const char *kOutIds[4] = {"quadra:mixer.outA", "quadra:mixer.outB",
                          "quadra:mixer.outC", "quadra:mixer.outD"};
const char *kOutEn[4] = {"Out A", "Out B", "Out C", "Out D"};

const char *kTypeIds[quadra::kNumFxModuleTypes] = {
    "quadra:fx.type.empty", "quadra:fx.type.eq", "quadra:fx.type.chorus",
    "quadra:fx.type.delay", "quadra:fx.type.reverb", "quadra:fx.type.comp",
    "quadra:fx.type.drive"};

enum class ParamUnit { Percent, Decibels, Milliseconds, Toggle };

struct ParamSpec {
  const char *id;
  const char *en;
  double minValue;
  double maxValue;
  double interval;
  ParamUnit unit;
};

const ParamSpec kNoParams[4] = {};

const ParamSpec kEqParams[4] = {
    {"quadra:fx.param.low", "LOW", -12.0, 12.0, 0.1, ParamUnit::Decibels},
    {"quadra:fx.param.mid", "MID", -12.0, 12.0, 0.1, ParamUnit::Decibels},
    {"quadra:fx.param.high", "HIGH", -12.0, 12.0, 0.1, ParamUnit::Decibels},
    {nullptr, nullptr, 0.0, 0.0, 0.0, ParamUnit::Percent},
};
const ParamSpec kChorusParams[4] = {
    {"quadra:fx.param.mix", "MIX", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.rate", "RATE", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.depth", "DEPTH", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {nullptr, nullptr, 0.0, 0.0, 0.0, ParamUnit::Percent},
};
const ParamSpec kDelayParams[4] = {
    {"quadra:fx.param.mix", "MIX", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.time", "TIME", 40.0, 1000.0, 1.0, ParamUnit::Milliseconds},
    {"quadra:fx.param.fdbk", "FDBK", 0.0, 0.85, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.sync", "SYNC", 0.0, 1.0, 1.0, ParamUnit::Toggle},
};
const ParamSpec kReverbParams[4] = {
    {"quadra:fx.param.mix", "MIX", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.size", "SIZE", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.damp", "DAMP", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {nullptr, nullptr, 0.0, 0.0, 0.0, ParamUnit::Percent},
};
const ParamSpec kCompParams[4] = {
    {"quadra:fx.param.amount", "AMOUNT", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.ratio", "RATIO", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.makeup", "MAKEUP", 0.0, 12.0, 0.1, ParamUnit::Decibels},
    {nullptr, nullptr, 0.0, 0.0, 0.0, ParamUnit::Percent},
};
const ParamSpec kDriveParams[4] = {
    {"quadra:fx.param.drive", "DRIVE", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.tone", "TONE", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {"quadra:fx.param.mix", "MIX", 0.0, 1.0, 0.001, ParamUnit::Percent},
    {nullptr, nullptr, 0.0, 0.0, 0.0, ParamUnit::Percent},
};

const ParamSpec *paramsForType(quadra::FxModuleType type) {
  switch (type) {
  case quadra::FxModuleType::Eq3Band: return kEqParams;
  case quadra::FxModuleType::JunoChorus: return kChorusParams;
  case quadra::FxModuleType::PingPongDelay: return kDelayParams;
  case quadra::FxModuleType::LushReverb: return kReverbParams;
  case quadra::FxModuleType::BusComp: return kCompParams;
  case quadra::FxModuleType::TubeDrive: return kDriveParams;
  default: return kNoParams;
  }
}

juce::String formatParamValue(const ParamSpec &spec, double value) {
  switch (spec.unit) {
  case ParamUnit::Decibels:
    return (value >= 0.0 ? "+" : "") + juce::String(value, 1) + " dB";
  case ParamUnit::Milliseconds:
    return juce::String(static_cast<int>(std::round(value))) + " ms";
  case ParamUnit::Toggle:
    return value >= 0.5 ? "SYNC" : "FREE";
  case ParamUnit::Percent:
  default:
    return juce::String(static_cast<int>(std::round(value * 100.0))) + "%";
  }
}
} // namespace

// ---------------------------------------------------------------------------
// One FX module card (type dropdown + bypass + clean 2x2 machined knob grid)
// ---------------------------------------------------------------------------
class QuadraMultiFxTab::ModuleCard : public juce::Component {
public:
  ModuleCard(QuadraPluginProcessor &procIn, quadra::QuadraFxRack &rackIn,
             int moduleIndexIn)
      : proc(procIn), rack(rackIn), moduleIndex(moduleIndexIn) {
    for (int t = 0; t < quadra::kNumFxModuleTypes; ++t)
      typeBox.addItem(TR_ID(kTypeIds[t],
                            quadra::fxModuleTypeDisplayName(
                                static_cast<quadra::FxModuleType>(t))),
                      t + 1);
    typeBox.onChange = [this] {
      rack.setModuleType(moduleIndex,
                         quadra::clampFxModuleType(typeBox.getSelectedId() - 1));
      reconfigureParams();
      refreshFromRack();
    };
    addAndMakeVisible(typeBox);

    bypassButton.setButtonText(TR_ID("quadra:fx.bypass", "BYP"));
    bypassButton.setClickingTogglesState(true);
    bypassButton.setColour(juce::TextButton::buttonOnColourId,
                           juce::Colour(kAccent));
    bypassButton.onClick = [this] {
      rack.module(moduleIndex).bypass.store(bypassButton.getToggleState(),
                                            std::memory_order_release);
      repaint();
    };
    addAndMakeVisible(bypassButton);

    for (int p = 0; p < 4; ++p) {
      auto &knob = knobs[static_cast<size_t>(p)];
      style::configureRotary(knob, 0.0, 1.0);
      knob.onValueChange = [this, p] {
        setParamValue(p, static_cast<float>(
                             knobs[static_cast<size_t>(p)].getValue()));
        repaint();
      };
      addChildComponent(knob);
    }

    reconfigureParams();
    refreshFromRack();
  }

  void paint(juce::Graphics &g) override {
    const auto bounds = getLocalBounds().toFloat();
    const auto type =
        quadra::clampFxModuleType(rack.module(moduleIndex).type.load());
    const bool active =
        type != quadra::FxModuleType::Empty &&
        !rack.module(moduleIndex).bypass.load();

    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

    // Subtle top accent bar when module is loaded and active.
    g.setColour(active ? juce::Colour(kAccent) : juce::Colour(kRailDim));
    g.fillRoundedRectangle(bounds.getX() + 10.0f, bounds.getY() + 1.0f,
                           bounds.getWidth() - 20.0f, 3.0f, 1.5f);

    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.0f));
    g.drawText(TR_ID("quadra:fx.module", "MODULE") + " " +
                   juce::String(moduleIndex + 1),
               titleBounds, juce::Justification::centredLeft);

    if (type == quadra::FxModuleType::Empty) {
      g.setColour(juce::Colour(kMutedText).withAlpha(0.45f));
      g.setFont(BoutiqueLookAndFeel::uiFont(12.0f, false));
      g.drawText(TR_ID("quadra:fx.selectModule", "Select FX module"),
                 gridBounds, juce::Justification::centred);
      return;
    }

    const auto *specs = paramsForType(type);
    for (int p = 0; p < 4; ++p) {
      if (!knobs[static_cast<size_t>(p)].isVisible())
        continue;
      g.setColour(juce::Colour(kMutedText));
      g.setFont(BoutiqueLookAndFeel::condensedFont(10.0f));
      g.drawText(paramLabel(p), labelBounds[static_cast<size_t>(p)],
                 juce::Justification::centred);
      g.setColour(juce::Colour(active ? kText : kMutedText));
      g.setFont(BoutiqueLookAndFeel::monoFont(10.0f, false));
      g.drawText(formatParamValue(specs[p], knobs[static_cast<size_t>(p)].getValue()),
                 valueBounds[static_cast<size_t>(p)],
                 juce::Justification::centred);
    }
  }

  void resized() override {
    auto area = getLocalBounds().reduced(10, 8);
    titleBounds = area.removeFromTop(14);
    area.removeFromTop(4);
    auto topRow = area.removeFromTop(26);
    bypassButton.setBounds(topRow.removeFromRight(kBypassButtonW));
    topRow.removeFromRight(6);
    typeBox.setBounds(topRow);
    area.removeFromTop(12);
    gridBounds = area;

    // Clean 2x2 grid for up to 4 knobs with zero collisions.
    int visibleCount = 0;
    for (int p = 0; p < 4; ++p)
      if (knobs[static_cast<size_t>(p)].isVisible())
        ++visibleCount;
    if (visibleCount == 0)
      return;

    const int cols = 2;
    const int rows = (visibleCount > 2) ? 2 : 1;
    const int cellW = area.getWidth() / cols;
    const int cellH = juce::jmin(126, area.getHeight() / rows);
    const int gridH = cellH * rows;
    const int startY = area.getY() + juce::jmax(0, (area.getHeight() - gridH) / 2);

    int idx = 0;
    for (int p = 0; p < 4; ++p) {
      auto &knob = knobs[static_cast<size_t>(p)];
      if (!knob.isVisible())
        continue;
      const int r = idx / cols;
      const int c = idx % cols;
      // Center the 3rd knob across the bottom row when there are 3 params.
      const bool centerLast = (visibleCount == 3 && idx == 2);
      juce::Rectangle<int> cell =
          centerLast
              ? juce::Rectangle<int>(area.getX(), startY + r * cellH,
                                     area.getWidth(), cellH)
              : juce::Rectangle<int>(area.getX() + c * cellW, startY + r * cellH,
                                     cellW, cellH);

      auto padded = cell.reduced(4, 4);
      valueBounds[static_cast<size_t>(p)] = padded.removeFromBottom(14);
      labelBounds[static_cast<size_t>(p)] = padded.removeFromBottom(14);
      const int kSize =
          juce::jmin(kMaxKnobSize, juce::jmin(padded.getWidth(), padded.getHeight()));
      knob.setBounds(padded.withSizeKeepingCentre(kSize, kSize));
      ++idx;
    }
  }

  void refreshFromRack() {
    const auto &m = rack.module(moduleIndex);
    const int rawType = m.type.load();
    if (!typeBox.isPopupActive() && typeBox.getSelectedId() != rawType + 1) {
      typeBox.setSelectedId(rawType + 1, juce::dontSendNotification);
      reconfigureParams();
    }
    bypassButton.setToggleState(m.bypass.load(),
                                juce::dontSendNotification);
    for (int p = 0; p < 4; ++p) {
      auto &knob = knobs[static_cast<size_t>(p)];
      if (knob.isVisible() && !knob.isMouseButtonDown())
        knob.setValue(paramValue(p), juce::dontSendNotification);
    }
    repaint();
  }

private:
  float paramValue(int p) const {
    const auto &m = rack.module(moduleIndex);
    switch (p) {
    case 0: return m.p0.load();
    case 1: return m.p1.load();
    case 2: return m.p2.load();
    default: return m.p3.load();
    }
  }

  void setParamValue(int p, float value) {
    auto &m = rack.module(moduleIndex);
    switch (p) {
    case 0: m.p0.store(value, std::memory_order_release); break;
    case 1: m.p1.store(value, std::memory_order_release); break;
    case 2: m.p2.store(value, std::memory_order_release); break;
    default: m.p3.store(value, std::memory_order_release); break;
    }
  }

  juce::String paramLabel(int p) const {
    const auto *specs = paramsForType(
        quadra::clampFxModuleType(rack.module(moduleIndex).type.load()));
    return TR_ID(specs[p].id, specs[p].en);
  }

  void reconfigureParams() {
    const auto *specs = paramsForType(
        quadra::clampFxModuleType(rack.module(moduleIndex).type.load()));
    for (int p = 0; p < 4; ++p) {
      auto &knob = knobs[static_cast<size_t>(p)];
      const bool used = specs[p].id != nullptr;
      knob.setVisible(used);
      if (used) {
        knob.setRange(specs[p].minValue, specs[p].maxValue,
                      specs[p].interval);
        knob.setName(TR_ID(specs[p].id, specs[p].en));
      }
    }
    resized();
    repaint();
  }

  QuadraPluginProcessor &proc;
  quadra::QuadraFxRack &rack;
  const int moduleIndex;

  juce::ComboBox typeBox;
  juce::TextButton bypassButton;
  std::array<juce::Slider, 4> knobs;
  juce::Rectangle<int> titleBounds;
  juce::Rectangle<int> gridBounds;
  std::array<juce::Rectangle<int>, 4> labelBounds;
  std::array<juce::Rectangle<int>, 4> valueBounds;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModuleCard)
};

// ---------------------------------------------------------------------------
// Aux rack panel: chain preset bar + rack controls + 4 module cards
// ---------------------------------------------------------------------------
class QuadraMultiFxTab::AuxRackPanel : public juce::Component {
public:
  AuxRackPanel(QuadraPluginProcessor &procIn, int rackIndexIn)
      : proc(procIn), rackIndex(rackIndexIn),
        rack(procIn.getRack().getFxRack(rackIndexIn)) {
    namespace qp = quadra::preset;

    prevButton.setButtonText(TR_ID("quadra:preset.prev", "<"));
    prevButton.onClick = [this] { stepChain(-1); };
    addAndMakeVisible(prevButton);

    chainBox.onChange = [this] {
      if (updatingChainBox)
        return;
      const auto presets = qp::QuadraFxChainPreset::listAllPresets();
      const int idx = chainBox.getSelectedId() - 1;
      if (idx >= 0 && idx < presets.size())
        applyChain(presets.getUnchecked(idx));
    };
    addAndMakeVisible(chainBox);

    nextButton.setButtonText(TR_ID("quadra:preset.next", ">"));
    nextButton.onClick = [this] { stepChain(1); };
    addAndMakeVisible(nextButton);

    saveButton.setButtonText(TR_ID("quadra:fx.saveChain", "Save Chain"));
    saveButton.onClick = [this] {
      auto *aw = new juce::AlertWindow(
          TR_ID("quadra:fx.saveChainTitle", "Save FX Chain"),
          TR_ID("quadra:fx.saveChainMsg", "Name this FX chain:"),
          juce::AlertWindow::NoIcon);
      aw->addTextEditor("name", rack.chainName,
                        TR_ID("quadra:preset.name", "Name"));
      aw->addButton(TR_ID("quadra:preset.save", "Save"), 1,
                    juce::KeyPress(juce::KeyPress::returnKey));
      aw->addButton(TR_ID("quadra:preset.cancel", "Cancel"), 0,
                    juce::KeyPress(juce::KeyPress::escapeKey));
      aw->enterModalState(
          true, juce::ModalCallbackFunction::create([this, aw](int result) {
            if (result == 1) {
              const auto name = aw->getTextEditorContents("name").trim();
              if (name.isNotEmpty() &&
                  quadra::preset::QuadraFxChainPreset::saveCurrentAs(rack,
                                                                     name)
                      .existsAsFile())
                refreshChainList();
            }
            delete aw;
          }));
    };
    addAndMakeVisible(saveButton);

    initButton.setButtonText(TR_ID("quadra:preset.init", "Init"));
    initButton.onClick = [this] {
      const auto presets = qp::QuadraFxChainPreset::listFactoryPresets();
      if (!presets.isEmpty())
        applyChain(presets.getFirst());
    };
    addAndMakeVisible(initButton);

    style::configureLinear(returnSlider, 0.0, 1.0);
    returnSlider.setDoubleClickReturnValue(true, 0.8);
    returnSlider.onValueChange = [this] {
      proc.setParamValue("aux" + juce::String(rackIndex + 1) + "_return",
                         static_cast<float>(returnSlider.getValue()));
      repaint();
    };
    addAndMakeVisible(returnSlider);

    bypassToggle.setButtonText(TR_ID("quadra:fx.bypass", "Bypass"));
    bypassToggle.onClick = [this] {
      proc.setParamValue("aux" + juce::String(rackIndex + 1) + "_bypass",
                         bypassToggle.getToggleState() ? 1.0f : 0.0f);
    };
    addAndMakeVisible(bypassToggle);

    for (int b = 0; b < 4; ++b)
      outBox.addItem(TR_ID(kOutIds[b], kOutEn[b]), b + 1);
    outBox.onChange = [this] {
      rack.outputBus.store(juce::jlimit(0, 3, outBox.getSelectedId() - 1),
                           std::memory_order_release);
    };
    addAndMakeVisible(outBox);

    for (int m = 0; m < quadra::kFxModulesPerRack; ++m) {
      cards[static_cast<size_t>(m)] =
          std::make_unique<ModuleCard>(proc, rack, m);
      addAndMakeVisible(*cards[static_cast<size_t>(m)]);
    }

    refreshChainList();
    refreshFromRack();
  }

  void paint(juce::Graphics &g) override {
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.5f));
    g.drawText(TR_ID("quadra:fx.return", "RETURN"), returnLabelBounds,
               juce::Justification::centredLeft);
    g.setColour(juce::Colour(kText));
    g.setFont(BoutiqueLookAndFeel::monoFont(10.5f, false));
    g.drawText(gainToDbString(static_cast<float>(returnSlider.getValue())),
               returnValueBounds, juce::Justification::centredLeft);
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(10.5f));
    g.drawText(TR_ID("quadra:fx.out", "OUT"), outLabelBounds,
               juce::Justification::centredLeft);
  }

  void resized() override {
    auto area = getLocalBounds();
    auto chainRow = area.removeFromTop(28);
    prevButton.setBounds(chainRow.removeFromLeft(kNavButtonW));
    chainRow.removeFromLeft(4);
    initButton.setBounds(chainRow.removeFromRight(kInitButtonW));
    chainRow.removeFromRight(4);
    saveButton.setBounds(chainRow.removeFromRight(kSaveChainButtonW));
    chainRow.removeFromRight(4);
    nextButton.setBounds(chainRow.removeFromRight(kNavButtonW));
    chainRow.removeFromRight(4);
    chainBox.setBounds(chainRow);
    area.removeFromTop(8);

    auto controls = area.removeFromTop(28);
    returnLabelBounds = controls.removeFromLeft(50);
    returnSlider.setBounds(controls.removeFromLeft(130).withSizeKeepingCentre(
        130, 22));
    controls.removeFromLeft(6);
    returnValueBounds = controls.removeFromLeft(58);
    controls.removeFromLeft(12);
    bypassToggle.setBounds(controls.removeFromLeft(78).withSizeKeepingCentre(
        78, 22));
    controls.removeFromLeft(14);
    outLabelBounds = controls.removeFromLeft(30);
    outBox.setBounds(controls.removeFromLeft(kOutComboW).withSizeKeepingCentre(
        kOutComboW, 24));
    area.removeFromTop(8);

    constexpr int kGap = 8;
    const int cardW =
        (area.getWidth() - kGap * (quadra::kFxModulesPerRack - 1)) /
        quadra::kFxModulesPerRack;
    for (int m = 0; m < quadra::kFxModulesPerRack; ++m) {
      cards[static_cast<size_t>(m)]->setBounds(area.removeFromLeft(cardW));
      area.removeFromLeft(kGap);
    }
  }

  void refreshFromRack() {
    if (!returnSlider.isMouseButtonDown())
      returnSlider.setValue(rack.returnLevel.load(),
                            juce::dontSendNotification);
    bypassToggle.setToggleState(rack.bypass.load(),
                                juce::dontSendNotification);
    if (!outBox.isPopupActive())
      outBox.setSelectedId(rack.outputBus.load() + 1,
                           juce::dontSendNotification);
    for (auto &card : cards)
      card->refreshFromRack();

    const auto presets = quadra::preset::QuadraFxChainPreset::listAllPresets();
    for (int i = 0; i < presets.size(); ++i)
      if (presets.getUnchecked(i).name == rack.chainName) {
        updatingChainBox = true;
        chainBox.setSelectedId(i + 1, juce::dontSendNotification);
        updatingChainBox = false;
        break;
      }
  }

private:
  void refreshChainList() {
    updatingChainBox = true;
    chainBox.clear(juce::dontSendNotification);
    const auto presets = quadra::preset::QuadraFxChainPreset::listAllPresets();
    int id = 1;
    for (const auto &p : presets)
      chainBox.addItem(p.name + (p.isFactory ? juce::String() : " *"), id++);
    updatingChainBox = false;
  }

  void applyChain(const quadra::preset::FxChainPresetInfo &info) {
    if (quadra::preset::QuadraFxChainPreset::applyPreset(rack, info))
      refreshFromRack();
  }

  void stepChain(int direction) {
    const auto presets = quadra::preset::QuadraFxChainPreset::listAllPresets();
    if (presets.isEmpty())
      return;
    int idx = chainBox.getSelectedId() - 1;
    if (idx < 0)
      idx = 0;
    idx = (idx + direction + presets.size()) % presets.size();
    applyChain(presets.getUnchecked(idx));
  }

  QuadraPluginProcessor &proc;
  const int rackIndex;
  quadra::QuadraFxRack &rack;

  juce::TextButton prevButton;
  juce::ComboBox chainBox;
  juce::TextButton nextButton;
  juce::TextButton saveButton;
  juce::TextButton initButton;
  juce::Slider returnSlider;
  juce::ToggleButton bypassToggle;
  juce::ComboBox outBox;
  std::array<std::unique_ptr<ModuleCard>, quadra::kFxModulesPerRack> cards;
  bool updatingChainBox = false;

  juce::Rectangle<int> returnLabelBounds;
  juce::Rectangle<int> returnValueBounds;
  juce::Rectangle<int> outLabelBounds;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AuxRackPanel)
};

// ---------------------------------------------------------------------------
// Master panel: Fanfare 10-band Graphic EQ + live FFT RTA + Master Output
// ---------------------------------------------------------------------------
class QuadraMultiFxTab::MasterPanel : public juce::Component,
                                      private juce::Timer {
public:
  explicit MasterPanel(QuadraPluginProcessor &procIn)
      : proc(procIn), strip(procIn.getRack().getMasterBus().getMasterStrip()) {
    enableEqButton.setButtonText(TR_ID("quadra:master.eqEnable", "Enable"));
    enableEqButton.setClickingTogglesState(true);
    enableEqButton.setToggleState(strip.eqEnabled.load(std::memory_order_relaxed),
                                  juce::dontSendNotification);
    enableEqButton.setColour(juce::TextButton::buttonOnColourId,
                             juce::Colour(kAccent));
    enableEqButton.onClick = [this] {
      strip.eqEnabled.store(enableEqButton.getToggleState(),
                            std::memory_order_relaxed);
      graphicEq.repaint();
    };
    addAndMakeVisible(enableEqButton);

    flatEqButton.setButtonText(TR_ID("quadra:master.eqFlat", "Flat"));
    flatEqButton.onClick = [this] {
      for (int i = 0; i < Fanfare::GraphicEQComponent::kNumBands; ++i) {
        strip.eqBands[i].store(0.0f, std::memory_order_relaxed);
        strip.eqBandQs[i].store(1.414f, std::memory_order_relaxed);
        graphicEq.setBandGain(i, 0.0f);
        graphicEq.setBandQ(i, 1.414f);
      }
      qSlider.setValue(1.414, juce::dontSendNotification);
      repaint();
    };
    addAndMakeVisible(flatEqButton);

    curveLinkButton.setButtonText(
        TR_ID("quadra:master.curveLink", "Curve Link"));
    curveLinkButton.setClickingTogglesState(true);
    curveLinkButton.setToggleState(true, juce::dontSendNotification);
    curveLinkButton.setColour(juce::TextButton::buttonOnColourId,
                              juce::Colour(kCardSelected));
    addAndMakeVisible(curveLinkButton);

    style::configureLinear(qSlider, 0.4, 8.0, 0.05);
    qSlider.setDoubleClickReturnValue(true, 1.414);
    qSlider.setValue(strip.eqBandQs[selectedBand].load(std::memory_order_relaxed),
                     juce::dontSendNotification);
    qSlider.onValueChange = [this] {
      const float q = static_cast<float>(qSlider.getValue());
      strip.eqBandQs[selectedBand].store(q, std::memory_order_relaxed);
      graphicEq.setBandQ(selectedBand, q);
      repaint();
    };
    addAndMakeVisible(qSlider);

    graphicEq.isEqEnabled = [this] { return enableEqButton.getToggleState(); };
    graphicEq.isCurveLinkEnabled = [this] {
      return curveLinkButton.getToggleState();
    };
    graphicEq.onBandChanged = [this](int bandIdx, float newDb) {
      if (bandIdx >= 0 && bandIdx < Fanfare::GraphicEQComponent::kNumBands)
        strip.eqBands[bandIdx].store(newDb, std::memory_order_relaxed);
    };
    graphicEq.onBandQChanged = [this](int bandIdx, float newQ) {
      if (bandIdx >= 0 && bandIdx < Fanfare::GraphicEQComponent::kNumBands) {
        selectedBand = bandIdx;
        strip.eqBandQs[bandIdx].store(newQ, std::memory_order_relaxed);
        qSlider.setValue(newQ, juce::dontSendNotification);
        repaint();
      }
    };
    graphicEq.onBandSelected = [this](int bandIdx, float currentQ) {
      if (bandIdx >= 0 && bandIdx < Fanfare::GraphicEQComponent::kNumBands) {
        selectedBand = bandIdx;
        qSlider.setValue(currentQ, juce::dontSendNotification);
        repaint();
      }
    };
    graphicEq.attachProcessor(&strip);
    addAndMakeVisible(graphicEq);

    style::configureLinear(volumeSlider, 0.0, 1.0);
    volumeSlider.setDoubleClickReturnValue(true, 0.8);
    volumeSlider.onValueChange = [this] {
      proc.setParamValue("masterGain",
                         static_cast<float>(volumeSlider.getValue()));
      repaint();
    };
    addAndMakeVisible(volumeSlider);

    startTimerHz(30);
  }

  ~MasterPanel() override {
    stopTimer();
    graphicEq.attachProcessor(nullptr);
  }

  void paint(juce::Graphics &g) override {
    // Left card: 10-Band Graphic EQ + RTA.
    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(eqCardBounds.toFloat(), 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(eqCardBounds.toFloat().reduced(0.5f), 6.0f, 1.0f);

    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(11.0f));
    g.drawText(TR_ID("quadra:master.eq", "10-BAND MASTER GRAPHIC EQ"),
               eqTitleBounds, juce::Justification::centredLeft);

    g.setColour(juce::Colour(kText));
    g.setFont(BoutiqueLookAndFeel::monoFont(10.5f, false));
    g.drawText("Q " + juce::String(qSlider.getValue(), 1), qLabelBounds,
               juce::Justification::centredRight);

    // Right card: Master Output + Stereo Meter + Limiter GR.
    g.setColour(juce::Colour(kCard));
    g.fillRoundedRectangle(outCardBounds.toFloat(), 6.0f);
    g.setColour(juce::Colour(kBorder));
    g.drawRoundedRectangle(outCardBounds.toFloat().reduced(0.5f), 6.0f, 1.0f);

    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(11.0f));
    g.drawText(TR_ID("quadra:master.output", "MASTER OUTPUT"), outTitleBounds,
               juce::Justification::centredLeft);

    g.setColour(juce::Colour(kText));
    g.setFont(BoutiqueLookAndFeel::monoFont(11.0f, true));
    g.drawText(gainToDbString(static_cast<float>(volumeSlider.getValue())),
               volumeValueBounds, juce::Justification::centredRight);

    // Stereo output meter.
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(9.5f));
    g.drawText("OUT L/R", outMeterLabelBounds, juce::Justification::centred);
    if (!outMeterBounds.isEmpty()) {
      BoutiqueLookAndFeel::drawStereoSegmentedMeter(
          g, outMeterBounds.toFloat(), peakToMeterNorm(masterPeakL),
          peakToMeterNorm(masterPeakR), 14, juce::Colour(kMeterGreen),
          juce::Colour(kMeterAmber), juce::Colour(kMeterRed));
    }

    // Limiter GR meter (top-down amber reduction bar, 0 .. -12 dB).
    g.setColour(juce::Colour(kMutedText));
    g.setFont(BoutiqueLookAndFeel::condensedFont(9.5f));
    g.drawText(TR_ID("quadra:master.limiter", "LIMIT GR"), grLabelBounds,
               juce::Justification::centred);
    if (!grMeterBounds.isEmpty()) {
      g.setColour(juce::Colour(kBarBg));
      g.fillRoundedRectangle(grMeterBounds.toFloat(), 3.0f);
      g.setColour(juce::Colour(kBorder));
      g.drawRoundedRectangle(grMeterBounds.toFloat(), 3.0f, 1.0f);
      const float grDb = juce::jlimit(-12.0f, 0.0f, grDbSmooth);
      const float reductionFrac = juce::jlimit(0.0f, 1.0f, -grDb / 12.0f);
      if (reductionFrac > 0.005f) {
        g.setColour(juce::Colour(kAccent));
        g.fillRoundedRectangle(
            grMeterBounds.toFloat()
                .reduced(2.0f)
                .withHeight((grMeterBounds.getHeight() - 4.0f) * reductionFrac),
            2.0f);
      }
      g.setColour(juce::Colour(grDb < -0.1f ? kAccent : kText));
      g.setFont(BoutiqueLookAndFeel::monoFont(10.0f, false));
      g.drawText(juce::String(grDb, 1) + " dB", grValueBounds,
                 juce::Justification::centred);
    }
  }

  void resized() override {
    auto area = getLocalBounds();
    outCardBounds = area.removeFromRight(196);
    area.removeFromRight(8);
    eqCardBounds = area;

    // Layout inside left EQ card.
    auto eqInner = eqCardBounds.reduced(12, 10);
    auto topBar = eqInner.removeFromTop(28);
    eqTitleBounds = topBar.removeFromLeft(180);
    enableEqButton.setBounds(topBar.removeFromLeft(68));
    topBar.removeFromLeft(6);
    flatEqButton.setBounds(topBar.removeFromLeft(56));
    topBar.removeFromLeft(6);
    curveLinkButton.setBounds(topBar.removeFromLeft(88));
    topBar.removeFromLeft(10);
    qSlider.setBounds(topBar.removeFromRight(juce::jmin(110, topBar.getWidth())));
    qLabelBounds = topBar.removeFromRight(46);
    eqInner.removeFromTop(8);
    graphicEq.setBounds(eqInner);

    // Layout inside right Master Output card.
    auto outInner = outCardBounds.reduced(12, 10);
    auto titleRow = outInner.removeFromTop(20);
    volumeValueBounds = titleRow.removeFromRight(64);
    outTitleBounds = titleRow;
    outInner.removeFromTop(6);
    volumeSlider.setBounds(outInner.removeFromTop(24));
    outInner.removeFromTop(14);

    auto metersRow = outInner;
    auto leftCol = metersRow.removeFromLeft(metersRow.getWidth() / 2);
    auto rightCol = metersRow;

    outMeterLabelBounds = leftCol.removeFromTop(16);
    leftCol.removeFromBottom(18);
    outMeterBounds = leftCol.withSizeKeepingCentre(30, leftCol.getHeight());

    grLabelBounds = rightCol.removeFromTop(16);
    grValueBounds = rightCol.removeFromBottom(18);
    grMeterBounds = rightCol.withSizeKeepingCentre(20, rightCol.getHeight());
  }

  void refreshFromProcessor() {
    enableEqButton.setToggleState(strip.eqEnabled.load(std::memory_order_relaxed),
                                  juce::dontSendNotification);
    if (!volumeSlider.isMouseButtonDown())
      volumeSlider.setValue(
          proc.getApvts().getRawParameterValue("masterGain")->load(),
          juce::dontSendNotification);
  }

private:
  void timerCallback() override {
    refreshFromProcessor();
    masterPeakL = juce::jmax(proc.getMasterPeakL(), masterPeakL * 0.88f);
    masterPeakR = juce::jmax(proc.getMasterPeakR(), masterPeakR * 0.88f);
    if (masterPeakL < 0.0005f)
      masterPeakL = 0.0f;
    if (masterPeakR < 0.0005f)
      masterPeakR = 0.0f;

    grDbSmooth = juce::jmin(grDbSmooth * 0.9f,
                            proc.getMasterGainReductionDb());
    if (grDbSmooth > -0.05f)
      grDbSmooth = 0.0f;
    repaint();
  }

  QuadraPluginProcessor &proc;
  FanfareDSP::ChannelStripProcessor &strip;
  Fanfare::GraphicEQComponent graphicEq;
  juce::TextButton enableEqButton;
  juce::TextButton flatEqButton;
  juce::TextButton curveLinkButton;
  juce::Slider qSlider;
  juce::Slider volumeSlider;
  int selectedBand = 4;
  float masterPeakL = 0.0f;
  float masterPeakR = 0.0f;
  float grDbSmooth = 0.0f;

  juce::Rectangle<int> eqCardBounds;
  juce::Rectangle<int> eqTitleBounds;
  juce::Rectangle<int> qLabelBounds;
  juce::Rectangle<int> outCardBounds;
  juce::Rectangle<int> outTitleBounds;
  juce::Rectangle<int> volumeValueBounds;
  juce::Rectangle<int> outMeterLabelBounds;
  juce::Rectangle<int> outMeterBounds;
  juce::Rectangle<int> grLabelBounds;
  juce::Rectangle<int> grMeterBounds;
  juce::Rectangle<int> grValueBounds;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterPanel)
};

// ---------------------------------------------------------------------------
// FX tab
// ---------------------------------------------------------------------------
QuadraMultiFxTab::QuadraMultiFxTab(QuadraPluginProcessor &p) : proc(p) {
  for (int t = 0; t < kNumTargets; ++t) {
    auto &button = targetButtons[t];
    button.setButtonText(TR_ID(kTargetIds[t], kTargetEn[t]));
    button.setClickingTogglesState(true);
    button.setRadioGroupId(7302);
    button.setColour(juce::TextButton::buttonOnColourId,
                     juce::Colour(kAccent));
    button.setColour(juce::TextButton::buttonColourId, juce::Colour(kCard));
    button.setColour(juce::TextButton::textColourOffId,
                     juce::Colour(kMutedText));
    button.setColour(juce::TextButton::textColourOnId, juce::Colour(kText));
    button.onClick = [this, t] { setTargetIndex(t); };
    addAndMakeVisible(button);
  }
  setTargetIndex(0);
  startTimerHz(30);
}

QuadraMultiFxTab::~QuadraMultiFxTab() { stopTimer(); }

void QuadraMultiFxTab::paint(juce::Graphics &g) {
  g.fillAll(juce::Colour(kBackdrop));
}

void QuadraMultiFxTab::resized() {
  auto area = getLocalBounds();
  auto pills = area.removeFromTop(28);
  const int pillW = juce::jmin(96, pills.getWidth() / kNumTargets);
  for (int t = 0; t < kNumTargets; ++t) {
    targetButtons[t].setBounds(pills.removeFromLeft(pillW).reduced(2, 0));
    pills.removeFromLeft(4);
  }
  area.removeFromTop(8);
  if (content != nullptr)
    content->setBounds(area);
}

void QuadraMultiFxTab::setTargetIndex(int index) {
  const int clamped = juce::jlimit(0, kNumTargets - 1, index);
  if (clamped == targetIndex)
    return;
  targetIndex = clamped;
  for (int t = 0; t < kNumTargets; ++t)
    targetButtons[t].setToggleState(t == clamped,
                                     juce::dontSendNotification);
  rebuildContent();
}

void QuadraMultiFxTab::rebuildContent() {
  if (content != nullptr) {
    removeChildComponent(content.get());
    content.reset();
  }
  if (targetIndex == kMasterTarget)
    content = std::make_unique<MasterPanel>(proc);
  else if (targetIndex >= 0)
    content = std::make_unique<AuxRackPanel>(proc, targetIndex);
  if (content != nullptr)
    addAndMakeVisible(*content);
  resized();
}

void QuadraMultiFxTab::refreshLabels() {
  for (int t = 0; t < kNumTargets; ++t)
    targetButtons[t].setButtonText(TR_ID(kTargetIds[t], kTargetEn[t]));
  rebuildContent();
  repaint();
}

void QuadraMultiFxTab::timerCallback() {
  if (auto *panel = dynamic_cast<AuxRackPanel *>(content.get()))
    panel->refreshFromRack();
  repaint();
}

} // namespace quadra::ui
