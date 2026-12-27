#include "EditorToneModView.h"
#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include <cmath>
#include <vector>

namespace
{
inline float readRaw (MegaDelayProcessor& proc, const char* id, float fallback = 0.0f) noexcept
{
    if (auto* p = proc.getAPVTS().getRawParameterValue (id))
        return p->load (std::memory_order_relaxed);
    return fallback;
}

inline int readRawInt (MegaDelayProcessor& proc, const char* id, int fallback = 0) noexcept
{
    if (auto* p = proc.getAPVTS().getRawParameterValue (id))
        return juce::roundToInt (p->load (std::memory_order_relaxed));
    return fallback;
}

enum class ValFmt
{
    Auto,
    Percent,
    SignedPercent,
    WidthPercent,
    Ms,
    Hz,
    LfoHz,
    Db,
    Deg,
    Int,
    MidiNote,
    TapIndex,
    FactorX,
    Bits
};

juce::String midiNoteName (int note)
{
    static constexpr std::array<const char*, 12> kNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = juce::jlimit (0, 127, note);
    return juce::String (kNames[static_cast<size_t> (n % 12)]) + juce::String ((n / 12) - 1);
}

void applySliderFormatting (juce::Slider& s, ValFmt fmt)
{
    switch (fmt)
    {
        case ValFmt::Percent:
            configurePercentSliderFormatting (s);
            break;
        case ValFmt::SignedPercent:
            configureSignedPercentSliderFormatting (s);
            break;
        case ValFmt::WidthPercent:
            configureWidthPercentSliderFormatting (s);
            break;
        case ValFmt::Ms:
            s.textFromValueFunction = [] (double v)
            {
                const double c = std::abs (v) < 0.05 ? 0.0 : v;
                if (std::abs (c) >= 100.0) return juce::String (juce::roundToInt (c)) + "ms";
                return juce::String (c, 1) + "ms";
            };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("msMS ").getDoubleValue(); };
            break;
        case ValFmt::Hz:
            configureFreqSliderFormatting (s);
            break;
        case ValFmt::LfoHz:
            s.textFromValueFunction = [] (double v)
            {
                const double c = std::abs (v) < 0.005 ? 0.0 : v;
                const double a = std::abs (c);
                if (a >= 100.0) return juce::String (juce::roundToInt (c)) + "Hz";
                if (a >= 10.0)  return juce::String (c, 1) + "Hz";
                return juce::String (c, 2) + "Hz";
            };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("hzHZ ").getDoubleValue(); };
            break;
        case ValFmt::Db:
            s.textFromValueFunction = [] (double v)
            {
                const double c = std::abs (v) < 0.05 ? 0.0 : v;
                if (c <= -71.5) return juce::String ("Off");
                if (std::abs (c) >= 10.0)
                    return (c > 0.0 ? "+" : "") + juce::String (juce::roundToInt (c)) + "dB";
                return (c > 0.0 ? "+" : "") + juce::String (c, 1) + "dB";
            };
            s.valueFromTextFunction = [] (const juce::String& t)
            {
                if (t.trim().equalsIgnoreCase ("off")) return -72.0;
                return t.trimCharactersAtEnd ("dbDB ").getDoubleValue();
            };
            break;
        case ValFmt::Deg:
            s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "°"; };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
            break;
        case ValFmt::Int:
            s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)); };
            s.valueFromTextFunction = [] (const juce::String& t) { return static_cast<double> (t.getIntValue()); };
            break;
        case ValFmt::MidiNote:
            s.textFromValueFunction = [] (double v) { return midiNoteName (juce::roundToInt (v)); };
            s.valueFromTextFunction = [] (const juce::String& t) { return static_cast<double> (t.getIntValue()); };
            break;
        case ValFmt::TapIndex:
            s.textFromValueFunction = [] (double v) { return "T" + juce::String (juce::roundToInt (v) + 1); };
            s.valueFromTextFunction = [] (const juce::String& t) { return static_cast<double> (juce::jmax (0, t.trimCharactersAtStart ("tT ").getIntValue() - 1)); };
            break;
        case ValFmt::FactorX:
            s.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "x"; };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("xX ").getDoubleValue(); };
            break;
        case ValFmt::Bits:
            s.textFromValueFunction = [] (double v) { return juce::String (v, 1) + "b"; };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("bB ").getDoubleValue(); };
            break;
        case ValFmt::Auto:
        default:
            s.textFromValueFunction = [] (double v) { return juce::String (v, 2); };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
            break;
    }
    s.updateText();
}

// Local momentary hold switch for Rubber / Brake / Warp inside Dynamics card
class RackHoldButton : public juce::TextButton
{
public:
    explicit RackHoldButton (const juce::String& txt) : juce::TextButton (txt)
    {
        setClickingTogglesState (false);
        configureActionButton (*this);
        getProperties().set ("chickletHasLed", true);
        getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        getProperties().set ("chickletLedOn", false);
        setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    }

    ~RackHoldButton() override
    {
        if (held && onHoldChanged != nullptr)
            onHoldChanged (false);
    }

    std::function<void (bool)> onHoldChanged;

    void setHeld (bool shouldBeHeld)
    {
        if (held == shouldBeHeld)
            return;
        held = shouldBeHeld;
        getProperties().set ("chickletLedOn", held);
        setColour (juce::TextButton::textColourOffId, juce::Colour (held ? kTextPrimary : kTextSecond));
        if (onHoldChanged != nullptr)
            onHoldChanged (held);
        repaint();
    }

    bool isHeld() const noexcept { return held; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu())
            setHeld (true);
        juce::TextButton::mouseDown (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        setHeld (false);
        juce::TextButton::mouseUp (e);
    }

    void visibilityChanged() override
    {
        if (! isShowing())
            setHeld (false);
    }

private:
    bool held = false;
};
} // namespace

//==============================================================================
// RackCard: Framed Braun/Dieter Rams hardware module card with live active LED
//==============================================================================
class ToneModView::RackCard : public juce::Component
{
public:
    RackCard (MegaDelayEditor& ed, MegaDelayProcessor& p, const juce::String& cardTitle, std::function<bool()> activeFn)
        : editor (ed), proc (p), title (cardTitle), isActiveFn (std::move (activeFn))
    {
    }

    void addSlider (const juce::String& labelText, const juce::String& paramId, ValFmt fmt, const juce::String& tooltip)
    {
        auto lbl = std::make_unique<juce::Label> (juce::String{}, labelText);
        configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (*lbl);

        auto sl = std::make_unique<juce::Slider>();
        addAndMakeVisible (*sl);
        configureLinearSlider (*sl, juce::Slider::LinearHorizontal, 56, 20);
        sl->setTooltip (tooltip);
        sl->getProperties().set ("clapParamId", paramId);
        auto att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.getAPVTS(), paramId, *sl);
        applySliderFormatting (*sl, fmt);
        editor.registerMidiLearnTarget (*sl, paramId);

        Row r;
        r.kind = Row::Kind::SingleControl;
        r.label = lbl.get();
        r.control = sl.get();
        rows.push_back (r);

