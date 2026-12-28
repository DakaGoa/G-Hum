#include "PluginEditor.h"

namespace ghum
{
static constexpr int baseWidth = 1120, baseHeight = 768;

// Blacklight threads on black cloth: orange is the synth, lime is MIDI, magenta is your voice.
namespace colour
{
    const juce::Colour ink { 0xff0f0d14 }, cloth { 0xff1b1823 }, raised { 0xff292433 }, seam { 0xff3a3447 },
                       chalk { 0xffefe8dc }, ash { 0xffa79fb5 },
                       orange { 0xffff7a1f }, lime { 0xffc8ff2e }, magenta { 0xffff4d94 };
}

static juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions ("Bahnschrift", height, bold ? juce::Font::bold : juce::Font::plain));
}

using Apvts = juce::AudioProcessorValueTreeState;
static const ParamDef& def (int p) { return paramDefs()[(size_t) p]; }

//==============================================================================
struct Editor::Look : juce::LookAndFeel_V4
{
    Look()
    {
        using namespace colour;
        setColour (juce::ResizableWindow::backgroundColourId, ink);
        setColour (juce::PopupMenu::backgroundColourId, raised);
        setColour (juce::PopupMenu::textColourId, chalk);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, orange);
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::ComboBox::textColourId, chalk);
        setColour (juce::TextButton::textColourOffId, chalk);
        setColour (juce::TextButton::textColourOnId, ink);
        setColour (juce::TextButton::buttonColourId, raised);
        setColour (juce::TextButton::buttonOnColourId, lime);
        setColour (juce::TextEditor::backgroundColourId, ink);
        setColour (juce::TextEditor::textColourId, chalk);
        setColour (juce::TextEditor::outlineColourId, seam);
        setColour (juce::TextEditor::focusedOutlineColourId, lime);
        setColour (juce::TextEditor::highlightColourId, lime.withAlpha (0.35f));
        setColour (juce::CaretComponent::caretColourId, lime);
        setColour (juce::TooltipWindow::backgroundColourId, raised);
        setColour (juce::TooltipWindow::textColourId, chalk);
        setColour (juce::TooltipWindow::outlineColourId, seam);
        setColour (juce::ToggleButton::textColourId, chalk);
        setColour (juce::Label::textColourId, chalk);
        setColour (juce::Slider::textBoxTextColourId, chalk);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override            { return font (14); }
    juce::Font getPopupMenuFont() override                           { return font (15); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override   { return font (14); }
    juce::Font getLabelFont (juce::Label& l) override                { return font (l.getFont().getHeight()); }

    static void focusRing (juce::Graphics& g, const juce::Component& c)
    {
        if (c.hasKeyboardFocus (true))
        {
            g.setColour (colour::chalk);
            g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1), 3, 1.5f);
        }
    }

    // A dial strung with threads. The lit ones show the value, from the centre for +/- controls.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position, float from, float to, juce::Slider& s) override
    {
        const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto centre = area.getCentre();
        const float r = juce::jmin (area.getWidth(), area.getHeight()) / 2 - 1;
        const bool large = r > 30, hot = s.isMouseOverOrDragging() || s.hasKeyboardFocus (false);
        const int threads = large ? 49 : 25;
        const float origin = s.getMinimum() < 0 && s.getMaximum() > 0 ? (float) s.valueToProportionOfLength (0) : 0.0f;

        for (int i = 0; i < threads; ++i)
        {
            const float t = (float) i / (float) (threads - 1);
            const float slack = 0.5f / (float) (threads - 1);
            const bool lit = t >= juce::jmin (origin, position) - slack && t <= juce::jmax (origin, position) + slack;
            const float angle = from + t * (to - from);
            // Each thread leans, so together they wrap the hub like string art.
            const auto inner = centre.getPointOnCircumference (r * 0.6f, angle - 0.32f);
            const auto outer = centre.getPointOnCircumference (r, angle);
            g.setColour (lit ? colour::orange.withMultipliedBrightness (hot ? 1.15f : 1.0f) : colour::seam);
            g.drawLine ({ inner, outer }, lit ? 1.6f : 1.1f);
        }

        const float hub = r * 0.52f, angle = from + position * (to - from);
        g.setColour (hot ? colour::seam : colour::raised);
        g.fillEllipse (juce::Rectangle<float> (hub * 2, hub * 2).withCentre (centre));
        g.setColour (colour::chalk);
        g.drawLine ({ centre.getPointOnCircumference (hub * 0.25f, angle), centre.getPointOnCircumference (hub * 0.92f, angle) }, large ? 3.0f : 2.0f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s) override
    {
        if (s.isBar())
        {
            g.setColour (s.isMouseOver (true) ? colour::seam : colour::raised);
            g.fillRoundedRectangle (s.getLocalBounds().toFloat(), 3);
            focusRing (g, s);
            return;
        }
        const float middle = (float) y + (float) h / 2;
        g.setColour (colour::seam);
        g.fillRect ((float) x, middle - 1, (float) w, 2.0f);
        g.setColour (colour::orange);
        g.fillRect ((float) x, middle - 1, position - (float) x, 2.0f);
        g.setColour (colour::chalk);
        g.fillRect (position - 2, middle - 8, 4.0f, 16.0f);
        focusRing (g, s);
    }

    void drawLinearSliderOutline (juce::Graphics&, int, int, int, int, juce::Slider::SliderStyle, juce::Slider&) override {}

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<int> (w, h).toFloat();
        g.setColour (box.isMouseOver (true) ? colour::seam : colour::raised);
        g.fillRoundedRectangle (area, 3);
        juce::Path arrow;
        const float cx = (float) w - 12, cy = (float) h / 2;
        arrow.addTriangle (cx - 4, cy - 2, cx + 4, cy - 2, cx, cy + 3);
        g.setColour (colour::ash);
        g.fillPath (arrow);
        focusRing (g, box);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (4, 0, box.getWidth() - 22, box.getHeight());
        label.setFont (getComboBoxFont (box));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
    {
        const bool l = b.isConnectedOnLeft(), r = b.isConnectedOnRight();
        juce::Path p;
        const auto area = b.getLocalBounds().toFloat().withTrimmedRight (r ? 1.0f : 0.0f);
        p.addRoundedRectangle (area.getX(), area.getY(), area.getWidth(), area.getHeight(), 3, 3, ! l, ! r, ! l, ! r);
        auto fill = over && ! b.getToggleState() ? colour::seam : base;
        g.setColour ((down ? fill.brighter (0.1f) : fill).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
        g.fillPath (p);
        focusRing (g, b);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const auto box = juce::Rectangle<float> (14, 14).withPosition (2, (float) b.getHeight() / 2 - 7);
        g.setColour (b.getToggleState() ? colour::orange : over ? colour::seam : colour::raised);
        g.fillRoundedRectangle (box, 2);
        if (b.getToggleState())
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 3, box.getCentreY());
            tick.lineTo (box.getX() + 6, box.getBottom() - 4);
            tick.lineTo (box.getRight() - 3, box.getY() + 4);
            g.setColour (colour::ink);
            g.strokePath (tick, juce::PathStrokeType (2));
        }
        g.setColour (colour::chalk);
        g.setFont (font (13));
        g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (22), juce::Justification::centredLeft);
        focusRing (g, b);
    }
};

