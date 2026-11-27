#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace moonphase::param
{
    inline constexpr const char* trackAlignOn   = "ta_on";
    inline constexpr const char* stereoOn       = "sc_on";
    inline constexpr const char* bypass         = "bypass";
    inline constexpr const char* listenOriginal = "listen_original";
    inline constexpr const char* listenDelta    = "listen_delta";    // monitoring: only what the plugin changed
    inline constexpr const char* monoCheck      = "mono_check";      // monitoring: output folded to mono
    inline constexpr const char* trackAlignDelay  = "ta_delay";    // ms, negative = main earlier
    inline constexpr const char* trackAlignInvert = "ta_invert";
    inline constexpr const char* trackAlignRotation   = "ta_rotation";      // degrees, LF all-pass (A4)
    inline constexpr const char* trackAlignRotationHz = "ta_rotation_hz";   // centre frequency of the rotation
    inline constexpr const char* trackAlignFollow     = "ta_follow";        // per-hit rotation (FOLLOW)

    // STEREO CORRECT
    inline constexpr const char* stereoAmount = "sc_amount";   // 0..100 %: strength of the whole correction
    inline constexpr const char* stereoDelay  = "sc_delay";    // ms, + = R late (L is delayed)
    // per band (b = 0..5): "sc_b<b>_rot" (deg), "sc_b<b>_width" (%), "sc_b<b>_bal" (dB)
    juce::String stereoBandRotation (int band);
    juce::String stereoBandWidth (int band);
    juce::String stereoBandBalance (int band);

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
}