        ownedLabels.push_back (std::move (lbl));
        ownedSliders.push_back (std::move (sl));
        sliderAtts.push_back (std::move (att));
    }

    void addChoice (const juce::String& labelText, const juce::String& paramId, const juce::String& tooltip)
    {
        auto lbl = std::make_unique<juce::Label> (juce::String{}, labelText);
        configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (*lbl);

        juce::StringArray items;
        if (auto* param = proc.getAPVTS().getParameter (paramId))
            items = param->getAllValueStrings();
        if (items.isEmpty())
            items.add ("Off");

        auto box = std::make_unique<juce::ComboBox>();
        addAndMakeVisible (*box);
        configureVfdComboBox (*box, items, tooltip);
        auto att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.getAPVTS(), paramId, *box);
        editor.registerMidiLearnTarget (*box, paramId);

        Row r;
        r.kind = Row::Kind::SingleControl;
        r.label = lbl.get();
        r.control = box.get();
        rows.push_back (r);

        ownedLabels.push_back (std::move (lbl));
        ownedCombos.push_back (std::move (box));
        comboAtts.push_back (std::move (att));
    }

    struct ToggleSpec
    {
        juce::String text;
        juce::String paramId;
        juce::String tooltip;
        juce::uint32 ledColour = 0; // 0 -> kAccentGreen
    };

    void addToggleRow (const juce::String& rowLabel, std::initializer_list<ToggleSpec> specs)
    {
        Row r;
        r.kind = Row::Kind::ButtonRow;
        if (rowLabel.isNotEmpty())
        {
            auto lbl = std::make_unique<juce::Label> (juce::String{}, rowLabel);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (*lbl);
            r.label = lbl.get();
            ownedLabels.push_back (std::move (lbl));
        }

        for (const auto& sp : specs)
        {
            auto btn = std::make_unique<juce::TextButton> (sp.text);
            configureToggleTextButton (*btn, sp.ledColour != 0 ? juce::Colour (sp.ledColour) : juce::Colour (kAccentGreen));
            btn->setTooltip (sp.tooltip);
            addAndMakeVisible (*btn);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.getAPVTS(), sp.paramId, *btn);
            editor.registerMidiLearnTarget (*btn, sp.paramId);
            r.buttons.push_back (btn.get());
            ownedButtons.push_back (std::move (btn));
            buttonAtts.push_back (std::move (att));
        }
        rows.push_back (std::move (r));
    }

    struct ActionSpec
    {
        juce::String text;
        juce::String tooltip;
        std::function<void()> onClick;
        bool hasLed = false;
        juce::Button** outPtr = nullptr;
    };

    void addActionRow (const juce::String& rowLabel, std::initializer_list<ActionSpec> specs)
    {
        Row r;
        r.kind = Row::Kind::ButtonRow;
        if (rowLabel.isNotEmpty())
        {
            auto lbl = std::make_unique<juce::Label> (juce::String{}, rowLabel);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (*lbl);
            r.label = lbl.get();
            ownedLabels.push_back (std::move (lbl));
        }

        for (const auto& sp : specs)
        {
            auto btn = std::make_unique<juce::TextButton> (sp.text);
            configureActionButton (*btn);
            if (sp.hasLed)
            {
                btn->getProperties().set ("chickletHasLed", true);
                btn->getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
                btn->getProperties().set ("chickletLedOn", false);
            }
            btn->setTooltip (sp.tooltip);
            btn->onClick = sp.onClick;
            addAndMakeVisible (*btn);
            if (sp.outPtr != nullptr)
                *sp.outPtr = btn.get();
            r.buttons.push_back (btn.get());
            ownedButtons.push_back (std::move (btn));
        }
        rows.push_back (std::move (r));
    }

    void addHoldRow (std::function<void()>& outReleaseFn)
    {
        auto lbl = std::make_unique<juce::Label> (juce::String{}, "Hold");
        configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (*lbl);

        auto rub = std::make_unique<RackHoldButton> ("Rubber");
        rub->setTooltip ("Hold octave glide");
        rub->onHoldChanged = [this] (bool h) { proc.setMomentaryRubber (h); };
        addAndMakeVisible (*rub);
        editor.registerMidiLearnTarget (*rub, "__rubber");

        auto brk = std::make_unique<RackHoldButton> ("Brake");
        brk->setTooltip ("Hold tape brake");
        brk->onHoldChanged = [this] (bool h) { proc.setMomentaryBrake (h); };
        addAndMakeVisible (*brk);
        editor.registerMidiLearnTarget (*brk, "__brake");

        auto wrp = std::make_unique<RackHoldButton> ("Warp");
        wrp->setTooltip ("Hold feedback warp");
        wrp->onHoldChanged = [this] (bool h) { proc.setMomentaryWarp (h); };
        addAndMakeVisible (*wrp);
        editor.registerMidiLearnTarget (*wrp, "__warp");

        auto* rubPtr = rub.get();
        auto* brkPtr = brk.get();
        auto* wrpPtr = wrp.get();
        outReleaseFn = [rubPtr, brkPtr, wrpPtr]
        {
            rubPtr->setHeld (false);
            brkPtr->setHeld (false);
            wrpPtr->setHeld (false);
        };

        Row r;
        r.kind = Row::Kind::ButtonRow;
        r.label = lbl.get();
        r.buttons = { rubPtr, brkPtr, wrpPtr };
        rows.push_back (std::move (r));

        ownedLabels.push_back (std::move (lbl));
        ownedHoldBtns.push_back (std::move (rub));
        ownedHoldBtns.push_back (std::move (brk));
        ownedHoldBtns.push_back (std::move (wrp));
    }

    void addMorphRow (juce::Button** outA, juce::Button** outB)
    {
        auto lbl = std::make_unique<juce::Label> (juce::String{}, "Morph A/B");
        configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (*lbl);

        auto btnA = std::make_unique<juce::TextButton> ("Set A");
        configureActionButton (*btnA);
        btnA->getProperties().set ("chickletHasLed", true);
        btnA->getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
        btnA->getProperties().set ("chickletLedOn", proc.hasMorphSnapshot (0));
        btnA->setTooltip ("Store snapshot A");
        btnA->onClick = [this, b = btnA.get()]
        {
            proc.captureMorphSnapshot (0);
            b->getProperties().set ("chickletLedOn", true);
            b->repaint();
        };
        addAndMakeVisible (*btnA);

        auto sl = std::make_unique<juce::Slider>();
        addAndMakeVisible (*sl);
        configureLinearSlider (*sl, juce::Slider::LinearHorizontal, 50, 20);
        sl->setTooltip ("Morph A to B");
        sl->getProperties().set ("clapParamId", "abMorph");
        auto att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.getAPVTS(), "abMorph", *sl);
        configurePercentSliderFormatting (*sl);
        editor.registerMidiLearnTarget (*sl, "abMorph");

        auto btnB = std::make_unique<juce::TextButton> ("Set B");
        configureActionButton (*btnB);
        btnB->getProperties().set ("chickletHasLed", true);
        btnB->getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
        btnB->getProperties().set ("chickletLedOn", proc.hasMorphSnapshot (1));
        btnB->setTooltip ("Store snapshot B");
        btnB->onClick = [this, b = btnB.get()]
        {
            proc.captureMorphSnapshot (1);
            b->getProperties().set ("chickletLedOn", true);
            b->repaint();
        };
        addAndMakeVisible (*btnB);

        if (outA != nullptr) *outA = btnA.get();
        if (outB != nullptr) *outB = btnB.get();

        Row r;
        r.kind = Row::Kind::MorphRow;
        r.label = lbl.get();
        r.control = sl.get();
        r.buttons = { btnA.get(), btnB.get() };
        rows.push_back (std::move (r));

        ownedLabels.push_back (std::move (lbl));
        ownedSliders.push_back (std::move (sl));
        sliderAtts.push_back (std::move (att));
        ownedButtons.push_back (std::move (btnA));
        ownedButtons.push_back (std::move (btnB));
    }

    void addDuckSlider (std::function<void (float)>& outGrUpdater)
    {
        addSlider ("Ducking", "duck", ValFmt::Percent, "Dynamic ducking amount");
        duckSliderRowIndex = static_cast<int> (rows.size()) - 1;
        outGrUpdater = [this] (float grDb)
        {
            if (std::abs (grDb - duckGrDb) > 0.08f)
            {
                duckGrDb = grDb;
                repaint();
            }
        };
    }

    void addDivider (const juce::String& sectionTitle)
    {
        auto lbl = std::make_unique<juce::Label> (juce::String{}, sectionTitle.toUpperCase());
        configureSmallLabel (*lbl, juce::Justification::centredLeft, 8.8f, juce::Colour (kAccentGreen));
        lbl->setFont (uiFont (8.8f, true));
        addAndMakeVisible (*lbl);

        Row r;
        r.kind = Row::Kind::SectionSubheader;
        r.label = lbl.get();
        rows.push_back (std::move (r));
        ownedLabels.push_back (std::move (lbl));
    }

    int getPreferredHeight() const noexcept
    {
        int h = 34; // header + padding
        for (const auto& r : rows)
            h += (r.kind == Row::Kind::SectionSubheader) ? 18 : 26;
        return h + 6;
    }

    void refreshActiveLed()
    {
        const bool nowActive = isActiveFn != nullptr && isActiveFn();
        if (nowActive != cachedActive)
        {
            cachedActive = nowActive;
            repaint (0, 0, getWidth(), 28);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (kBgSurface));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (juce::Colour (kTopHighlight));
        g.drawHorizontalLine (1, b.getX() + 3.0f, b.getRight() - 3.0f);
        g.setColour (juce::Colour (cachedActive ? kAccentGreen : kBorderHair).withAlpha (cachedActive ? 0.55f : 1.0f));
        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);

        // Header bar with live active-stage LED
        drawHardwareLed (g, { 15.0f, 14.0f }, 4.2f, cachedActive, juce::Colour (kAccentGreen));
        g.setFont (uiFont (10.5f, true));
        g.setColour (juce::Colour (cachedActive ? kTextPrimary : kTextSecond));
        g.drawText (title.toUpperCase(), 26, 4, getWidth() - 34, 20, juce::Justification::centredLeft, false);

        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (26, 8.0f, b.getRight() - 8.0f);

        // Live ducking GR meter strip directly under Ducking slider
        if (duckSliderRowIndex >= 0 && duckSliderRowIndex < static_cast<int> (rows.size()))
        {
            if (auto* sl = rows[static_cast<size_t> (duckSliderRowIndex)].control)
            {
                const auto sb = sl->getBounds().toFloat();
                const juce::Rectangle<float> bar (sb.getX() + 4.0f, sb.getBottom() - 2.0f,
                                                  juce::jmax (24.0f, sb.getWidth() - 56.0f), 2.5f);
                g.setColour (juce::Colour (kSlotWell));
                g.fillRoundedRectangle (bar, 1.0f);
                if (duckGrDb > 0.05f)
                {
                    const float frac = juce::jlimit (0.0f, 1.0f, duckGrDb / 18.0f);
                    g.setColour (juce::Colour (kSoloAmber));
                    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 1.0f);
                }
            }
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 0);
        r.removeFromTop (30);

        const int lblW = juce::jlimit (74, 98, r.getWidth() / 3 - 8);
        for (auto& row : rows)
        {
            if (row.kind == Row::Kind::SectionSubheader)
            {
                r.removeFromTop (2);
                auto line = r.removeFromTop (14);
                if (row.label != nullptr)
                    row.label->setBounds (line);
                r.removeFromTop (2);
                continue;
            }

            auto line = r.removeFromTop (22);
            if (row.kind == Row::Kind::SingleControl)
            {
                if (row.label != nullptr)
                    row.label->setBounds (line.removeFromLeft (lblW));
                line.removeFromLeft (4);
                if (row.control != nullptr)
                    row.control->setBounds (line);
            }
            else if (row.kind == Row::Kind::ButtonRow)
            {
                if (row.label != nullptr)
                {
                    row.label->setBounds (line.removeFromLeft (lblW));
                    line.removeFromLeft (4);
                }
                const int n = static_cast<int> (row.buttons.size());
                if (n > 0)
                {
                    constexpr int gap = 4;
                    const int bw = (line.getWidth() - gap * (n - 1)) / n;
                    for (int i = 0; i < n; ++i)
                    {
                        row.buttons[static_cast<size_t> (i)]->setBounds (
                            (i == n - 1) ? line : line.removeFromLeft (bw));
                        if (i < n - 1)
                            line.removeFromLeft (gap);
                    }
                }
            }
            else if (row.kind == Row::Kind::MorphRow)
            {
                if (row.label != nullptr)
                    row.label->setBounds (line.removeFromLeft (lblW));
                line.removeFromLeft (4);
                if (row.buttons.size() >= 2 && row.control != nullptr)
                {
                    row.buttons[0]->setBounds (line.removeFromLeft (42));
                    line.removeFromLeft (4);
                    row.buttons[1]->setBounds (line.removeFromRight (42));
                    line.removeFromRight (4);
                    row.control->setBounds (line);
                }
            }
            r.removeFromTop (4);
        }
    }