//==============================================================================
// A dial with its name underneath. The name turns into the value while you use it.
class Knob : public juce::Component
{
public:
    Knob (Apvts& state, int param, const juce::String& shownName, const juce::String& help = {})
        : name (shownName), attachment (state, def (param).id, slider)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setTitle (def (param).name);
        slider.setTooltip (help);
        slider.setDoubleClickReturnValue (true, def (param).def);
        slider.onValueChange = [this] { repaint(); };
        slider.addMouseListener (this, false);
        slider.setWantsKeyboardFocus (true);
        addAndMakeVisible (slider);
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedBottom (16)); }

    void paint (juce::Graphics& g) override
    {
        const bool busy = slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (false);
        g.setFont (font (12.5f));
        g.setColour (busy ? colour::chalk : colour::ash);
        g.drawFittedText (busy ? slider.getTextFromValue (slider.getValue()) : name,
                          getLocalBounds().removeFromBottom (16), juce::Justification::centred, 1, 0.8f);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }

private:
    juce::Slider slider;
    juce::String name;
    Apvts::SliderAttachment attachment;
};

class Choice : public juce::ComboBox
{
public:
    Choice (Apvts& state, int param, const juce::String& help = {})
    {
        addItemList (def (param).choices, 1);
        setTitle (def (param).name);
        setTooltip (help.isEmpty() ? def (param).name : help);
        attachment = std::make_unique<Apvts::ComboBoxAttachment> (state, def (param).id, *this);
    }

private:
    std::unique_ptr<Apvts::ComboBoxAttachment> attachment;
};

//==============================================================================
// Envelope shape drawn as hanging threads.
class EnvGraph : public juce::Component, private juce::Timer
{
public:
    EnvGraph (Apvts& state, int firstParam)
    {
        for (int i = 0; i < 4; ++i)
            values[(size_t) i] = state.getRawParameterValue (def (firstParam + i).id);
        setInterceptsMouseClicks (false, false);
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (2, 4);
        // Fourth-root time keeps a 2 ms attack and a 5 s release on one picture.
        const auto width = [] (float seconds) { return std::pow (seconds / 8, 0.25f); };
        const float a = width (shown[0]), d = width (shown[1]), s = shown[2], r = width (shown[3]), hold = 0.35f;
        const float total = 3 + hold;
        const auto level = [&] (float t)
        {
            if (t < a) return t / a;
            t -= a;
            if (t < d) return s + (1 - s) * std::pow (1 - t / d, 2.5f);
            t -= d;
            if (t < hold) return s;
            t -= hold;
            return t < r ? s * std::pow (1 - t / r, 2.5f) : 0.0f;
        };
        juce::Path outline;
        for (float x = 0; x <= area.getWidth(); x += 1)
        {
            const float y = area.getBottom() - level (x / area.getWidth() * total) * area.getHeight();
            if (x == 0) outline.startNewSubPath (area.getX(), y);
            else        outline.lineTo (area.getX() + x, y);
            if ((int) x % 4 == 0)
            {
                g.setColour (colour::orange.withAlpha (0.3f));
                g.drawLine (area.getX() + x, y, area.getX() + x, area.getBottom(), 1);
            }
        }
        g.setColour (colour::orange);
        g.strokePath (outline, juce::PathStrokeType (1.5f));
    }

private:
    std::array<std::atomic<float>*, 4> values {};
    std::array<float, 4> shown {};

    void timerCallback() override
    {
        auto now = shown;
        for (size_t i = 0; i < 4; ++i) now[i] = values[i]->load();
        if (now != shown) { shown = now; repaint(); }
    }
};

//==============================================================================
class StepLane : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit StepLane (Apvts& state)
    {
        for (int i = 0; i < 16; ++i)
            params[(size_t) i] = state.getParameter (def (step1 + i).id);
        setTooltip ("Click a step to change it: rest, on, accent, slide. Drag to paint. Right-click clears.");
        setTitle ("Arp pattern");
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < 16; ++i)
        {
            const auto c = cell (i).reduced (2, 0);
            g.setColour (i % 4 == 0 ? colour::raised : colour::raised.withAlpha (0.55f));
            g.fillRect (c);
            const int kind = shown[(size_t) i];
            if (kind == stepRest)
            {
                g.setColour (colour::seam.brighter (0.2f));
                g.fillEllipse (juce::Rectangle<float> (4, 4).withCentre ({ c.getCentreX(), c.getBottom() - 6 }));
                continue;
            }
            const auto bar = c.withTrimmedTop (kind == stepAccent ? 0 : c.getHeight() * 0.5f);
            g.setColour (kind == stepAccent ? colour::orange : colour::orange.withMultipliedBrightness (0.72f));
            g.fillRect (bar);
            if (kind == stepSlide) // threads that tie this step to the next
                for (int t = 0; t < 5; ++t)
                {
                    const float y = bar.getY() + (float) t * bar.getHeight() / 5;
                    g.setColour (colour::orange);
                    g.drawLine (c.getX(), y, juce::jmin ((float) getWidth(), c.getRight() + c.getWidth() * 0.7f), c.getY() + (float) t * 3, 1.2f);
                }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = indexAt (e);
        painting = e.mods.isPopupMenu() ? (int) stepRest : (shown[(size_t) i] + 1) % 4;
        set (i);
    }
    void mouseDrag (const juce::MouseEvent& e) override { set (indexAt (e)); }

private:
    std::array<juce::RangedAudioParameter*, 16> params {};
    std::array<int, 16> shown {};
    int painting = 0;

    juce::Rectangle<float> cell (int i) const
    {
        const float w = (float) getWidth() / 16;
        return { (float) i * w, 0, w, (float) getHeight() };
    }
    int indexAt (const juce::MouseEvent& e) const { return juce::jlimit (0, 15, e.x * 16 / juce::jmax (1, getWidth())); }
    int value (int i) const { return juce::roundToInt (params[(size_t) i]->convertFrom0to1 (params[(size_t) i]->getValue())); }

    void set (int i)
    {
        if (value (i) == painting)
            return;
        auto* p = params[(size_t) i];
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) painting));
        p->endChangeGesture();
        timerCallback();
    }

    void timerCallback() override
    {
        auto now = shown;
        for (int i = 0; i < 16; ++i) now[(size_t) i] = value (i);
        if (now != shown) { shown = now; repaint(); }
    }
};

