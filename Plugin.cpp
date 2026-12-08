#include <juce_audio_utils/juce_audio_utils.h>
#include "Shifter.h"
#include "Effects.h"

using APVTS = juce::AudioProcessorValueTreeState;

static juce::String vi (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

static juce::StringArray keyNames() { return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; }
static juce::StringArray scaleNames()
{
    return { vi ("\x54\xe1\xba\xa5\x74\x20\x63\xe1\xba\xa3\x20\x6e\xe1\xbb\x91\x74"), vi ("\x54\x72\xc6\xb0\xe1\xbb\x9f\x6e\x67"), vi ("\x54\x68\xe1\xbb\xa9") };
}

static APVTS::ParameterLayout makeLayout()
{
    auto param = [] (const char* id, const char* name, float lo, float hi, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi, 0.1f), def);
    };
    APVTS::ParameterLayout layout;
    layout.add (param ("pitch",   "Pitch (st)",   -12.0f, 12.0f, 0.0f),
                param ("formant", "Formant (st)", -8.0f,  8.0f,  0.0f),
                param ("mix",     "Mix (%)",       0.0f,  100.0f, 100.0f),
                param ("gain",    "Output (dB)",  -18.0f, 18.0f, 0.0f),
                param ("ai",      "AI (%)",        0.0f,  100.0f, 0.0f),
                param ("speed",   "Retune (ms)",   0.0f,  200.0f, 0.0f));
    layout.add (param ("bright", "Bright (%)", 0.0f, 100.0f, 0.0f),
                param ("comp",   "Comp (%)",   0.0f, 100.0f, 0.0f),
                param ("echo",   "Echo (%)",   0.0f, 100.0f, 0.0f),
                param ("reverb", "Reverb (%)", 0.0f, 100.0f, 0.0f));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "key", 1 }, "Key", keyNames(), 0),
                std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "scale", 1 }, "Scale", scaleNames(), 0));
    return layout;
}

class GiongAIProcessor : public juce::AudioProcessor
{
public:
    GiongAIProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          state (*this, nullptr, "STATE", makeLayout()) {}

    void prepareToPlay (double sr, int blockSize) override
    {
        effects.prepare (sr, blockSize);
        for (auto& s : shifters)
            s.prepare (sr);
        setLatencySamples (shifters[0].latency());
    }
    void releaseResources() override {}
    void reset() override
    {
        effects.reset();
        for (auto& s : shifters)
            s.reset();
    }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet()
               && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        run (buffer, value ("mix") / 100.0f, juce::Decibels::decibelsToGain (value ("gain")));
        effects.process (buffer, value ("bright") / 100.0f, value ("comp") / 100.0f,
                         value ("echo") / 100.0f, value ("reverb") / 100.0f);
        effects.limit (buffer);
    }
    void processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        run (buffer, 0.0f, 1.0f);   // van tre dung bang do tre da bao cho DAW
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "TDN Giong Ai"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = state.copyState().createXml())
            copyXmlToBinary (*xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (xml->hasTagName (state.state.getType()))
                state.replaceState (juce::ValueTree::fromXml (*xml));
    }

    APVTS state;

private:
    float value (const char* id) const { return state.getRawParameterValue (id)->load(); }

    void run (juce::AudioBuffer<float>& buffer, float mix, float gain)
    {
        juce::ScopedNoDenormals noDenormals;
        const float pitch = std::pow (2.0f, value ("pitch") / 12.0f);
        const float formant = std::pow (2.0f, value ("formant") / 12.0f);
        const float tune = value ("ai") / 100.0f;
        for (auto& s : shifters)
            s.setTuning ((int) value ("key"), (int) value ("scale"), value ("speed"));
        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                d[i] = gain * shifters[ch].process (d[i], pitch, formant, mix, tune);
        }
    }

    Shifter shifters[2];
    Effects effects;
};