private:
    struct Row
    {
        enum class Kind { SingleControl, ButtonRow, MorphRow, SectionSubheader };
        Kind kind = Kind::SingleControl;
        juce::Label* label = nullptr;
        juce::Component* control = nullptr;
        std::vector<juce::Component*> buttons;
    };

    MegaDelayEditor& editor;
    MegaDelayProcessor& proc;
    juce::String title;
    std::function<bool()> isActiveFn;
    bool cachedActive = false;
    int duckSliderRowIndex = -1;
    float duckGrDb = 0.0f;

    std::vector<Row> rows;
    std::vector<std::unique_ptr<juce::Label>> ownedLabels;
    std::vector<std::unique_ptr<juce::Slider>> ownedSliders;
    std::vector<std::unique_ptr<juce::ComboBox>> ownedCombos;
    std::vector<std::unique_ptr<juce::TextButton>> ownedButtons;
    std::vector<std::unique_ptr<RackHoldButton>> ownedHoldBtns;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;
};

//==============================================================================
// PageCanvas: Multi-column responsive rack grid inside Viewport
//==============================================================================
class ToneModView::PageCanvas : public juce::Component
{
public:
    explicit PageCanvas (int preferredColumns) : prefCols (preferredColumns) {}

    RackCard* addCard (std::unique_ptr<RackCard> card)
    {
        auto* raw = card.get();
        addAndMakeVisible (*raw);
        cards.push_back (std::move (card));
        return raw;
    }

    void refreshLeds()
    {
        for (auto& c : cards)
            c->refreshActiveLed();
    }

    int layoutForWidth (int totalW)
    {
        if (cards.empty() || totalW <= 0)
            return 200;

        const int cols = (totalW < 760) ? 1 : ((totalW < 1040) ? juce::jmin (2, prefCols) : prefCols);
        constexpr int pad = 8;
        constexpr int gap = 8;
        const int colW = juce::jmax (220, (totalW - pad * 2 - gap * (cols - 1)) / cols);

        const int numCards = static_cast<int> (cards.size());
        const int numRows = (numCards + cols - 1) / cols;
        int y = pad;

        for (int row = 0; row < numRows; ++row)
        {
            int rowH = 0;
            for (int col = 0; col < cols; ++col)
            {
                const int idx = row * cols + col;
                if (idx < numCards)
                    rowH = juce::jmax (rowH, cards[static_cast<size_t> (idx)]->getPreferredHeight());
            }
            for (int col = 0; col < cols; ++col)
            {
                const int idx = row * cols + col;
                if (idx < numCards)
                    cards[static_cast<size_t> (idx)]->setBounds (pad + col * (colW + gap), y, colW, rowH);
            }
            y += rowH + gap;
        }
        return y;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgWindow));
    }

private:
    int prefCols = 2;
    std::vector<std::unique_ptr<RackCard>> cards;
};

//==============================================================================
// ToneModView
//==============================================================================
ToneModView::ToneModView (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor)
    : editor (ownerEditor), proc (processor)
{
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
}

ToneModView::~ToneModView()
{
    releaseMomentarySwitches();
    viewport.setViewedComponent (nullptr, false);
    for (auto& p : pages)
        if (p != nullptr)
            p->setLookAndFeel (nullptr);
}

void ToneModView::buildContent()
{
    if (pages[0] != nullptr)
        return;

    auto* lf = &getLookAndFeel();
    pages[0] = std::make_unique<PageCanvas> (2);
    pages[1] = std::make_unique<PageCanvas> (3);
    pages[2] = std::make_unique<PageCanvas> (3);
    pages[3] = std::make_unique<PageCanvas> (3);

    for (auto& p : pages)
        p->setLookAndFeel (lf);

    buildCorePage (*pages[0]);
    buildTapeSpacePage (*pages[1]);
    buildModPitchPage (*pages[2]);
    buildMemoryLabPage (*pages[3]);

    setActiveTab (0);
    refreshLiveState();
}