//==============================================================================
// The hum, the notes it became, and the threads between them.
class HumRoll : public juce::Component
{
public:
    explicit HumRoll (Processor& p) : processor (p) { refresh(); }

    void refresh()
    {
        clip = processor.clip();
        trace = processor.hum.traceInSteps();
        repaint();
    }

    void beginLive() { live.clear(); }

    void tick()
    {
        const auto state = processor.hum.state();
        const bool nowLive = state == HumState::countIn || state == HumState::recording;
        if (nowLive)
        {
            live.push_back (processor.hum.currentPitch());
            if (live.size() > 300) live.erase (live.begin());
        }
        const double step = processor.clipStep;
        const float glow = processor.peak;
        if (nowLive || wasLive || step != lastStep || (clip.notes.empty() && std::abs (glow - lastGlow) > 0.01f))
            repaint();
        wasLive = nowLive;
        lastStep = step;
        lastGlow = glow;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colour::ink);
        if (wasLive)                    paintLive (g);
        else if (clip.notes.empty())    paintEmpty (g);
        else                            paintClip (g);
    }

private:
    static constexpr float gutter = 38;
    Processor& processor;
    Clip clip;
    std::vector<TraceFrame> trace;
    std::vector<float> live;
    bool wasLive = false;
    double lastStep = -1;
    float lastGlow = 0;

    static void fan (juce::Graphics& g, juce::Point<float> corner, juce::Point<float> across, juce::Point<float> along, int threads)
    {
        for (int i = 0; i <= threads; ++i)
        {
            const float t = (float) i / (float) threads;
            g.drawLine ({ corner + (across - corner) * t, corner + (along - corner) * (1 - t) }, 1);
        }
    }

    // Curve stitching, like the string installations over a goa dance floor. It brightens as the synth plays.
    void paintEmpty (juce::Graphics& g)
    {
        const auto a = getLocalBounds().toFloat();
        const float glow = juce::jlimit (0.0f, 1.0f, lastGlow);
        g.setColour (colour::orange.withAlpha (0.28f + 0.6f * glow));
        fan (g, a.getBottomLeft(), { a.getWidth() * 0.5f, a.getBottom() }, a.getTopLeft(), 26);
        g.setColour (colour::lime.withAlpha (0.24f + 0.6f * glow));
        fan (g, a.getTopRight(), { a.getWidth() * 0.5f, 0 }, a.getBottomRight(), 26);

        auto text = a.withSizeKeepingCentre (380, 62);
        g.setColour (colour::ink.withAlpha (0.85f));
        g.fillRect (text.expanded (14, 8));
        g.setColour (colour::chalk);
        g.setFont (font (23, true));
        g.drawText ("Hum a line and it becomes MIDI", text.removeFromTop (34), juce::Justification::centred);
        g.setColour (colour::ash);
        g.setFont (font (14));
        g.drawText ("Wear headphones, so the microphone hears only you.", text, juce::Justification::centred);
    }

    void paintLive (juce::Graphics& g)
    {
        const auto a = getLocalBounds().toFloat();
        g.setColour (colour::cloth);
        for (int i = 1; i < 12; ++i)
            g.drawHorizontalLine ((int) (a.getHeight() * (float) i / 12), 0, a.getWidth());

        float low = 200, high = 0;
        for (auto p : live)
            if (p >= 0) { low = juce::jmin (low, p); high = juce::jmax (high, p); }
        if (high <= 0)
            return;
        const float middle = (low + high) / 2, span = juce::jmax (14.0f, high - low + 4);
        const auto x = [&] (size_t i) { return a.getWidth() * (1 - (float) (live.size() - i) / 300); };
        const auto y = [&] (float p) { return a.getCentreY() - (p - middle) / span * a.getHeight(); };

        juce::Path line;
        bool drawing = false;
        for (size_t i = 0; i < live.size(); ++i)
        {
            if (live[i] < 0) { drawing = false; continue; }
            if (drawing) line.lineTo (x (i), y (live[i]));
            else         line.startNewSubPath (x (i), y (live[i]));
            drawing = true;
            if (i % 3 == 0)
            {
                g.setColour (colour::magenta.withAlpha (0.22f));
                g.drawLine (x (i), y (live[i]), x (i), a.getBottom(), 1);
            }
        }
        g.setColour (colour::magenta);
        g.strokePath (line, juce::PathStrokeType (3, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (live.back() >= 0)
        {
            g.setColour (colour::chalk);
            g.setFont (font (28, true));
            const int nearest = juce::roundToInt (live.back());
            g.drawText (juce::MidiMessage::getMidiNoteName (nearest, true, true, 4), a.reduced (14, 8), juce::Justification::topRight);
        }
    }

    void paintClip (juce::Graphics& g)
    {
        const auto all = getLocalBounds().toFloat();
        const auto a = all.withTrimmedLeft (gutter);
        const float steps = (float) clip.bars * 16;

        float low = 127, high = 0;
        for (const auto& n : clip.notes) { low = juce::jmin (low, (float) n.pitch); high = juce::jmax (high, (float) n.pitch); }
        const float pad = juce::jmax (2.0f, (13 - (high - low)) / 2);
        const int bottom = (int) std::floor (low - pad), top = (int) std::ceil (high + pad);
        const float row = a.getHeight() / (float) (top - bottom + 1), column = a.getWidth() / steps;
        const auto x = [&] (double step) { return a.getX() + (float) step * column; };
        const auto y = [&] (float pitch) { return a.getBottom() - (pitch - (float) bottom + 0.5f) * row; }; // centre of the row

        // Rows of the scale are lifted, the root most.
        const int root = juce::jmax (0, clip.root);
        for (int p = bottom; p <= top; ++p)
        {
            const int degree = ((p - root) % 12 + 12) % 12;
            bool member = clip.scale < 0;
            if (clip.scale >= 0)
                for (int s : scales()[(size_t) clip.scale].semitones) member = member || s == degree;
            const auto band = juce::Rectangle<float> (a.getX(), y ((float) p) - row / 2, a.getWidth(), row);
            if (member)
            {
                g.setColour (degree == 0 && clip.root >= 0 ? colour::raised : colour::cloth);
                g.fillRect (band.reduced (0, 0.5f));
            }
            if (degree == 0 || p == bottom + 1)
            {
                g.setColour (colour::ash);
                g.setFont (font (12.5f));
                g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 4), juce::Rectangle<float> (0, band.getCentreY() - 8, gutter - 7, 16), juce::Justification::centredRight);
            }
        }
        for (int s = 0; s <= (int) steps; ++s)
        {
            if (s % 4 != 0 && column < 7) continue;
            g.setColour (s % 16 == 0 ? colour::ash.withAlpha (0.55f) : colour::seam.withAlpha (s % 4 == 0 ? 0.9f : 0.35f));
            g.drawVerticalLine ((int) x (s), 0, a.getHeight());
        }

        const juce::Graphics::ScopedSaveState clipped (g);
        g.reduceClipRegion (a.toNearestInt());
        const auto box = [&] (const Note& n)
        {
            return juce::Rectangle<float> (x (n.step), y ((float) n.pitch) - row / 2, juce::jmax (3.0f, (float) n.length * column - 1.5f), row).reduced (0, juce::jmin (1.0f, row / 6));
        };

        // Draw the voice an octave up or down if the notes were written in another register.
        double voiceSum = 0, noteSum = 0;
        int voiced = 0;
        for (const auto& f : trace) if (f.pitch >= 0) { voiceSum += f.pitch; ++voiced; }
        for (const auto& n : clip.notes) noteSum += n.pitch;
        const float shift = voiced == 0 ? 0 : 12 * (float) std::round ((noteSum / (double) clip.notes.size() - voiceSum / voiced) / 12);

        juce::Path voice;
        bool drawing = false;
        int count = 0;
        for (const auto& f : trace)
        {
            if (f.pitch < 0 || f.time < -0.5f || f.time > steps) { drawing = false; continue; }
            const juce::Point<float> at { x (f.time), y (f.pitch + shift) };
            if (drawing) voice.lineTo (at);
            else         voice.startNewSubPath (at);
            drawing = true;

            if (++count % 3 != 0)
                continue;
            const Note* nearest = nullptr;
            float distance = 1.0e9f;
            for (const auto& n : clip.notes)
            {
                const float outside = juce::jmax (0.0f, (float) n.step - f.time, f.time - (float) (n.step + n.length));
                const float d = outside * 3 + std::abs ((float) n.pitch - f.pitch - shift);
                if (d < distance) { distance = d; nearest = &n; }
            }
            if (nearest != nullptr && distance < 9)
            {
                const auto b = box (*nearest);
                const float along = juce::jlimit (0.0f, 1.0f, (f.time - (float) nearest->step) / (float) nearest->length);
                g.setColour (colour::lime.withAlpha (0.3f));
                g.drawLine ({ at, { b.getX() + along * b.getWidth(), b.getCentreY() } }, 1);
            }
        }

        for (const auto& n : clip.notes)
        {
            const auto b = box (n);
            const bool sounding = lastStep >= n.step && lastStep < n.step + n.length;
            g.setColour (sounding ? colour::chalk : colour::lime.withMultipliedBrightness (0.45f + 0.55f * (float) n.velocity / 127));
            g.fillRoundedRectangle (b, 2);
        }
        g.setColour (colour::magenta);
        g.strokePath (voice, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));

        if (lastStep >= 0)
        {
            g.setColour (colour::chalk);
            g.fillRect (x (lastStep), 0.0f, 1.5f, a.getHeight());
        }
    }
};

