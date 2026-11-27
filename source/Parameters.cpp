#include "Parameters.h"
#include "Config.h"

namespace moonphase::param
{
    juce::String stereoBandRotation (int band) { return "sc_b" + juce::String (band) + "_rot"; }
    juce::String stereoBandWidth (int band)    { return "sc_b" + juce::String (band) + "_width"; }
    juce::String stereoBandBalance (int band)  { return "sc_b" + juce::String (band) + "_bal"; }

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { trackAlignOn, 1 }, "Track Align On", true));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { stereoOn, 1 }, "Stereo Correct On", true));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { bypass, 1 }, "Bypass", false));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { listenOriginal, 1 }, "Listen Original", false));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { listenDelta, 1 }, "Listen Difference", false));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { monoCheck, 1 }, "Mono Check", false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { trackAlignDelay, 1 }, "Track Align Delay",
            juce::NormalisableRange<float> ((float) -config::lookaheadMs, (float) config::maxPositiveDelayMs, 0.01f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("ms")
                .withStringFromValueFunction ([] (float v, int) { return (v > 0.0f ? "+" : "") + juce::String (v, 2) + " ms"; })));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { trackAlignInvert, 1 }, "Track Align Phase Invert", false));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { trackAlignFollow, 1 }, "Track Align Follow", false));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { trackAlignRotation, 1 }, "Track Align Phase Rotation",
            juce::NormalisableRange<float> (0.0f, 180.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("deg")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + juce::String::fromUTF8 ("\xc2\xb0"); })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { trackAlignRotationHz, 1 }, "Track Align Rotation Frequency",
            juce::NormalisableRange<float> ((float) config::analysisBandLowHz, (float) config::analysisBandHighHz, 0.1f, 0.5f), 60.0f,
            juce::AudioParameterFloatAttributes().withLabel ("Hz")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " Hz"; })));

        const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { stereoAmount, 1 }, "Stereo Amount",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
            juce::AudioParameterFloatAttributes().withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 0) + " %"; })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { stereoDelay, 1 }, "Stereo L/R Delay",
            juce::NormalisableRange<float> ((float) -config::stereoMaxInterChannelDelayMs, (float) config::stereoMaxInterChannelDelayMs, 0.001f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("ms")
                .withStringFromValueFunction ([] (float v, int) { return (v > 0.0f ? "+" : "") + juce::String (v, 3) + " ms"; })));

        for (int b = 0; b < 6; ++b)
        {
            const auto name = "Band " + juce::String (b + 1) + " ";
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { stereoBandRotation (b), 1 }, name + "Phase Rotation",
                juce::NormalisableRange<float> (-180.0f, 180.0f, 0.1f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("deg")
                    .withStringFromValueFunction ([deg] (float v, int) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + deg; })));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { stereoBandWidth (b), 1 }, name + "Stereo Width",
                juce::NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f,
                juce::AudioParameterFloatAttributes().withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 0) + " %"; })));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { stereoBandBalance (b), 1 }, name + "Mid/Side Balance",
                juce::NormalisableRange<float> (-6.0f, 6.0f, 0.05f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("dB")
                    .withStringFromValueFunction ([] (float v, int) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; })));
        }

        return layout;
    }
}