void ToneModView::lookAndFeelChanged()
{
    auto* lf = &getLookAndFeel();
    for (auto& p : pages)
        if (p != nullptr)
            p->setLookAndFeel (lf);
}

void ToneModView::buildCorePage (PageCanvas& page)
{
    // Card 1: Grid & Tap Shape
    auto* grid = page.addCard (std::make_unique<RackCard> (editor, proc, "Grid & Shape", [this]
    {
        return readRawInt (proc, "spacingMode") != 0
            || std::abs (readRaw (proc, "taper")) > 0.01f
            || std::abs (readRaw (proc, "drag")) > 0.01f
            || proc.hasActiveTapShapeSettings();
    }));
    grid->addChoice ("Grid", "spacingMode", "Tap rhythm spacing");
    grid->addSlider ("Taper", "taper", ValFmt::SignedPercent, "Tap level taper");
    grid->addSlider ("Drag", "drag", ValFmt::Percent, "Compress taps together");
    grid->addSlider ("Spread", "tapSpread", ValFmt::FactorX, "Tap time spread");
    grid->addSlider ("Skew", "tapSkew", ValFmt::SignedPercent, "Tap timing skew");
    grid->addSlider ("Random", "tapRandom", ValFmt::Percent, "Tap timing jitter");
    grid->addSlider ("Swing", "grooveSwing", ValFmt::SignedPercent, "Groove swing amount");
    grid->addSlider ("Feel", "grooveFeel", ValFmt::SignedPercent, "Push or pull");
    grid->addChoice ("Accent", "accentCurve", "Tap accent curve");
    grid->addSlider ("Depth", "accentDepth", ValFmt::Percent, "Accent curve depth");

    // Card 2: Preamp & DAC (+ consolidated BBD Stages & Fuzz)
    auto* color = page.addCard (std::make_unique<RackCard> (editor, proc, "Preamp & DAC", [this]
    {
        return readRawInt (proc, "preampModel") != 0
            || readRaw (proc, "preampDrive") > 0.01f
            || readRaw (proc, "inputSwell") > 0.01f
            || readRawInt (proc, "dacModel") != 0
            || readRawInt (proc, "clockMult") != 0
            || readRawInt (proc, "eraMode", 0) != 0
            || readRawInt (proc, "bbdStages") != 0
            || readRaw (proc, "bbdClockBleed") > 0.01f
            || readRaw (proc, "companderOn") > 0.5f
            || readRaw (proc, "masterFuzz") > 0.01f
            || readRaw (proc, "hqMode") > 0.5f;
    }));
    color->addChoice ("Preamp", "preampModel", "Analog preamp model");
    color->addSlider ("Drive", "preampDrive", ValFmt::Percent, "Preamp drive amount");
    color->addSlider ("Swell", "inputSwell", ValFmt::Percent, "Input auto swell");
    color->addChoice ("DAC", "dacModel", "Delay clock voicing");
    color->addChoice ("Clock", "clockMult", "Clock rate multiplier");
    color->addChoice ("Era", "eraMode", "Past present future");
    color->addDivider ("BBD & Output Stage");
    color->addChoice ("BBD Stages", "bbdStages", "Bucket brigade length");
    color->addSlider ("Clock Bleed", "bbdClockBleed", ValFmt::Percent, "BBD clock whine");
    color->addSlider ("Master Fuzz", "masterFuzz", ValFmt::Percent, "Post sum fuzz");
    color->addToggleRow ("Options", {
        { "BBD AA", "bbdAaBypass", "Bypass BBD filter", kSoloAmber },
        { "Compand", "companderOn", "Vintage analog compander" },
        { "HQ 2x", "hqMode", "2x oversampled saturation" }
    });

    // Card 3: Dynamics & Timing
    auto* dyn = page.addCard (std::make_unique<RackCard> (editor, proc, "Dynamics & Timing", [this]
    {
        return readRaw (proc, "duck") > 0.01f
            || readRaw (proc, "fbComp") > 0.5f
            || readRaw (proc, "freeze") > 0.5f
            || readRaw (proc, "delayOff") > 0.5f
            || proc.hasActiveTempoSettings();
    }));
    dyn->addDuckSlider (updateDuckGrFn);
    dyn->addToggleRow ("Duck", {
        { "Sidechain", "sidechainExt", "External sidechain key" },
        { "Mid Focus", "duckMidFocus", "Vocal band ducking" },
        { "FB Comp", "fbComp", "Feedback loop compressor" }
    });
    dyn->addToggleRow ("Transport", {
        { "Freeze", "freeze", "Freeze delay buffer", kSoloAmber },
        { "Delay Off", "delayOff", "Zero delay multi-FX" },
        { "Tempo Sync", "tempoSync", "Lock host BPM" }
    });
    dyn->addHoldRow (releaseMomentaryFn);
    dyn->addChoice ("Tap Mode", "tapTempoMode", "Tap tempo scope");
    dyn->addChoice ("Time Mode", "timeChangeMode", "Tape pitch or fade");
    dyn->addSlider ("Delay Slew", "delaySlewMs", ValFmt::Ms, "Delay glide time");
    dyn->addSlider ("Glide Slew", "rubberSlewMs", ValFmt::Ms, "Octave glide speed");
    dyn->addActionRow ("Scale Time", {
        { "Time 1/2x", "Halve delay time", [this] { proc.scaleBaseTimeByFactor (0.5f); } },
        { "Time 2x", "Double delay time", [this] { proc.scaleBaseTimeByFactor (2.0f); } }
    });

    // Card 4: Output, Stereo & Macros
    auto* out = page.addCard (std::make_unique<RackCard> (editor, proc, "Output, Stereo & Macros", [this]
    {
        return std::abs (readRaw (proc, "outGainDb")) > 0.05f
            || readRaw (proc, "bassMonoHz") > 1.0f
            || readRawInt (proc, "stereoMode") != 0
            || std::abs (readRaw (proc, "stereoWidth", 1.0f) - 1.0f) > 0.02f
            || std::abs (readRaw (proc, "stereoRatio", 1.0f) - 1.0f) > 0.01f
            || readRaw (proc, "stereoSpreadMs") > 0.1f
            || readRawInt (proc, "xoverMode") != 0
            || readRaw (proc, "vstMacro") > 0.01f
            || proc.hasActiveGlobalInserts();
    }));
    out->addSlider ("Output Trim", "outGainDb", ValFmt::Db, "Master output gain");
    out->addSlider ("Bass Mono", "bassMonoHz", ValFmt::Hz, "Mono below frequency");
    out->addChoice ("Stereo", "stereoMode", "Stereo delay matrix");
    out->addSlider ("Width", "stereoWidth", ValFmt::WidthPercent, "Stereo field width");
    out->addSlider ("R/L Ratio", "stereoRatio", ValFmt::FactorX, "Right delay ratio");
    out->addSlider ("Haas Spread", "stereoSpreadMs", ValFmt::Ms, "Right channel offset");
    out->addChoice ("Crossover", "xoverMode", "Crossover band split");
    out->addSlider ("Split Freq", "xoverFreq", ValFmt::Hz, "Crossover frequency");
    out->addDivider ("Macros & Routing");
    out->addSlider ("VST Macro", "vstMacro", ValFmt::Percent, "Escalating VST macro");
    out->addMorphRow (&snapABtnPtr, &snapBBtnPtr);
    out->addActionRow ("Quick", {
        { "Map Macro...", "Map VST macro", [this] { editor.showGlobalMacroMapCallout(); }, true, &macroMapBtnPtr },
        { "Global Inserts...", "Global insert slots", [this] { editor.showGlobalInsertsCallout(); }, true, &globalInsBtnPtr }
    });
}