//==============================================================================
class HumButton : public juce::Button
{
public:
    explicit HumButton (HumSession& s) : Button ("Hum"), hum (s) { setTooltip ("Record yourself humming. Press again to stop."); }

    void tick()
    {
        level += (hum.inputLevel() - level) * 0.4f;
        spin += 0.02f;
        const auto state = hum.state();
        if (state != HumState::idle || last != HumState::idle)
            repaint();
        last = state;
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto a = getLocalBounds().toFloat();
        const auto c = a.getCentre();
        const float r = a.getWidth() / 2 - 3;
        const auto state = hum.state();
        const bool open = hum.isListening(), busy = state == HumState::analysing || state == HumState::asking;
        const auto tint = open ? colour::magenta : busy ? colour::lime : colour::orange;

        // A nephroid of thread around the button. Your voice pulls it tight.
        constexpr int threads = 60;
        const float pull = open ? juce::jlimit (0.0f, 1.0f, std::sqrt (level) * 1.3f) : 0;
        const float turn = busy ? spin : 0;
        g.setColour (tint.withAlpha (over || open || busy ? 0.95f : 0.7f));
        for (int i = 0; i < threads; ++i)
        {
            const float t = (float) i / threads * juce::MathConstants<float>::twoPi + turn;
            g.drawLine ({ c.getPointOnCircumference (r, t), c.getPointOnCircumference (r, t + 1.05f + pull * 0.75f) }, 1);
        }

        const float hub = r * juce::jmap (pull, 0.8f, 0.62f);
        g.setColour (down ? colour::raised : colour::ink);
        g.fillEllipse (juce::Rectangle<float> (hub * 2, hub * 2).withCentre (c));
        if (hasKeyboardFocus (true))
        {
            g.setColour (colour::chalk);
            g.drawEllipse (juce::Rectangle<float> (hub * 2, hub * 2).withCentre (c), 2);
        }

        juce::String word = "Hum";
        if (state == HumState::countIn)    word = hum.beatsUntilStart() > 0 ? juce::String (hum.beatsUntilStart()) : juce::String ("...");
        if (state == HumState::recording)  word = "Stop";
        if (busy)                          word = "Cancel";
        g.setColour (open ? colour::magenta : colour::chalk);
        g.setFont (font (busy ? 22.0f : state == HumState::countIn ? 46.0f : 32.0f, true));
        g.drawText (word, a, juce::Justification::centred);
    }

private:
    HumSession& hum;
    float level = 0, spin = 0;
    HumState last = HumState::idle;
};

// Hands the clip to the DAW as a .mid file.
class DragMidi : public juce::TextButton
{
public:
    explicit DragMidi (Processor& p) : TextButton ("Drag MIDI to your DAW"), processor (p)
    {
        setTooltip ("Drag this onto a track. The clip keeps its full bar length.");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 6 || ! isEnabled())
            return;
        const auto clip = processor.clip();
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("G-Hum MIDI");
        folder.createDirectory();
        const auto file = folder.getChildFile (juce::File::createLegalFileName (clip.title.isEmpty() ? "Hum" : clip.title) + ".mid");
        file.deleteFile();
        {
            juce::FileOutputStream stream (file);
            if (! stream.openedOk() || ! clip.toMidiFile (processor.bpm).writeTo (stream))
                return;
        }
        dragging = juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
            [safe = juce::Component::SafePointer (this)] { if (safe != nullptr) safe->dragging = false; });
    }

private:
    Processor& processor;
    bool dragging = false;
};