// phim bo tron hai dau, nen chuyen mau nhe, sang len khi re chuot / bam
struct PillButtons : juce::LookAndFeel_V4
{
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const float radius = r.getHeight() * 0.5f;
        auto top = juce::Colour (0xff3a4a55), bottom = juce::Colour (0xff252d36);
        if (over) { top = top.brighter (0.2f); bottom = bottom.brighter (0.2f); }
        if (down || b.getToggleState()) { top = juce::Colour (0xff42a2c8); bottom = juce::Colour (0xff2c7795); }
        g.setGradientFill (juce::ColourGradient (top, 0.0f, r.getY(), bottom, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        g.setColour (juce::Colour (0xff42a2c8).withAlpha (over || down || b.getToggleState() ? 1.0f : 0.6f));
        g.drawRoundedRectangle (r, radius, 1.5f);
    }
};

class GiongAIEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit GiongAIEditor (GiongAIProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setup (female, vi ("\x47\x69\xe1\xbb\x8d\x6e\x67\x20\x4e\xe1\xbb\xaf"), 7.0f, 3.0f, 100.0f);
        setup (male,   vi ("\x47\x69\xe1\xbb\x8d\x6e\x67\x20\x4e\x61\x6d"), -7.0f, -3.0f, 100.0f);
        setup (normal, vi ("Gi\xe1\xbb\xaf nguy\xc3\xaan"), 0.0f, 0.0f, 0.0f);

        const char* ids[] = { "pitch", "formant", "mix", "gain", "ai" };
        const char* names[] = { "Cao \xc4\x91\xe1\xbb\x99", "Formant", "Mix %", "\xc3\x82m l\xc6\xb0\xe1\xbb\xa3ng", "Ch\xe1\xba\xa5t AI" };
        for (int i = 0; i < 5; ++i)
        {
            knobs[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knobs[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
            addAndMakeVisible (knobs[i]);
            labels[i].setText (vi (names[i]), juce::dontSendNotification);
            labels[i].setJustificationType (juce::Justification::centred);
            addAndMakeVisible (labels[i]);
            links[i] = std::make_unique<APVTS::SliderAttachment> (proc.state, ids[i], knobs[i]);
        }
        keyBox.addItemList (keyNames(), 1);
        scaleBox.addItemList (scaleNames(), 1);
        keyLink = std::make_unique<APVTS::ComboBoxAttachment> (proc.state, "key", keyBox);
        scaleLink = std::make_unique<APVTS::ComboBoxAttachment> (proc.state, "scale", scaleBox);
        speed.setSliderStyle (juce::Slider::LinearHorizontal);
        speed.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 20);
        speedLink = std::make_unique<APVTS::SliderAttachment> (proc.state, "speed", speed);
        keyLabel.setText ("Tone", juce::dontSendNotification);
        scaleLabel.setText ("Gam", juce::dontSendNotification);
        speedLabel.setText (vi ("\x42\xe1\xba\xaf\x74\x20\x6e\xe1\xbb\x91\x74\x20\x28\x6d\x73\x29"), juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &keyLabel, &keyBox, &scaleLabel, &scaleBox, &speedLabel, &speed })
            addAndMakeVisible (c);
        const char* fxIds[] = { "bright", "comp", "echo", "reverb" };
        const char* fxNames[] = { "\x53\xc3\xa1\x6e\x67\x20\x74\x69\xe1\xba\xbf\x6e\x67", "\x4e\xc3\xa9\x6e", "\x45\x63\x68\x6f", "\x56\x61\x6e\x67" };
        for (int i = 0; i < 4; ++i)
        {
            fx[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            fx[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
            addAndMakeVisible (fx[i]);
            fxLabels[i].setText (vi (fxNames[i]), juce::dontSendNotification);
            fxLabels[i].setJustificationType (juce::Justification::centred);
            addAndMakeVisible (fxLabels[i]);
            fxLinks[i] = std::make_unique<APVTS::SliderAttachment> (proc.state, fxIds[i], fx[i]);
        }
        fold.setLookAndFeel (&pills);
        fold.onClick = [this]
        {
            proc.state.state.setProperty ("expanded", ! isExpanded(), nullptr);
            applyExpanded();
        };
        addAndMakeVisible (fold);
        applyExpanded();
        timerCallback();
        startTimerHz (15);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0e0f13));
        const auto panel = getLocalBounds().toFloat().reduced (3.0f);
        g.setColour (juce::Colour (0xff1b1d24));
        g.fillRoundedRectangle (panel, 16.0f);
        g.setColour (juce::Colour (0xff42a2c8));
        g.drawRoundedRectangle (panel, 16.0f, 2.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
        g.drawText (vi ("\x54\xe1\x97\xaa\xe1\x91\x8e\x20\x47\x49\xe1\xbb\x8d\xe1\x91\x8e\x47\x20\xe1\x97\xa9\x49"), 20, 10, getWidth() - 40, 32, juce::Justification::centredLeft);
    }

    void resized() override
    {
        fold.setBounds (getWidth() - 128, 12, 112, 26);
        auto area = getLocalBounds().withTrimmedTop (40).reduced (12);
        auto top = area.removeFromTop (40);
        for (auto* b : { &male, &female, &normal })
            b->setBounds (top.removeFromLeft (173).reduced (4));
        area.removeFromTop (12);
        if (shownExpanded)
        {
            auto row = area.removeFromBottom (28);
            area.removeFromBottom (12);
            row.removeFromLeft (4);
            keyLabel.setBounds (row.removeFromLeft (44));
            keyBox.setBounds (row.removeFromLeft (60));
            row.removeFromLeft (10);
            scaleLabel.setBounds (row.removeFromLeft (42));
            scaleBox.setBounds (row.removeFromLeft (108));
            row.removeFromLeft (10);
            speedLabel.setBounds (row.removeFromLeft (96));
            speed.setBounds (row);
            auto fxRow = area.removeFromBottom (144);
            area.removeFromBottom (16);
            fxRow.removeFromLeft (52);
            for (int i = 0; i < 4; ++i)
            {
                auto cell = fxRow.removeFromLeft (104);
                fxLabels[i].setBounds (cell.removeFromTop (22));
                fx[i].setBounds (cell);
            }
        }
        for (int i = 0; i < 5; ++i)
        {
            auto cell = area.removeFromLeft (104);
            labels[i].setBounds (cell.removeFromTop (22));
            knobs[i].setBounds (cell);
        }
    }

private:
    // sang phim dang khop voi Cao do + Formant hien tai (ke ca khi DAW automation)
    // trang thai thu/mo luu trong state cua plugin nen DAW nho theo project
    bool isExpanded() const { return (bool) proc.state.state.getProperty ("expanded", false); }

    void applyExpanded()
    {
        shownExpanded = isExpanded();
        for (auto* c : std::initializer_list<juce::Component*> { &keyLabel, &keyBox, &scaleLabel, &scaleBox, &speedLabel, &speed })
            c->setVisible (shownExpanded);
        for (int i = 0; i < 4; ++i)
        {
            fx[i].setVisible (shownExpanded);
            fxLabels[i].setVisible (shownExpanded);
        }
        fold.setButtonText (shownExpanded ? vi ("\x54\x68\x75\x20\x67\xe1\xbb\x8d\x6e\x20\xe2\x96\xb2") : vi ("\x4d\xe1\xbb\x9f\x20\x72\xe1\xbb\x99\x6e\x67\x20\xe2\x96\xbc"));
        setSize (544, shownExpanded ? 464 : 264);
    }

    void timerCallback() override
    {
        if (shownExpanded != isExpanded())   // DAW vua nap lai project / preset
            applyExpanded();

        const float p = proc.state.getRawParameterValue ("pitch")->load();
        const float f = proc.state.getRawParameterValue ("formant")->load();
        auto light = [p, f] (juce::Button& b, float pitch, float formant)
        {
            b.setToggleState (std::abs (p - pitch) < 0.05f && std::abs (f - formant) < 0.05f,
                              juce::dontSendNotification);
        };
        light (male, -7.0f, -3.0f);
        light (female, 7.0f, 3.0f);
        light (normal, 0.0f, 0.0f);
    }

    void setup (juce::TextButton& b, const juce::String& text, float pitch, float formant, float ai)
    {
        b.setLookAndFeel (&pills);
        b.setButtonText (text);
        b.onClick = [this, pitch, formant, ai]
        {
            set ("pitch", pitch);
            set ("formant", formant);
            set ("ai", ai);
        };
        addAndMakeVisible (b);
    }
    void set (const char* id, float v)
    {
        auto* p = proc.state.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }

    GiongAIProcessor& proc;
    PillButtons pills;   // khai bao truoc cac phim de bi huy sau cung
    juce::TextButton female, male, normal, fold;
    bool shownExpanded = false;
    juce::Slider knobs[5], fx[4];
    juce::Label fxLabels[4];
    std::unique_ptr<APVTS::SliderAttachment> fxLinks[4];
    juce::Label labels[5];
    std::unique_ptr<APVTS::SliderAttachment> links[5];
    juce::Label keyLabel, scaleLabel, speedLabel;
    juce::ComboBox keyBox, scaleBox;
    juce::Slider speed;
    std::unique_ptr<APVTS::ComboBoxAttachment> keyLink, scaleLink;
    std::unique_ptr<APVTS::SliderAttachment> speedLink;
};

juce::AudioProcessorEditor* GiongAIProcessor::createEditor() { return new GiongAIEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GiongAIProcessor(); }