void ToneModView::buildTapeSpacePage (PageCanvas& page)
{
    // Card 1: Tape Wear & Degrade
    auto* wear = page.addCard (std::make_unique<RackCard> (editor, proc, "Tape Wear", [this]
    {
        return proc.hasActiveWearSettings()
            || readRaw (proc, "tapeDropouts") > 0.01f
            || readRaw (proc, "tapeDust") > 0.01f
            || readRaw (proc, "overdubWear") > 0.01f
            || readRaw (proc, "motorInertia") > 0.01f
            || readRaw (proc, "brokenTapAmt") > 0.01f;
    }));
    wear->addSlider ("Tape Age", "tapeAge", ValFmt::Percent, "Tape oxide aging");
    wear->addSlider ("Drive Noise", "driveNoise", ValFmt::Percent, "Preamp analog hiss");
    wear->addSlider ("Dropouts", "tapeDropouts", ValFmt::Percent, "Random oxide dropouts");
    wear->addSlider ("Oxide Dust", "tapeDust", ValFmt::Percent, "Tape dust crackle");
    wear->addSlider ("Overdub Wear", "overdubWear", ValFmt::Percent, "Per pass degradation");
    wear->addSlider ("Motor Inertia", "motorInertia", ValFmt::Percent, "Transport flywheel lag");
    wear->addSlider ("VHS Scrape", "vhsScrape", ValFmt::Percent, "Videotape scrape flutter");
    wear->addSlider ("Burned Oxide", "burnTape", ValFmt::Percent, "Burned oxide gate");
    wear->addSlider ("Rev Tremolo", "revTremAmt", ValFmt::Percent, "Reverse gain tremolo");
    wear->addSlider ("Splice Click", "spliceClick", ValFmt::Percent, "Tape loop click");
    wear->addSlider ("Clock Degrade", "degradeAmt", ValFmt::Percent, "Sample rate degrade");
    wear->addSlider ("Bit Crush", "bitCrushBits", ValFmt::Bits, "Bit depth reduction");
    wear->addSlider ("Broken Tap", "brokenTapAmt", ValFmt::Percent, "Aged tap loss");

    // Card 2: Studio Tape & ADT (consolidated Satin Tape + Abbey Road ADT + Cooper Waveguide)
    auto* studio = page.addCard (std::make_unique<RackCard> (editor, proc, "Studio Tape & ADT", [this]
    {
        return readRawInt (proc, "satinIps") != 0
            || std::abs (readRaw (proc, "satinAzimuthMs")) > 0.01f
            || readRaw (proc, "satinCrosstalk") > 0.01f
            || readRaw (proc, "satinDolbyA") > 0.5f
            || readRaw (proc, "adtEnable") > 0.5f
            || (readRawInt (proc, "cooperMode") > 0 && readRaw (proc, "cooperMix") > 0.01f)
            || readRawInt (proc, "loopTopology") != 0;
    }));
    studio->addChoice ("Deck Speed", "satinIps", "Studio tape speed");
    studio->addSlider ("Azimuth", "satinAzimuthMs", ValFmt::Ms, "Head azimuth skew");
    studio->addSlider ("Crosstalk", "satinCrosstalk", ValFmt::Percent, "Stereo head bleed");
    studio->addToggleRow ("Studio", {
        { "A-Type Air", "satinDolbyA", "High band exciter" },
        { "Reel ADT", "adtEnable", "Lookahead tape doubletrack" }
    });
    studio->addSlider ("ADT Offset", "adtOffsetMs", ValFmt::Ms, "ADT time offset");
    studio->addSlider ("ADT Rate", "adtRateHz", ValFmt::LfoHz, "ADT varispeed rate");
    studio->addSlider ("ADT Depth", "adtDepth", ValFmt::Percent, "ADT varispeed depth");
    studio->addSlider ("Chamber EQ", "steedEqAmt", ValFmt::Percent, "Presence band EQ");
    studio->addDivider ("Acoustic Waveguide");
    studio->addChoice ("Pipe Mode", "cooperMode", "Acoustic tube length");
    studio->addSlider ("Pipe Mix", "cooperMix", ValFmt::Percent, "Acoustic tube blend");
    studio->addChoice ("FX Loop", "loopTopology", "Insert loop topology");

    // Card 3: Tone, Diffusion & Spring
    auto* space = page.addCard (std::make_unique<RackCard> (editor, proc, "Tone & Space", [this]
    {
        return proc.hasActiveToneSettings()
            || readRaw (proc, "echoDensity") > 0.01f
            || (readRawInt (proc, "springMode") > 0 && readRaw (proc, "springAmt") > 0.01f)
            || readRaw (proc, "tubeEnsembleAmt") > 0.01f
            || readRaw (proc, "ghostAmt") > 0.01f
            || readRaw (proc, "magicAmt") > 0.01f;
    }));
    space->addSlider ("Tilt EQ", "tiltEqDb", ValFmt::Db, "Warm dark tilt");
    space->addSlider ("FB EQ Freq", "fbEqFreq", ValFmt::Hz, "Feedback EQ frequency");
    space->addSlider ("FB EQ Q", "fbEqQ", ValFmt::Auto, "Feedback EQ resonance");
    space->addSlider ("FB EQ Gain", "fbEqGainDb", ValFmt::Db, "Feedback EQ boost");
    space->addSlider ("FB Polarity", "fbPolarity", ValFmt::SignedPercent, "Feedback phase polarity");
    space->addSlider ("Cross FB", "crossFeedback", ValFmt::Percent, "Stereo cross feedback");
    space->addDivider ("Diffusion & Spring");
    space->addSlider ("Density", "echoDensity", ValFmt::Percent, "Diffusion FDN wash");
    space->addSlider ("Diff Size", "diffSize", ValFmt::FactorX, "Diffuser room size");
    space->addSlider ("Diff Rate", "diffModRate", ValFmt::LfoHz, "Diffuser mod rate");
    space->addSlider ("Diff Depth", "diffModDepth", ValFmt::Percent, "Diffuser mod depth");
    space->addChoice ("Spring Tank", "springMode", "Pre or post spring");
    space->addSlider ("Spring Mix", "springAmt", ValFmt::Percent, "Spring dispersion mix");
    space->addSlider ("Tube Ens", "tubeEnsembleAmt", ValFmt::Percent, "Sub oscillator ensemble");
    space->addSlider ("Slurm Smear", "slurmAmt", ValFmt::Percent, "Allpass transient smear");
    space->addSlider ("Ghost Wash", "ghostAmt", ValFmt::Percent, "Detuned feedback cloud");
    space->addSlider ("Halo Magic", "magicAmt", ValFmt::Percent, "Diffuse halo shimmer");
    space->addChoice ("Wet Phase", "wetPhaseMode", "Wet stereo polarity");
}