//==============================================================================
class Editor::Content : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit Content (Processor& p)
        : processor (p), state (p.apvts), roll (p), humButton (p.hum), dragMidi (p),
          ampGraph (state, ampA), filterGraph (state, fltA), steps (state),
          keys (p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        buildHeader();
        buildHum();
        buildSynth();
        processor.hum.addChangeListener (this);
        changeListenerCallback (nullptr);
        startTimerHz (30);
        setSize (baseWidth, baseHeight);
    }

    ~Content() override { processor.hum.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colour::ink);
        g.setColour (colour::cloth);
        g.fillRect (humArea);
        g.fillRect (rowA);
        g.fillRect (rowB);

        g.setColour (colour::chalk);
        g.setFont (font (30, true));
        g.drawText ("G-Hum", 18, 8, 120, 42, juce::Justification::centredLeft);

        g.setFont (font (15, true));
        for (const auto& [title, area] : titles)
        {
            g.setColour (colour::chalk);
            g.drawText (title, area.withHeight (20), juce::Justification::centredLeft);
        }
        g.setColour (colour::ink);
        for (const auto x : seamsA) g.fillRect (x, rowA.getY(), 2, rowA.getHeight());
        for (const auto x : seamsB) g.fillRect (x, rowB.getY(), 2, rowB.getHeight());

        g.setColour (colour::ash);
        g.setFont (font (13));
        for (const auto& [text, area] : captions)
            g.drawText (text, area, juce::Justification::centredLeft);
        g.drawText (tempoText, tempoSlider.getBounds(), juce::Justification::centredLeft);

        // Output meter, in the same thread language as the dials.
        constexpr int bars = 28;
        const float db = juce::Decibels::gainToDecibels (shownPeak, -48.0f);
        for (int i = 0; i < bars; ++i)
        {
            const float at = juce::jmap ((float) i, 0.0f, (float) bars - 1, -45.0f, 0.0f);
            g.setColour (db < at ? colour::seam : at > -2 ? colour::magenta : colour::orange);
            const float x = (float) meterArea.getX() + (float) i * 4;
            g.drawLine (x, (float) meterArea.getBottom(), x + 5, (float) meterArea.getY(), 1.4f);
        }
    }

    void resized() override
    {
        captions.clear();
        titles.clear();
        seamsA.clear();
        seamsB.clear();
        layoutHeader();
        layoutHum();
        layoutSynth();
    }

private:
    Processor& processor;
    Apvts& state;
    juce::TooltipWindow tooltips { this, 600 };

    juce::ArrowButton previous { "Previous preset", 0.5f, colour::chalk }, next { "Next preset", 0.0f, colour::chalk };
    juce::ComboBox presetBox;
    juce::Slider tempoSlider, masterSlider;
    std::unique_ptr<Apvts::SliderAttachment> tempoAttachment, masterAttachment;

    HumRoll roll;
    HumButton humButton;
    juce::TextButton micButton { "Microphone" }, playButton { "Play" }, saveButton { "Save MIDI..." }, againButton, earlierButton { "Earlier" }, laterButton { "Later" };
    juce::ToggleButton clickButton { "Click and count-in" };
    DragMidi dragMidi;
    juce::Label statusLabel, nudgeLabel;
    std::array<juce::TextButton, numProviders> providers; // any number of them can be on
    juce::TextButton noAi { "Off" };
    std::array<juce::TextButton, 3> styles;
    juce::ComboBox keyBox, scaleBox;
    juce::TextEditor direction;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::unique_ptr<juce::Component>> owned;
    EnvGraph ampGraph, filterGraph;
    StepLane steps;
    juce::MidiKeyboardComponent keys;

    juce::Rectangle<int> humArea { 16, 56, 1088, 276 }, rowA { 16, 344, 1088, 172 }, rowB { 16, 528, 1088, 172 }, meterArea { 970, 18, 116, 20 };
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> titles, captions;
    std::vector<int> seamsA, seamsB;
    std::vector<std::function<void()>> synthLayout;
    float shownPeak = 0;

    //==========================================================================
    void buildHeader()
    {
        for (int i = 0; i < (int) presets().size(); ++i)
            presetBox.addItem (presets()[(size_t) i].name, i + 1);
        presetBox.setTitle ("Preset");
        presetBox.setSelectedId (processor.presetIndex + 1, juce::dontSendNotification);
        presetBox.onChange = [this] { processor.loadPreset (presetBox.getSelectedId() - 1); };
        const auto move = [this] (int by)
        {
            const int count = (int) presets().size();
            presetBox.setSelectedId ((processor.presetIndex + by + count) % count + 1);
        };
        previous.onClick = [move] { move (-1); };
        next.onClick = [move] { move (1); };

        tempoSlider.setSliderStyle (juce::Slider::LinearBar);
        tempoSlider.setTitle ("Tempo");
        tempoSlider.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
        tempoSlider.setTooltip ("Tempo for the click, arp and clip. Your DAW's tempo takes over when there is one.");
        tempoAttachment = std::make_unique<Apvts::SliderAttachment> (state, def (tempo).id, tempoSlider);

        masterSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        masterSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        masterSlider.setTitle ("Master level");
        masterSlider.setTooltip ("Master level");
        masterSlider.setPopupDisplayEnabled (true, true, this);
        masterAttachment = std::make_unique<Apvts::SliderAttachment> (state, def (master).id, masterSlider);

        for (auto* c : std::initializer_list<juce::Component*> { &previous, &next, &presetBox, &tempoSlider, &masterSlider })
            addAndMakeVisible (c);
    }

    void layoutHeader()
    {
        previous.setBounds (150, 20, 14, 16);
        presetBox.setBounds (172, 14, 210, 28);
        next.setBounds (390, 20, 14, 16);
        captions.push_back ({ "Tempo", { 652, 14, 44, 28 } });
        tempoSlider.setBounds (696, 14, 84, 28);
        captions.push_back ({ "Master", { 804, 14, 46, 28 } });
        masterSlider.setBounds (850, 14, 106, 28);
    }

    //==========================================================================
    template <typename Change>
    void changeSettings (Change&& change)
    {
        auto s = processor.hum.settings();
        change (s);
        processor.hum.setSettings (s);
        showSettings();
    }

    void buildHum()
    {
        auto& hum = processor.hum;

        humButton.onClick = [this, &hum]
        {
            if (hum.isListening())                     hum.finishListening();
            else if (hum.state() != HumState::idle)    hum.cancel();
            else
            {
                processor.clipPlaying = false;
                roll.beginLive();
                hum.startListening();
            }
        };

        micButton.onClick = [this, &hum]
        {
            juce::PopupMenu menu;
            const auto chosen = hum.settings().mic;
            const auto names = hum.microphones();
            menu.addItem (1, "Windows default", true, chosen.isEmpty());
            for (int i = 0; i < names.size(); ++i)
                menu.addItem (i + 2, names[i], true, chosen == names[i]);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (micButton),
                [safe = juce::Component::SafePointer (this), names] (int result)
                {
                    if (safe != nullptr && result > 0)
                        safe->changeSettings ([&] (HumSettings& s) { s.mic = result == 1 ? juce::String() : names[result - 2]; });
                });
        };

        clickButton.setTooltip ("Four clicks, then hum in time. Without it, your first note becomes the first beat. While your DAW plays, recording starts at the next bar instead.");
        clickButton.onClick = [this] { changeSettings ([this] (HumSettings& s) { s.click = clickButton.getToggleState(); }); };

        playButton.setClickingTogglesState (true);
        playButton.onClick = [this] { processor.clipPlaying = playButton.getToggleState(); };
        saveButton.onClick = [this] { save(); };
        againButton.onClick = [&hum] { hum.askAgain(); };
        earlierButton.onClick = [this] { processor.nudge (-1); };
        laterButton.onClick = [this] { processor.nudge (1); };
        for (auto* b : { &earlierButton, &laterButton })
            b->setTooltip ("Moves every note by a 1/16. Headphones and audio drivers can make a hum land late: G-Hum allows for the same delay in your next take.");
        nudgeLabel.setFont (font (13));
        nudgeLabel.setColour (juce::Label::textColourId, colour::ash);
        nudgeLabel.setBorderSize ({});

        const char* providerTips[] { "Claude Code", "Codex CLI", "Gemini CLI" };
        const auto chooseAis = [this] (int ais)
        {
            changeSettings ([ais] (HumSettings& s) { s.ais = ais; if (ais == 0) s.style = Style::asHummed; });
        };
        for (int i = 0; i < numProviders; ++i)
        {
            auto& b = providers[(size_t) i];
            b.setButtonText (providerName ((Provider) i));
            b.setClickingTogglesState (true);
            const bool installed = findCli ((Provider) i) != juce::File();
            b.setTooltip (juce::String ("Uses the ") + providerTips[i] + (installed ? " you are signed in to. It receives the notes, never the audio." : ", which isn't installed on this computer.")
                          + " Turn on more than one and each writes a take, then the best parts are combined.");
            if (! installed)
                b.setColour (juce::TextButton::textColourOffId, colour::ash);
            b.onClick = [this, i, chooseAis] { chooseAis (processor.hum.settings().ais ^ only ((Provider) i)); };
            addAndMakeVisible (b);
        }
        noAi.setTooltip ("Transcribe on this computer only");
        noAi.setClickingTogglesState (true);
        noAi.onClick = [chooseAis] { chooseAis (0); };
        addAndMakeVisible (noAi);

        const char* styleNames[] { "As hummed", "Goa lead", "Bassline" };
        const char* styleTips[] { "Your melody, with timing and wrong notes fixed", "A rolling 16th-note lead built around your melody", "An off-beat bassline that follows your melody" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = styles[(size_t) i];
            b.setButtonText (styleNames[i]);
            b.setTooltip (styleTips[i]);
            b.setClickingTogglesState (true);
            b.setRadioGroupId (2);
            b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
            b.onClick = [this, i] { if (styles[(size_t) i].getToggleState()) changeSettings ([i] (HumSettings& s) { s.style = (Style) i; }); };
            addAndMakeVisible (b);
        }

        keyBox.addItem ("Find the key", 1);
        for (int i = 0; i < 12; ++i) keyBox.addItem (noteNames[i], i + 2);
        keyBox.setTitle ("Key");
        keyBox.onChange = [this] { changeSettings ([this] (HumSettings& s) { s.root = keyBox.getSelectedId() - 2; }); };

        scaleBox.addItem ("Find the scale", 1);
        for (int i = 0; i < (int) scales().size(); ++i) scaleBox.addItem (scales()[(size_t) i].name, i + 2);
        scaleBox.addItem ("Chromatic", (int) scales().size() + 2);
        scaleBox.setTitle ("Scale");
        scaleBox.onChange = [this] { changeSettings ([this] (HumSettings& s) { s.scale = scaleBox.getSelectedId() - 2; }); };

        direction.setFont (font (14));
        direction.setTitle ("Direction for the AI");
        direction.setTextToShowWhenEmpty ("Extra direction, e.g. darker", colour::ash);
        direction.setInputRestrictions (400);
        direction.setIndents (8, 6);
        direction.onTextChange = [this] { changeSettings ([this] (HumSettings& s) { s.direction = direction.getText(); }); };
        direction.onReturnKey = [&hum] { hum.askAgain(); };

        statusLabel.setFont (font (14));
        statusLabel.setMinimumHorizontalScale (0.8f);

        for (auto* c : std::initializer_list<juce::Component*> { &roll, &humButton, &micButton, &clickButton, &playButton, &dragMidi, &saveButton, &againButton, &earlierButton, &laterButton, &nudgeLabel, &keyBox, &scaleBox, &direction, &statusLabel })
            addAndMakeVisible (c);
    }

    void layoutHum()
    {
        auto a = humArea;
        auto left = a.removeFromLeft (196).reduced (16, 12);
        humButton.setBounds (left.removeFromTop (164).withSizeKeepingCentre (164, 164));
        left.removeFromTop (10);
        micButton.setBounds (left.removeFromTop (28));
        left.removeFromTop (8);
        clickButton.setBounds (left.removeFromTop (26));

        auto right = a.removeFromRight (278).reduced (14, 12);
        const auto row = [&right] (int h, int space) { auto r = right.removeFromTop (h); right.removeFromTop (space); return r; };
        const auto split = [] (juce::Rectangle<int> area, auto& buttons, int space)
        {
            area.setWidth (area.getWidth() + space);
            int letters = 0;
            for (auto& b : buttons) letters += b.getButtonText().length() + 4;
            int x = area.getX(), used = 0;
            for (auto& b : buttons)
            {
                used += b.getButtonText().length() + 4;
                const int end = area.getX() + area.getWidth() * used / letters;
                b.setBounds (x, area.getY(), end - x - space, area.getHeight());
                x = end;
            }
        };
        captions.push_back ({ "Notes finished by (one or more)", row (18, 2) });
        auto aiRow = row (28, 8);
        noAi.setBounds (aiRow.removeFromRight (44));
        aiRow.removeFromRight (4);
        split (aiRow, providers, 4); // apart, because unlike the row below they don't exclude each other
        captions.push_back ({ "Turn the hum into", row (18, 2) });
        split (row (28, 10), styles, 0);
        auto keyRow = row (28, 10);
        keyBox.setBounds (keyRow.removeFromLeft (112));
        keyRow.removeFromLeft (6);
        scaleBox.setBounds (keyRow);
        direction.setBounds (row (30, 10));
        againButton.setBounds (row (30, 6));
        auto nudgeRow = row (24, 0);
        laterButton.setBounds (nudgeRow.removeFromRight (70));
        nudgeRow.removeFromRight (4);
        earlierButton.setBounds (nudgeRow.removeFromRight (70));
        nudgeLabel.setBounds (nudgeRow);

        a = a.reduced (0, 12);
        auto bar = a.removeFromBottom (30);
        a.removeFromBottom (10);
        roll.setBounds (a);
        playButton.setBounds (bar.removeFromLeft (64));
        bar.removeFromLeft (6);
        dragMidi.setBounds (bar.removeFromLeft (166));
        bar.removeFromLeft (6);
        saveButton.setBounds (bar.removeFromLeft (96));
        bar.removeFromLeft (8);
        statusLabel.setBounds (bar);
    }

    void showSettings()
    {
        const auto s = processor.hum.settings();
        for (int i = 0; i < numProviders; ++i) providers[(size_t) i].setToggleState ((s.ais & only ((Provider) i)) != 0, juce::dontSendNotification);
        noAi.setToggleState (s.ais == 0, juce::dontSendNotification);
        for (int i = 0; i < 3; ++i)
        {
            styles[(size_t) i].setToggleState (i == (int) s.style, juce::dontSendNotification);
            styles[(size_t) i].setEnabled (i == 0 || s.ais != 0);
        }
        keyBox.setSelectedId (s.root + 2, juce::dontSendNotification);
        scaleBox.setSelectedId (s.scale + 2, juce::dontSendNotification);
        clickButton.setToggleState (s.click, juce::dontSendNotification);
        if (direction.getText() != s.direction)
            direction.setText (s.direction, false);
        direction.setEnabled (s.ais != 0);
        micButton.setButtonText (s.mic.isEmpty() ? "Default microphone" : s.mic);
        againButton.setButtonText (s.ais == 0 ? juce::String ("Transcribe again") : "Ask " + namesOf (s.ais) + " again");
        nudgeLabel.setText (s.delay > 0 ? "Delay " + juce::String (juce::roundToInt (s.delay * 1000)) + " ms" : juce::String ("Shift by 1/16"), juce::dontSendNotification);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        auto& hum = processor.hum;
        showSettings();
        presetBox.setSelectedId (processor.presetIndex + 1, juce::dontSendNotification);
        statusLabel.setText (hum.status(), juce::dontSendNotification);
        statusLabel.setTooltip (hum.status());
        statusLabel.setColour (juce::Label::textColourId, hum.statusIsError() ? colour::magenta : colour::chalk);
        roll.refresh();
        const bool has = ! processor.clip().notes.empty();
        for (auto* b : std::initializer_list<juce::Component*> { &playButton, &dragMidi, &saveButton }) b->setEnabled (has);
        againButton.setEnabled (hum.canAskAgain() && hum.state() == HumState::idle);
        for (auto* b : { &earlierButton, &laterButton }) b->setEnabled (has && hum.state() == HumState::idle);
        humButton.repaint();
    }

    void save()
    {
        const auto clip = processor.clip();
        const auto name = juce::File::createLegalFileName (clip.title.isEmpty() ? "Hum" : clip.title) + ".mid";
        chooser = std::make_unique<juce::FileChooser> ("Save MIDI", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer (this), clip, tempoNow = processor.bpm.load()] (const juce::FileChooser& c)
            {
                const auto file = c.getResult();
                if (file == juce::File() || safe == nullptr)
                    return;
                juce::TemporaryFile temp (file); // the old file survives a failed write
                bool ok = false;
                if (auto stream = temp.getFile().createOutputStream())
                    ok = clip.toMidiFile (tempoNow).writeTo (*stream);
                ok = ok && temp.overwriteTargetFileWithTemporary();
                safe->statusLabel.setText (ok ? "Saved " + file.getFileName() : "Couldn't save to " + file.getFullPathName(), juce::dontSendNotification);
            });
    }

    //==========================================================================
    void add (juce::Component* c, juce::Rectangle<int> bounds)
    {
        owned.emplace_back (c);
        addAndMakeVisible (c);
        synthLayout.push_back ([c, bounds] { c->setBounds (bounds); });
    }

    void knob (int param, const juce::String& name, int x, int y, const juce::String& help = {}) { add (new Knob (state, param, name, help), { x, y, cell, 66 }); }

    static constexpr int cell = 48, gap = 22;

    void buildSynth()
    {
        const int a1 = rowA.getY() + 30, a2 = rowA.getY() + 102;
        int x = rowA.getX() + 12;

        // Osc 1
        add (new Choice (state, osc1Wave), { x + 50, rowA.getY() + 6, 94, 22 });
        knob (osc1Oct, "Octave", x, a1);
        knob (osc1Semi, "Semi", x + cell, a1);
        knob (osc1Fine, "Fine", x + 2 * cell, a1);
        knob (osc1PW, "Width", x, a2, "Pulse width");
        knob (level1, "Level", x + cell, a2);
        knob (fmAmount, "FM", x + 2 * cell, a2, "Osc 2 bends the frequency of osc 1");
        x += 3 * cell + gap;

        osc2X = x;
        add (new Choice (state, osc2Wave), { x + 50, rowA.getY() + 6, 94, 22 });
        knob (osc2Oct, "Octave", x, a1);
        knob (osc2Semi, "Semi", x + cell, a1);
        knob (osc2Fine, "Fine", x + 2 * cell, a1);
        knob (osc2Env, "Pitch env", x + 3 * cell, a1, "The filter envelope sweeps osc 2's pitch. With sync on, that is the classic tearing lead.");
        knob (osc2PW, "Width", x, a2, "Pulse width");
        knob (level2, "Level", x + cell, a2);
        syncCaption = { x + 2 * cell + 8, a2 + 14, 36, 24 };
        add (new Choice (state, osc2Sync, "Osc 2 restarts with every cycle of osc 1"), { x + 3 * cell - 8, a2 + 14, 58, 24 });
        x += 4 * cell + gap;

        mixX = x;
        knob (levelSub, "Sub", x, a1, "Sine, one octave below osc 1");
        knob (levelNoise, "Noise", x + cell, a1);
        knob (levelRing, "Ring", x + 2 * cell, a1, "Osc 1 multiplied by osc 2");
        knob (unison, "Voices", x, a2, "Unison voices");
        knob (detune, "Detune", x + cell, a2);
        knob (spread, "Spread", x + 2 * cell, a2, "Stereo width of the unison voices");
        x += 3 * cell + gap;

        filterX = x;
        add (new Choice (state, fltMode), { x + 50, rowA.getY() + 6, 92, 22 });
        add (new Knob (state, cutoff, "Cutoff"), { x - 4, a1 + 14, 104, 118 });
        const int f = x + 104;
        knob (reso, "Reso", f, a1, "Resonance. It sings on its own near the top.");
        knob (drive, "Drive", f + cell, a1);
        knob (envAmount, "Env", f + 2 * cell, a1, "How far the filter envelope moves the cutoff");
        knob (keyTrack, "Key", f, a2, "Higher notes open the filter");
        knob (accent, "Accent", f + cell, a2, "How much harder notes open the filter and gain level");
        x = f + 3 * cell + gap;

        envX = x;
        const char* names[] { "Attack", "Decay", "Sustain", "Release" };
        for (int i = 0; i < 4; ++i)
        {
            knob (ampA + i, names[i], x + 60 + i * cell, a1);
            knob (fltA + i, names[i], x + 60 + i * cell, a2);
        }
        addAndMakeVisible (ampGraph);
        addAndMakeVisible (filterGraph);

        // Second row
        const int b0 = rowB.getY(), b1 = b0 + 30, b2 = b0 + 102;
        x = rowB.getX() + 12;
        lfo1X = x;
        add (new Choice (state, lfo1Shape, "LFO 1 shape"), { x, b1, 104, 24 });
        add (new Choice (state, lfo1Rate, "LFO 1 rate, in time with the song"), { x, b1 + 30, 104, 24 });
        knob (lfo1Depth, "To cutoff", x + 28, b2);
        x += 104 + gap;
        lfo2X = x;
        add (new Choice (state, lfo2Shape, "LFO 2 shape"), { x, b1, 164, 24 });
        add (new Choice (state, lfo2Rate, "LFO 2 rate, in time with the song"), { x, b1 + 30, 164, 24 });
        add (new Choice (state, lfo2Dest, "What LFO 2 moves"), { x, b2 + 14, 110, 24 });
        knob (lfo2Depth, "Depth", x + 116, b2);
        x += 164 + gap;
        voiceX = x;
        add (new Choice (state, voiceMode, "Poly plays chords. Mono restarts every note. Legato slides between overlapping notes, like a 303."), { x, b1, 88, 24 });
        knob (glide, "Glide", x + 20, b2);
        x += 88 + gap;
        arpX = x;
        add (new Choice (state, arpMode), { x + 42, b0 + 6, 112, 22 });
        add (new Choice (state, arpRate), { x + 160, b0 + 6, 76, 22 });
        knob (arpOct, "Octaves", x - 4, b1 + 2);
        knob (arpGate, "Gate", x - 4, b2, "Note length");
        addAndMakeVisible (steps);
        x += 374 + gap;
        fxX = x;
        knob (fxDrive, "Distort", x, b1);
        knob (phaserMix, "Phaser", x + cell, b1);
        knob (phaserRate, "Speed", x + 2 * cell, b1, "Phaser speed");
        knob (reverbMix, "Reverb", x + 3 * cell, b1);
        knob (reverbSize, "Size", x + 4 * cell, b1, "Reverb size");
        knob (delayMix, "Delay", x, b2);
        add (new Choice (state, delayTime, "Delay time"), { x + cell + 6, b2 + 14, 78, 24 });
        knob (delayFeedback, "Repeats", x + 3 * cell, b2);
        knob (delayTone, "Tone", x + 4 * cell, b2, "How bright the repeats are");

        keys.setOctaveForMiddleC (4);
        keys.setAvailableRange (24, 108);
        keys.setLowestVisibleKey (36);
        keys.setScrollButtonsVisible (false);
        keys.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, colour::chalk);
        keys.setColour (juce::MidiKeyboardComponent::blackNoteColourId, colour::ink);
        keys.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, colour::seam);
        keys.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, colour::orange);
        keys.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colour::orange.withAlpha (0.35f));
        keys.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
        keys.setColour (juce::MidiKeyboardComponent::textLabelColourId, colour::seam);
        addAndMakeVisible (keys);
    }

    juce::Rectangle<int> syncCaption;
    int osc2X = 0, mixX = 0, filterX = 0, envX = 0, lfo1X = 0, lfo2X = 0, voiceX = 0, arpX = 0, fxX = 0;

    void layoutSynth()
    {
        for (const auto& place : synthLayout) place();

        const int ta = rowA.getY() + 7, tb = rowB.getY() + 7, before = gap / 2 + 1;
        const auto title = [this] (const char* text, int at, int y) { titles.push_back ({ text, { at, y, 130, 20 } }); };
        title ("Osc 1", rowA.getX() + 12, ta);
        seamsA.push_back (osc2X - before);   title ("Osc 2", osc2X, ta);
        seamsA.push_back (mixX - before);    title ("Mix and unison", mixX, ta);
        seamsA.push_back (filterX - before); title ("Filter", filterX, ta);
        seamsA.push_back (envX - before);    title ("Envelopes", envX, ta);
        captions.push_back ({ "Sync", syncCaption });
        ampGraph.setBounds (envX, rowA.getY() + 34, 54, 40);
        filterGraph.setBounds (envX, rowA.getY() + 106, 54, 40);
        captions.push_back ({ "Amp", { envX, rowA.getY() + 78, 64, 16 } });
        captions.push_back ({ "Filter", { envX, rowA.getY() + 150, 64, 16 } });

        title ("LFO 1", lfo1X, tb);
        seamsB.push_back (lfo2X - before); title ("LFO 2", lfo2X, tb);
        seamsB.push_back (voiceX - before); title ("Voice", voiceX, tb);
        seamsB.push_back (arpX - before); title ("Arp", arpX, tb);
        seamsB.push_back (fxX - before); title ("Effects", fxX, tb);
        steps.setBounds (arpX + 52, rowB.getY() + 38, 322, 122);

        keys.setBounds (16, 712, 1088, 44);
        keys.setKeyWidth (1088.0f / 43); // six octaves and a key
    }

    void timerCallback() override
    {
        humButton.tick();
        roll.tick();
        playButton.setToggleState (processor.clipPlaying, juce::dontSendNotification);
        playButton.setButtonText (processor.clipPlaying ? "Stop" : "Play");

        // A DAW's tempo replaces the slider with plain text.
        const bool host = processor.hostHasTempo;
        const auto shown = host ? juce::String (processor.bpm.load(), 1) + " (DAW)" : juce::String();
        if (shown != tempoText)
        {
            tempoText = shown;
            tempoSlider.setVisible (! host);
            repaint (tempoSlider.getBounds());
        }

        const float now = processor.peak;
        if (std::abs (now - shownPeak) > 0.002f)
        {
            shownPeak = now;
            repaint (meterArea.expanded (8));
        }
    }
    juce::String tempoText;
};

//==============================================================================
Editor::Editor (Processor& p) : AudioProcessorEditor (p), look (std::make_unique<Look>())
{
    setLookAndFeel (look.get());
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);
    content->sendLookAndFeelChange(); // the sliders made their text boxes before they had this look
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setResizeLimits (baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 2, baseHeight * 2);
    setSize (baseWidth, baseHeight);
}

Editor::~Editor()
{
    content.reset();
    setLookAndFeel (nullptr);
}

void Editor::paint (juce::Graphics& g) { g.fillAll (colour::ink); }

void Editor::resized()
{
    if (content != nullptr) // everything is laid out once at the base size and scaled as a whole
        content->setTransform (juce::AffineTransform::scale ((float) getWidth() / baseWidth));
}
}