void ToneModView::buildModPitchPage (PageCanvas& page)
{
    // Card 1: Clock Modulation
    auto* clk = page.addCard (std::make_unique<RackCard> (editor, proc, "Clock Mod", [this]
    {
        return proc.hasActiveClockModSettings()
            || readRawInt (proc, "leftClockDiv", 3) != 3
            || readRawInt (proc, "rightClockDiv", 3) != 3;
    }));
    clk->addChoice ("Wave", "clockModWave", "Clock modulation wave");
    clk->addSlider ("Shape", "clockModShape", ValFmt::Percent, "Waveform symmetry skew");
    clk->addSlider ("Rate", "clockModRate", ValFmt::LfoHz, "Clock modulation rate");
    clk->addSlider ("Depth", "clockModDepth", ValFmt::Percent, "Clock modulation depth");
    clk->addSlider ("Stereo Phase", "clockModStereoPhase", ValFmt::Deg, "L/R phase offset");
    clk->addSlider ("Rand Ratio", "clockModRand", ValFmt::Percent, "Random walk blend");
    clk->addSlider ("Glide", "clockModGlide", ValFmt::Ms, "Random step slew");
    clk->addChoice ("OverMod", "overModScale", "Extreme depth multiplier");
    clk->addSlider ("VCO Factor", "vcoFactor", ValFmt::FactorX, "VCO clock scaling");
    clk->addSlider ("Self-FM", "selfFmAmt", ValFmt::Percent, "Audio rate FM");
    clk->addChoice ("Left Div", "leftClockDiv", "Left clock divider");
    clk->addChoice ("Right Div", "rightClockDiv", "Right clock divider");

    // Card 2: Sweep, AutoPan & Spectral Mod
    auto* motion = page.addCard (std::make_unique<RackCard> (editor, proc, "Sweep & Motion", [this]
    {
        return readRaw (proc, "sweepDepth") > 0.01f
            || readRaw (proc, "autopanDepth") > 0.01f
            || readRaw (proc, "recPanAmt") > 0.01f
            || readRaw (proc, "envFollowDepth") > 0.01f
            || readRaw (proc, "envWarpAmt") > 0.01f
            || (readRawInt (proc, "spectralModMode") > 0 && readRaw (proc, "spectralModDepth") > 0.01f)
            || (readRawInt (proc, "psModMode") > 0 && readRaw (proc, "psModDepth") > 0.01f);
    }));
    motion->addSlider ("Sweep Rate", "sweepRateHz", ValFmt::LfoHz, "Filter sweep speed");
    motion->addSlider ("Sweep Depth", "sweepDepth", ValFmt::Percent, "Filter sweep range");
    motion->addSlider ("AutoPan Rate", "autopanRateHz", ValFmt::LfoHz, "Stereo autopan rate");
    motion->addSlider ("AutoPan Depth", "autopanDepth", ValFmt::Percent, "Stereo autopan depth");
    motion->addSlider ("Rec Pan", "recPanAmt", ValFmt::Percent, "Recursive feedback pan");
    motion->addChoice ("Env Target", "envFollowTarget", "Envelope follower target");
    motion->addSlider ("Env Depth", "envFollowDepth", ValFmt::SignedPercent, "Envelope follower depth");
    motion->addSlider ("Tape Warp", "envWarpAmt", ValFmt::Percent, "Envelope pitch warp");
    motion->addSlider ("Warp Thresh", "envWarpThresh", ValFmt::Percent, "Warp trigger level");
    motion->addToggleRow ("Warp", { { "Runaway", "envWarpRunaway", "Unbounded envelope warp", kSoloAmber } });
    motion->addDivider ("Spectral & P/S Mod");
    motion->addChoice ("Spectral", "spectralModMode", "Dimension flange barberpole");
    motion->addSlider ("Spec Rate", "spectralModRate", ValFmt::LfoHz, "Spectral mod speed");
    motion->addSlider ("Spec Depth", "spectralModDepth", ValFmt::Percent, "Spectral mod depth");
    motion->addSlider ("Spec FB", "spectralModFb", ValFmt::Percent, "Spectral feedback resonance");
    motion->addChoice ("P/S Morph", "psModMode", "Parallel serial LFO");
    motion->addSlider ("P/S Rate", "psModRateHz", ValFmt::LfoHz, "P/S morph rate");
    motion->addSlider ("P/S Depth", "psModDepth", ValFmt::Percent, "P/S morph depth");

    // Card 3: Pitch, Harmony & Karplus Comb
    auto* pitch = page.addCard (std::make_unique<RackCard> (editor, proc, "Pitch & Comb", [this]
    {
        return proc.hasActiveHarmonySettings()
            || proc.hasActiveSpectralFxSettings()
            || readRawInt (proc, "playheadPitchMode") != 0
            || readRaw (proc, "combEnable") > 0.5f
            || (readRawInt (proc, "tapPitchResMode") > 0 && readRaw (proc, "tapPitchResMix") > 0.01f)
            || readRaw (proc, "echorecSwellAmt") > 0.01f
            || readRaw (proc, "netWarpAmt") > 0.01f
            || readRaw (proc, "mashAmount") > 0.01f;
    }));
    pitch->addChoice ("Pitch Mode", "playheadPitchMode", "Pitch shifter algorithm");
    pitch->addChoice ("Scale", "scaleMode", "Diatonic harmony scale");
    pitch->addChoice ("Root", "scaleRoot", "Harmony scale root");
    pitch->addSlider ("Sub -1 Oct", "octSubMix", ValFmt::Percent, "Sub octave mix");
    pitch->addSlider ("Shimmer +1", "octUp1Mix", ValFmt::Percent, "Octave up shimmer");
    pitch->addSlider ("Shimmer +2", "octUp2Mix", ValFmt::Percent, "Two octave shimmer");
    pitch->addChoice ("Freq Shift", "freqShiftMode", "Hilbert shifter mode");
    pitch->addSlider ("Shift Hz", "freqShiftHz", ValFmt::LfoHz, "Linear frequency shift");
    pitch->addSlider ("Shift Mix", "freqShiftMix", ValFmt::Percent, "Frequency shift blend");
    pitch->addSlider ("Ghost Detune", "ghostDetuneHz", ValFmt::LfoHz, "Ghost linear detune");
    pitch->addDivider ("Karplus Comb & Tap Bank");
    pitch->addToggleRow ("Karplus", { { "Comb On", "combEnable", "1V/Oct Karplus comb" } });
    pitch->addSlider ("Comb Note", "combMidiNote", ValFmt::MidiNote, "Comb tuning note");
    pitch->addSlider ("Comb Decay", "combDecay", ValFmt::Percent, "Comb string decay");
    pitch->addSlider ("Comb Color", "combColor", ValFmt::Percent, "Comb loop brightness");
    pitch->addSlider ("Glimmer", "combGlimmer", ValFmt::Percent, "Octave harmonic feedback");
    pitch->addSlider ("Modal Bank", "combModalAmt", ValFmt::Percent, "Modal chord resonators");
    pitch->addChoice ("Tap Res", "tapPitchResMode", "Per tap pitch bank");
    pitch->addSlider ("Res Mix", "tapPitchResMix", ValFmt::Percent, "Tap bank blend");
    pitch->addSlider ("Drum Swell", "echorecSwellAmt", ValFmt::Percent, "Magnetic drum swell");
    pitch->addSlider ("Net Warp", "netWarpAmt", ValFmt::Percent, "Warped delay network");
    pitch->addSlider ("Mash", "mashAmount", ValFmt::Percent, "Pressure chaos macro");
}

void ToneModView::buildMemoryLabPage (PageCanvas& page)
{
    // Card 1: Looper & 3-Min Rolling Memory
    auto* mem = page.addCard (std::make_unique<RackCard> (editor, proc, "Looper & Memory", [this]
    {
        return proc.hasActiveLooperSettings()
            || readRaw (proc, "memScanEnable") > 0.5f
            || readRaw (proc, "midiPitchEnable") > 0.5f
            || readRawInt (proc, "bufJumpMode") != 0;
    }));
    mem->addChoice ("Loop Mode", "freezeMode", "Freeze looper mode");
    mem->addToggleRow ("Looper", {
        { "Post-FX", "looperPostFx", "Capture after inserts" },
        { "1/2 Speed", "loopHalfSpeed", "Half speed loop" },
        { "Reverse", "loopReverse", "Reverse frozen loop" }
    });
    mem->addSlider ("S&H Thresh", "shThreshold", ValFmt::Percent, "Auto capture threshold");
    mem->addToggleRow ("Splice", {
        { "300ms Aud", "loopEditWindow", "Audition loop splice" },
        { "MIDI 1V/Oct", "midiPitchEnable", "MIDI pitch tracking" }
    });
    mem->addSlider ("Start Trim", "loopStartTrimMs", ValFmt::Ms, "Loop start trim");
    mem->addSlider ("End Trim", "loopEndTrimMs", ValFmt::Ms, "Loop end trim");
    mem->addSlider ("MIDI Note", "midiPitchNote", ValFmt::MidiNote, "Target MIDI pitch");
    mem->addSlider ("MIDI Root", "midiPitchRoot", ValFmt::MidiNote, "Unity MIDI root");
    mem->addDivider ("3-Min Rolling Memory");
    mem->addToggleRow ("History", { { "Scan On", "memScanEnable", "Record 3 minute history" } });
    mem->addSlider ("Scan Pos", "memScanPos", ValFmt::Percent, "Position in history");
    mem->addSlider ("Wander", "memScanWander", ValFmt::Percent, "Autonomous memory drift");
    mem->addSlider ("Memory Mix", "memScanMix", ValFmt::Percent, "Memory scan blend");
    mem->addChoice ("Buf Jump", "bufJumpMode", "Clocked buffer jump");
    mem->addSlider ("Jump Rate", "bufJumpRate", ValFmt::LfoHz, "Buffer jump speed");
    mem->addSlider ("Jump Prob", "bufJumpProb", ValFmt::Percent, "Buffer jump chance");

    // Card 2: Micro-Loop, Slicer & Reel Glitch
    auto* micro = page.addCard (std::make_unique<RackCard> (editor, proc, "Micro-Loop & Reel", [this]
    {
        return readRaw (proc, "microLoopMix") > 0.01f
            || readRaw (proc, "dropperProb") > 0.01f
            || readRaw (proc, "trimmerAmt") > 0.01f
            || readRaw (proc, "stretchWeaveAmt") > 0.01f
            || (readRawInt (proc, "slicerMode") > 0 && readRaw (proc, "slicerDepth") > 0.01f)
            || readRawInt (proc, "tapScannerMode") != 0
            || readRaw (proc, "cdSkipAmt") > 0.01f
            || readRaw (proc, "cmosBendAmt") > 0.01f
            || readRawInt (proc, "reelSplices", 1) > 1
            || readRaw (proc, "geneSlide") > 0.01f
            || readRaw (proc, "sparScatter") > 0.01f
            || readRawInt (proc, "ramMode") != 0
            || readRaw (proc, "halfSpeedBlur") > 0.01f
            || readRaw (proc, "dualPtChaos") > 0.01f
            || readRaw (proc, "chromaAmt") > 0.01f;
    }));
    micro->addSlider ("Micro Size", "microLoopMs", ValFmt::Ms, "Micro loop length");
    micro->addSlider ("Micro Mix", "microLoopMix", ValFmt::Percent, "Micro loop blend");
    micro->addSlider ("Dropper", "dropperProb", ValFmt::Percent, "Random silence drops");
    micro->addSlider ("Trimmer", "trimmerAmt", ValFmt::Percent, "Tail envelope chop");
    micro->addSlider ("Weave", "stretchWeaveAmt", ValFmt::Percent, "Cross tap grain weave");
    micro->addChoice ("Slicer", "slicerMode", "16 step gate pattern");
    micro->addSlider ("Slice Depth", "slicerDepth", ValFmt::Percent, "Gated slicer depth");
    micro->addSlider ("Slice Rate", "slicerRateHz", ValFmt::LfoHz, "Gated slicer speed");
    micro->addChoice ("Tap Scan", "tapScannerMode", "Sequential tap scanner");
    micro->addSlider ("Scan Rate", "tapScannerRateHz", ValFmt::LfoHz, "Tap scanner speed");
    micro->addDivider ("Circuit-Bent & Reel");
    micro->addSlider ("CD Skip", "cdSkipAmt", ValFmt::Percent, "Clocked CD stutter");
    micro->addSlider ("Skip Rate", "cdSkipRateHz", ValFmt::LfoHz, "CD skip rate");
    micro->addSlider ("CMOS Bend", "cmosBendAmt", ValFmt::Percent, "Circuit bend hash");
    micro->addSlider ("Splices", "reelSplices", ValFmt::Int, "Reel splice count");
    micro->addSlider ("Gene Size", "geneSize", ValFmt::Percent, "Microsound grain size");
    micro->addSlider ("Gene Slide", "geneSlide", ValFmt::Percent, "Position inside splice");
    micro->addSlider ("Scatter", "sparScatter", ValFmt::Percent, "Bidirectional grain scatter");
    micro->addChoice ("RAM Mode", "ramMode", "8 bit A-Law RAM");
    micro->addSlider ("RAM Scrub", "ramScrub", ValFmt::Percent, "RAM address scrub");
    micro->addSlider ("RAM Bend", "ramBend", ValFmt::Percent, "RAM bit corruption");
    micro->addSlider ("2x Blur", "halfSpeedBlur", ValFmt::Percent, "Half speed smear");
    micro->addSlider ("PT Chaos", "dualPtChaos", ValFmt::Percent, "Dual PT2399 cross mod");
    micro->addSlider ("Chroma", "chromaAmt", ValFmt::Percent, "Wavefold bitcrush color");

    // Card 3: Portals, Feedback Gate & Sequencer/Robots
    auto* route = page.addCard (std::make_unique<RackCard> (editor, proc, "Portals, Gate & Seq", [this]
    {
        return readRaw (proc, "portal0Lvl") > 0.01f
            || readRaw (proc, "portal1Lvl") > 0.01f
            || readRaw (proc, "portal2Lvl") > 0.01f
            || readRaw (proc, "fbGateThreshDb", -72.0f) > -71.5f
            || readRaw (proc, "fbReturnDelayMs") > 0.5f
            || readRawInt (proc, "seqMode") != 0
            || readRawInt (proc, "robot0Target") != 0
            || readRawInt (proc, "robot1Target") != 0
            || readRaw (proc, "metaScan") > 0.01f;
    }));
    route->addSlider ("P1 Src", "portal0Src", ValFmt::TapIndex, "Portal 1 source");
    route->addSlider ("P1 Dst", "portal0Dst", ValFmt::TapIndex, "Portal 1 destination");
    route->addSlider ("P1 Level", "portal0Lvl", ValFmt::Percent, "Portal 1 level");
    route->addSlider ("P2 Level", "portal1Lvl", ValFmt::Percent, "Portal 2 level");
    route->addSlider ("P3 Level", "portal2Lvl", ValFmt::Percent, "Portal 3 level");
    route->addDivider ("Feedback Gate & Return");
    route->addSlider ("Gate Thresh", "fbGateThreshDb", ValFmt::Db, "Feedback noise gate");
    route->addSlider ("Gate Hold", "fbGateHoldMs", ValFmt::Ms, "Feedback gate hold");
    route->addSlider ("Gate Rel", "fbGateRelMs", ValFmt::Ms, "Feedback gate release");
    route->addSlider ("Return Ms", "fbReturnDelayMs", ValFmt::Ms, "Feedback return delay");
    route->addSlider ("Return Feel", "fbReturnFeel", ValFmt::SignedPercent, "Return pocket offset");
    route->addDivider ("Sequencer & Robots");
    route->addChoice ("Seq Mode", "seqMode", "Snapshot step sequencer");
    route->addSlider ("Seq Rate", "seqRateHz", ValFmt::LfoHz, "Step sequencer speed");
    route->addSlider ("Seq Glide", "seqSmooth", ValFmt::Percent, "Step transition glide");
    route->addSlider ("Meta Scan", "metaScan", ValFmt::Percent, "Morph 4 snapshots");
    route->addChoice ("Robot 1", "robot0Target", "Robot 1 target");
    route->addChoice ("R1 Wave", "robot0Wave", "Robot 1 waveform");
    route->addSlider ("R1 Rate", "robot0Rate", ValFmt::LfoHz, "Robot 1 speed");
    route->addSlider ("R1 Depth", "robot0Depth", ValFmt::SignedPercent, "Robot 1 depth");
    route->addChoice ("Robot 2", "robot1Target", "Robot 2 target");
    route->addChoice ("R2 Wave", "robot1Wave", "Robot 2 waveform");
    route->addSlider ("R2 Rate", "robot1Rate", ValFmt::LfoHz, "Robot 2 speed");
    route->addSlider ("R2 Depth", "robot1Depth", ValFmt::SignedPercent, "Robot 2 depth");
}

void ToneModView::setActiveTab (int tabIndex)
{
    activeTab = juce::jlimit (0, kNumTabs - 1, tabIndex);
    auto* page = pages[static_cast<size_t> (activeTab)].get();
    viewport.setViewedComponent (page, false);
    resized();
    refreshLiveState();
}

bool ToneModView::isTabActiveInDsp (int tabIndex) const noexcept
{
    switch (tabIndex)
    {
        case 0: // Core
            return readRawInt (proc, "spacingMode") != 0
                || std::abs (readRaw (proc, "taper")) > 0.01f
                || std::abs (readRaw (proc, "drag")) > 0.01f
                || readRawInt (proc, "preampModel") != 0
                || readRaw (proc, "preampDrive") > 0.01f
                || readRaw (proc, "inputSwell") > 0.01f
                || readRawInt (proc, "dacModel") != 0
                || readRawInt (proc, "clockMult") != 0
                || readRawInt (proc, "eraMode", 0) != 0
                || readRawInt (proc, "bbdStages") != 0
                || readRaw (proc, "bbdClockBleed") > 0.01f
                || readRaw (proc, "companderOn") > 0.5f
                || readRaw (proc, "masterFuzz") > 0.01f
                || readRaw (proc, "hqMode") > 0.5f
                || readRaw (proc, "duck") > 0.01f
                || readRaw (proc, "fbComp") > 0.5f
                || readRaw (proc, "freeze") > 0.5f
                || readRaw (proc, "delayOff") > 0.5f
                || std::abs (readRaw (proc, "outGainDb")) > 0.05f
                || readRaw (proc, "bassMonoHz") > 1.0f
                || readRawInt (proc, "stereoMode") != 0
                || std::abs (readRaw (proc, "stereoWidth", 1.0f) - 1.0f) > 0.02f
                || readRawInt (proc, "xoverMode") != 0
                || readRaw (proc, "vstMacro") > 0.01f
                || proc.hasActiveTapShapeSettings()
                || proc.hasActiveTempoSettings();

        case 1: // Tape & Space
            return proc.hasActiveWearSettings()
                || proc.hasActiveToneSettings()
                || readRaw (proc, "tapeDropouts") > 0.01f
                || readRaw (proc, "tapeDust") > 0.01f
                || readRaw (proc, "overdubWear") > 0.01f
                || readRaw (proc, "motorInertia") > 0.01f
                || readRaw (proc, "brokenTapAmt") > 0.01f
                || readRawInt (proc, "satinIps") != 0
                || std::abs (readRaw (proc, "satinAzimuthMs")) > 0.01f
                || readRaw (proc, "satinCrosstalk") > 0.01f
                || readRaw (proc, "satinDolbyA") > 0.5f
                || readRaw (proc, "adtEnable") > 0.5f
                || (readRawInt (proc, "cooperMode") > 0 && readRaw (proc, "cooperMix") > 0.01f)
                || readRaw (proc, "echoDensity") > 0.01f
                || (readRawInt (proc, "springMode") > 0 && readRaw (proc, "springAmt") > 0.01f)
                || readRaw (proc, "tubeEnsembleAmt") > 0.01f
                || readRaw (proc, "ghostAmt") > 0.01f
                || readRaw (proc, "magicAmt") > 0.01f;

        case 2: // Mod & Pitch
            return proc.hasActiveClockModSettings()
                || readRawInt (proc, "leftClockDiv", 3) != 3
                || readRawInt (proc, "rightClockDiv", 3) != 3
                || proc.hasActiveHarmonySettings()
                || proc.hasActiveSpectralFxSettings()
                || readRaw (proc, "sweepDepth") > 0.01f
                || readRaw (proc, "autopanDepth") > 0.01f
                || readRaw (proc, "recPanAmt") > 0.01f
                || readRaw (proc, "envFollowDepth") > 0.01f
                || readRaw (proc, "envWarpAmt") > 0.01f
                || readRawInt (proc, "playheadPitchMode") != 0
                || readRaw (proc, "combEnable") > 0.5f
                || (readRawInt (proc, "tapPitchResMode") > 0 && readRaw (proc, "tapPitchResMix") > 0.01f)
                || readRaw (proc, "echorecSwellAmt") > 0.01f
                || readRaw (proc, "netWarpAmt") > 0.01f
                || readRaw (proc, "mashAmount") > 0.01f;

        case 3: // Memory & Lab
            return proc.hasActiveLooperSettings()
                || readRaw (proc, "memScanEnable") > 0.5f
                || readRaw (proc, "midiPitchEnable") > 0.5f
                || readRawInt (proc, "bufJumpMode") != 0
                || readRaw (proc, "microLoopMix") > 0.01f
                || readRaw (proc, "dropperProb") > 0.01f
                || readRaw (proc, "trimmerAmt") > 0.01f
                || readRaw (proc, "stretchWeaveAmt") > 0.01f
                || (readRawInt (proc, "slicerMode") > 0 && readRaw (proc, "slicerDepth") > 0.01f)
                || readRawInt (proc, "tapScannerMode") != 0
                || readRaw (proc, "cdSkipAmt") > 0.01f
                || readRaw (proc, "cmosBendAmt") > 0.01f
                || readRawInt (proc, "reelSplices", 1) > 1
                || readRaw (proc, "geneSlide") > 0.01f
                || readRaw (proc, "sparScatter") > 0.01f
                || readRawInt (proc, "ramMode") != 0
                || readRaw (proc, "halfSpeedBlur") > 0.01f
                || readRaw (proc, "dualPtChaos") > 0.01f
                || readRaw (proc, "chromaAmt") > 0.01f
                || readRaw (proc, "portal0Lvl") > 0.01f
                || readRaw (proc, "portal1Lvl") > 0.01f
                || readRaw (proc, "portal2Lvl") > 0.01f
                || readRaw (proc, "fbGateThreshDb", -72.0f) > -71.5f
                || readRaw (proc, "fbReturnDelayMs") > 0.5f
                || readRawInt (proc, "seqMode") != 0
                || readRawInt (proc, "robot0Target") != 0
                || readRawInt (proc, "robot1Target") != 0
                || readRaw (proc, "metaScan") > 0.01f;

        default:
            return false;
    }
}

bool ToneModView::isAnyStageActiveInDsp() const noexcept
{
    return isTabActiveInDsp (0) || isTabActiveInDsp (1) || isTabActiveInDsp (2) || isTabActiveInDsp (3);
}

void ToneModView::refreshLiveState()
{
    if (auto* page = pages[static_cast<size_t> (activeTab)].get())
        page->refreshLeds();

    if (macroMapBtnPtr != nullptr)
    {
        bool anyMapped = false;
        const int active = proc.getActiveTapCount();
        for (int i = 0; i < active; ++i)
            if (proc.getTapMacroParamIndex (i) >= 0)
                anyMapped = true;
        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
            if (proc.getGlobalSlotMacroParamIndex (g) >= 0)
                anyMapped = true;
        macroMapBtnPtr->getProperties().set ("chickletLedOn", anyMapped);
        macroMapBtnPtr->repaint();
    }
    if (snapABtnPtr != nullptr)
    {
        snapABtnPtr->getProperties().set ("chickletLedOn", proc.hasMorphSnapshot (0));
        snapABtnPtr->repaint();
    }
    if (snapBBtnPtr != nullptr)
    {
        snapBBtnPtr->getProperties().set ("chickletLedOn", proc.hasMorphSnapshot (1));
        snapBBtnPtr->repaint();
    }
    if (globalInsBtnPtr != nullptr)
    {
        globalInsBtnPtr->getProperties().set ("chickletLedOn", proc.hasActiveGlobalInserts());
        globalInsBtnPtr->repaint();
    }
    if (updateDuckGrFn != nullptr)
    {
        const float gr = proc.consumeDuckGainReductionDb();
        if (std::abs (gr - lastDuckGrDb) > 0.08f)
        {
            lastDuckGrDb = gr;
            updateDuckGrFn (gr);
        }
    }
}

void ToneModView::releaseMomentarySwitches()
{
    if (releaseMomentaryFn != nullptr)
        releaseMomentaryFn();
}

void ToneModView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (kBgWindow));
}

void ToneModView::resized()
{
    const auto bounds = getLocalBounds();
    viewport.setBounds (bounds);
    if (auto* page = pages[static_cast<size_t> (activeTab)].get())
    {
        const int innerW = juce::jmax (320, bounds.getWidth() - viewport.getScrollBarThickness());
        const int prefH = page->layoutForWidth (innerW);
        const int finalW = (prefH > bounds.getHeight()) ? innerW : bounds.getWidth();
        const int finalH = juce::jmax (bounds.getHeight(), page->layoutForWidth (finalW));
        page->setSize (finalW, finalH);
    }
}
