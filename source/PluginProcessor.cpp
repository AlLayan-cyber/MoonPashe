#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"
#include "Config.h"

using namespace moonphase;

namespace
{
    constexpr const char* stateTag = "MOON_PHASE_STATE";
    constexpr int stateVersion = 1;
}

//==============================================================================
// dst = a * dst + b * wet, t = ramped gain 0..1, a = cos (pi t / 2) k, b = sin (pi t / 2) k,
// k = 1 / sqrt (a^2 + b^2 + 2 a b rho): the mix keeps the level for any correlation rho
// (rho = 1 -> a + b = 1, the plain linear crossfade; rho = 0 -> constant power).
// rho is measured on the signals, smoothed over blocks; k is interpolated across a block.
void MoonPhaseAudioProcessor::Crossfader::mix (juce::AudioBuffer<float>& dst, const juce::AudioBuffer<float>& wet,
                                               int numChannels, int start, int num) noexcept
{
    if (num <= 0)
        return;

    if (! gain.isSmoothing())
    {
        const float g = gain.getCurrentValue();
        if (g <= 0.0f)
            return;
        for (int c = 0; c < numChannels; ++c)
        {
            if (g >= 1.0f)
                dst.copyFrom (c, start, wet, c, start, num);
            else
            {
                float* d = dst.getWritePointer (c, start);
                const float* w = wet.getReadPointer (c, start);
                for (int i = 0; i < num; ++i)
                    d[i] += g * (w[i] - d[i]);
            }
        }
        return;
    }

    // correlation of the two signals in this block
    double e1 = 0.0, e2 = 0.0, cr = 0.0;
    for (int c = 0; c < numChannels; ++c)
    {
        const float* d = dst.getReadPointer (c, start);
        const float* w = wet.getReadPointer (c, start);
        for (int i = 0; i < num; ++i)
        {
            e1 += (double) d[i] * d[i];
            e2 += (double) w[i] * w[i];
            cr += (double) d[i] * w[i];
        }
    }
    const double r = (e1 > 1.0e-12 && e2 > 1.0e-12) ? juce::jlimit (-1.0, 1.0, cr / std::sqrt (e1 * e2)) : 1.0;
    const double rhoStart = rho;
    const double rhoEnd = rho + 0.5 * (r - rho);

    // k is exact for every sample (so t = 0 or 1 gives exactly the one signal);
    // only rho glides across the block
    const double pi = juce::MathConstants<double>::pi;
    for (int i = start; i < start + num; ++i)
    {
        const double t0 = gain.getNextValue();
        const double t = t0 * t0 * (3.0 - 2.0 * t0);       // smoothstep: the gains start and end without a kink
        const double rh = rhoStart + (rhoEnd - rhoStart) * (double) (i - start + 1) / (double) num;
        const double a = std::cos (0.5 * pi * t), b = std::sin (0.5 * pi * t);
        const double k = 1.0 / std::sqrt (juce::jmax (0.25, a * a + b * b + 2.0 * a * b * rh));
        for (int c = 0; c < numChannels; ++c)
        {
            float* d = dst.getWritePointer (c);
            d[i] = (float) (k * (a * d[i] + b * wet.getSample (c, i)));
        }
    }
    rho = rhoEnd;
}

//==============================================================================
// Polls for finished captures and analyses them off the audio thread. Polling
// (instead of a signal from the audio thread) keeps the audio thread lock-free.
class MoonPhaseAudioProcessor::AnalysisThread : public juce::Thread
{
public:
    explicit AnalysisThread (MoonPhaseAudioProcessor& p) : juce::Thread ("MOON PHASE analysis"), owner (p) {}

    void run() override
    {
        while (! threadShouldExit())
        {
            owner.runPendingAnalysis();
            wait (20);
        }
    }

private:
    MoonPhaseAudioProcessor& owner;
};

//==============================================================================
MoonPhaseAudioProcessor::MoonPhaseAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", param::createLayout())
{
    taOnParam     = apvts.getRawParameterValue (param::trackAlignOn);
    scOnParam     = apvts.getRawParameterValue (param::stereoOn);
    bypassParam   = apvts.getRawParameterValue (param::bypass);
    originalParam = apvts.getRawParameterValue (param::listenOriginal);
    deltaParam    = apvts.getRawParameterValue (param::listenDelta);
    monoParam     = apvts.getRawParameterValue (param::monoCheck);
    taDelayParam  = apvts.getRawParameterValue (param::trackAlignDelay);
    taInvertParam = apvts.getRawParameterValue (param::trackAlignInvert);
    taRotationParam   = apvts.getRawParameterValue (param::trackAlignRotation);
    taRotationHzParam = apvts.getRawParameterValue (param::trackAlignRotationHz);
    taFollowParam     = apvts.getRawParameterValue (param::trackAlignFollow);
    scAmountParam = apvts.getRawParameterValue (param::stereoAmount);
    scDelayParam  = apvts.getRawParameterValue (param::stereoDelay);
    for (int b = 0; b < numStereoBands; ++b)
    {
        scRotParam[(size_t) b]   = apvts.getRawParameterValue (param::stereoBandRotation (b));
        scWidthParam[(size_t) b] = apvts.getRawParameterValue (param::stereoBandWidth (b));
        scBalParam[(size_t) b]   = apvts.getRawParameterValue (param::stereoBandBalance (b));
    }

    analysisThread = std::make_unique<AnalysisThread> (*this);
    analysisThread->startThread (juce::Thread::Priority::low);

    startTimerHz (20);
}

MoonPhaseAudioProcessor::~MoonPhaseAudioProcessor()
{
    stopTimer();
    analysisThread->stopThread (5000);
}

//==============================================================================
bool MoonPhaseAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void MoonPhaseAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    maxBlockSize = juce::jmax (1, samplesPerBlock);
    numMainChannels = juce::jmax (1, getMainBusNumInputChannels());
    lookaheadSamples = (int) std::lround (config::lookaheadMs * 0.001 * sampleRate);
    const int fadeSamples = juce::jmax (1, (int) std::lround (config::switchFadeMs * 0.001 * sampleRate));

    {
        // The analysis thread must not read the capture buffers while they are reallocated.
        const juce::ScopedLock sl (analysisLock);
        trackAlign.prepare (sampleRate, numMainChannels, lookaheadSamples, fadeSamples,
                            (int) std::lround (config::analysisSeconds * sampleRate));
    }
    {
        const juce::ScopedLock sl (analysisLock);
        stereoCorrect.prepare (sampleRate, numMainChannels, (int) std::lround (config::stereoAnalysisSeconds * sampleRate));
    }

    const bool taOn = taOnParam->load() > 0.5f;
    taLatency = trackAlign.getLatencySamples();
    trackAlign.setCorrection (currentShiftSamples (sampleRate), taInvertParam->load() > 0.5f,
                              taRotationParam->load(), taRotationHzParam->load(), taFollowParam->load() > 0.5f);
    const int scLat = StereoCorrectEngine::latencySamples;
    // Constant latency (TRACK ALIGN on or off): switching a block never makes the host
    // re-compensate, so nothing jumps in time.
    dryDelay.prepare (numMainChannels, taLatency + scLat, fadeSamples);
    dryDelay.setDelayImmediate (taLatency + scLat);
    taDelay.prepare (numMainChannels, taLatency, fadeSamples);
    taDelay.setDelayImmediate (taLatency);
    scDelay.prepare (numMainChannels, scLat, fadeSamples);
    scDelay.setDelayImmediate (scLat);
    stereoCorrect.setSettings (getEffectiveStereoSettings());

    dryBuffer.setSize (numMainChannels, maxBlockSize, false, true, false);
    wetBuffer.setSize (numMainChannels, maxBlockSize, false, true, false);

    const double fadeSec = config::switchFadeMs * 0.001;
    for (auto* f : { &taFade, &scFade, &originalFade })
    {
        f->gain.reset (sampleRate, fadeSec);
        f->rho = 1.0;
    }
    deltaGain.reset (sampleRate, fadeSec);
    monoGain.reset (sampleRate, fadeSec);
    taFade.gain.setCurrentAndTargetValue (taOn ? 1.0f : 0.0f);
    scFade.gain.setCurrentAndTargetValue (scOnParam->load() > 0.5f ? 1.0f : 0.0f);
    originalFade.gain.setCurrentAndTargetValue ((bypassParam->load() > 0.5f || originalParam->load() > 0.5f) ? 1.0f : 0.0f);
    deltaGain.setCurrentAndTargetValue (deltaParam->load() > 0.5f ? 1.0f : 0.0f);
    monoGain.setCurrentAndTargetValue (monoParam->load() > 0.5f ? 1.0f : 0.0f);

    taActive = scActive = false;
    taWarmup = 0;

    latencySamplesShared.store (taLatency);
    sampleRateShared.store (sampleRate);
    prepared = true;
    preparedShared.store (true);

    setLatencySamples (taLatency + StereoCorrectEngine::latencySamples);
}

void MoonPhaseAudioProcessor::syncLatencyWithHost()
{
    if (! preparedShared.load())
        return;

    const int wanted = latencySamplesShared.load() + StereoCorrectEngine::latencySamples;   // constant

    if (wanted != getLatencySamples())
        setLatencySamples (wanted);
}

bool MoonPhaseAudioProcessor::isSidechainConnected() const
{
    if (getBusCount (true) < 2)
        return false;

    const auto* bus = getBus (true, 1);
    return bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
}

//==============================================================================
void MoonPhaseAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processInternal (buffer, false);
}

void MoonPhaseAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processInternal (buffer, true);
}

void MoonPhaseAudioProcessor::processInternal (juce::AudioBuffer<float>& buffer, bool hostBypassed)
{
    juce::ScopedNoDenormals noDenormals;
    lastProcessMs.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed);

    if (! prepared)
        return;

    // Hosts may send blocks larger than announced: process in chunks so that
    // the preallocated buffers are always large enough.
    const int total = buffer.getNumSamples();
    const auto t0 = juce::Time::getHighResolutionTicks();

    for (int start = 0; start < total; start += maxBlockSize)
    {
        const int len = juce::jmin (maxBlockSize, total - start);
        juce::AudioBuffer<float> chunk (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, len);
        processChunk (chunk, hostBypassed);
    }

    const double sr = sampleRateShared.load (std::memory_order_relaxed);
    if (total > 0 && sr > 0.0)
    {
        const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        const double load = used / (total / sr);
        cpuSmoothed += 0.05 * (load - cpuSmoothed);
        cpuLoad.store ((float) cpuSmoothed, std::memory_order_relaxed);
    }
}

void MoonPhaseAudioProcessor::processChunk (juce::AudioBuffer<float>& chunk, bool hostBypassed)
{
    auto main = getBusBuffer (chunk, true, 0);
    const int n = main.getNumSamples();
    const int numCh = juce::jmin (main.getNumChannels(), numMainChannels);

    // Constructed (not assigned) so that no audio data is copied/allocated.
    const bool sidechainConnected = isSidechainConnected();
    juce::AudioBuffer<float> sidechain = sidechainConnected ? getBusBuffer (chunk, true, 1)
                                                            : juce::AudioBuffer<float>();
    const juce::AudioBuffer<float>* sidechainPtr = sidechainConnected ? &sidechain : nullptr;

    const bool taOn = taOnParam->load() > 0.5f;
    const bool scOn = scOnParam->load() > 0.5f;
    const bool original = hostBypassed || bypassParam->load() > 0.5f || originalParam->load() > 0.5f;

    // Original signal, aligned to the latency the host is compensating.
    juce::AudioBuffer<float> dry (dryBuffer.getArrayOfWritePointers(), numCh, 0, n);
    for (int c = 0; c < numCh; ++c)
        dry.copyFrom (c, 0, main, c, 0, n);
    dryDelay.process (dry, numCh, n);

    juce::AudioBuffer<float> wet (wetBuffer.getArrayOfWritePointers(), numCh, 0, n);

    // ---- TRACK ALIGN (does no work while off and fully faded out)
    auto& taGain = taFade.gain;
    if (taOn || taGain.isSmoothing() || taGain.getCurrentValue() > 0.0f)
    {
        if (! taActive)
        {
            trackAlign.reset();
            taActive = true;
            // Switching on from fully off: let the delay line fill first,
            // otherwise the fade-in would cross into its empty (silent) part.
            taWarmup = (taOn && taGain.getCurrentValue() <= 0.0f) ? taLatency : 0;
        }

        for (int c = 0; c < numCh; ++c)
            wet.copyFrom (c, 0, main, c, 0, n);
        trackAlign.setCorrection (currentShiftSamples (sampleRateShared.load (std::memory_order_relaxed)),
                                  taInvertParam->load() > 0.5f, taRotationParam->load(), taRotationHzParam->load(), taFollowParam->load() > 0.5f);
        trackAlign.process (wet, sidechainPtr);

        int start = 0;
        if (! taOn)
            taWarmup = 0;
        if (taWarmup > 0)
        {
            start = juce::jmin (n, taWarmup);
            taWarmup -= start;
        }

        taDelay.process (main, numCh, n);          // the block's latency also while it is off
        taGain.setTargetValue (taOn && taWarmup == 0 ? 1.0f : 0.0f);
        taFade.mix (main, wet, numCh, start, n - start);
    }
    else
    {
        taActive = false;
        taWarmup = 0;
        taDelay.process (main, numCh, n);
    }

    // ---- STEREO CORRECT (does no work while off and fully faded out)
    auto& scGain = scFade.gain;
    scGain.setTargetValue (scOn ? 1.0f : 0.0f);
    if (scOn || scGain.isSmoothing() || scGain.getCurrentValue() > 0.0f)
    {
        stereoCorrect.setSettings (getEffectiveStereoSettings());
        if (! scActive)
        {
            stereoCorrect.reset();
            scActive = true;
            // switching on from fully off: its delay line must fill before the fade-in
            scWarmup = (scOn && scGain.getCurrentValue() <= 0.0f) ? StereoCorrectEngine::latencySamples : 0;
        }

        for (int c = 0; c < numCh; ++c)
            wet.copyFrom (c, 0, main, c, 0, n);
        stereoCorrect.process (wet);
        scDelay.process (main, numCh, n);          // the block's constant latency also when it is faded out
        int start = 0;
        if (! scOn) scWarmup = 0;
        if (scWarmup > 0)
        {
            start = juce::jmin (n, scWarmup);
            scWarmup -= start;
        }
        if (scWarmup > 0 || start > 0)
            scGain.setTargetValue (scWarmup == 0 && scOn ? 1.0f : 0.0f);
        scFade.mix (main, wet, numCh, start, n - start);
    }
    else
    {
        scActive = false;
        scWarmup = 0;
        scDelay.process (main, numCh, n);
    }

    // ---- BYPASS / ORIGINAL: crossfade to the latency-aligned original
    originalFade.gain.setTargetValue (original ? 1.0f : 0.0f);
    originalFade.mix (main, dry, numCh, 0, n);

    // ---- monitoring: difference (what the plugin changed) and mono fold-down
    deltaGain.setTargetValue (deltaParam->load() > 0.5f ? 1.0f : 0.0f);
    if (deltaGain.isSmoothing() || deltaGain.getCurrentValue() > 0.0f)
        for (int i = 0; i < n; ++i)
        {
            const float g = deltaGain.getNextValue();
            for (int c = 0; c < numCh; ++c)
                main.getWritePointer (c)[i] -= g * dry.getSample (c, i);
        }

    monoGain.setTargetValue (monoParam->load() > 0.5f ? 1.0f : 0.0f);
    if (numCh >= 2 && (monoGain.isSmoothing() || monoGain.getCurrentValue() > 0.0f))
    {
        float* l = main.getWritePointer (0);
        float* r = main.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float g = monoGain.getNextValue();
            const float m = 0.5f * (l[i] + r[i]);
            l[i] += g * (m - l[i]);
            r[i] += g * (m - r[i]);
        }
    }
}

//==============================================================================
SignalStatus MoonPhaseAudioProcessor::getTrackAlignMainStatus() const noexcept
{
    return taOnParam->load() > 0.5f ? trackAlign.getMainStatus() : SignalStatus::BlockOff;
}

SignalStatus MoonPhaseAudioProcessor::getTrackAlignSidechainStatus() const noexcept
{
    if (taOnParam->load() <= 0.5f)
        return SignalStatus::BlockOff;

    if (! isSidechainConnected())
        return SignalStatus::SidechainNotConnected;

    return trackAlign.getSidechainStatus();
}

SignalStatus MoonPhaseAudioProcessor::getStereoStatus() const noexcept
{
    return scOnParam->load() > 0.5f ? stereoCorrect.getStatus() : SignalStatus::BlockOff;
}

bool MoonPhaseAudioProcessor::isAudioFlowing() const noexcept
{
    const auto last = lastProcessMs.load (std::memory_order_relaxed);
    return last != 0 && juce::Time::getMillisecondCounter() - last < config::audioFlowTimeoutMs;
}

juce::AudioProcessorParameter* MoonPhaseAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter (param::bypass);
}

//==============================================================================
juce::Point<int> MoonPhaseAudioProcessor::getSavedEditorSize() const
{
    const auto& s = apvts.state;
    return { (int) s.getProperty ("uiWidth", 1200), (int) s.getProperty ("uiHeight", 800) };
}

void MoonPhaseAudioProcessor::setSavedEditorSize (int width, int height)
{
    apvts.state.setProperty ("uiWidth", width, nullptr);
    apvts.state.setProperty ("uiHeight", height, nullptr);
}

void MoonPhaseAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    saveStereoExtras();
    juce::XmlElement root (stateTag);
    root.setAttribute ("version", stateVersion);

    if (auto xml = apvts.copyState().createXml())
        root.addChildElement (xml.release());

    copyXmlToBinary (root, destData);
}

void MoonPhaseAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto root = getXmlFromBinary (data, sizeInBytes);

    if (root == nullptr || ! root->hasTagName (stateTag))
        return;

    if (auto* params = root->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*params));
    loadStereoExtras();
    StereoSolution sol;
    {
        const juce::ScopedLock rl (resultLock);
        sol = latestSolution;
    }
    setActiveSmooth (sol);
}

void MoonPhaseAudioProcessor::setActiveSmooth (const StereoSolution& sol)
{
    const juce::SpinLock::ScopedLockType sl (smoothLock);
    if (sol.smoothUsed)
        activeSmooth = sol.smoothTable;
    else
        activeSmooth = {};
}

//==============================================================================
// STEREO CORRECT: the optimizer's decision and the AUTO/MANUAL flags live in the
// project state (child "STEREO") so a reopened project shows what was done.
void MoonPhaseAudioProcessor::saveStereoExtras()
{
    auto st = apvts.state.getOrCreateChildWithName ("STEREO", nullptr);
    for (int u = 0; u < numStereoUnits; ++u)
        st.setProperty ("manual" + juce::String (u), stereoManual[(size_t) u].load(), nullptr);

    StereoSolution sol;
    bool has = false;
    {
        const juce::ScopedLock rl (resultLock);
        sol = latestSolution;
        has = hasSolution;
    }
    st.setProperty ("hasSolution", has, nullptr);
    if (! has)
        return;
    {
        juce::StringArray v;
        for (const auto& c : sol.smoothTable)
            for (const auto* cas : { &c.left, &c.right })
            {
                v.add (juce::String (cas->n));
                for (int i = 0; i < cas->n; ++i)
                {
                    v.add (juce::String (cas->s[(size_t) i].a1, 17));
                    v.add (juce::String (cas->s[(size_t) i].a2, 17));
                }
            }
        st.setProperty ("smoothUsed", sol.smoothUsed, nullptr);
        st.setProperty ("smoothTable", v.joinIntoString (" "), nullptr);
        st.setProperty ("monoOverallBefore", sol.monoOverallBefore, nullptr);
        st.setProperty ("monoOverallAfter", sol.monoOverallAfter, nullptr);
        st.setProperty ("widthBefore", sol.widthBefore, nullptr);
        st.setProperty ("widthAfter", sol.widthAfter, nullptr);
        st.setProperty ("spectralDev", sol.spectralDeviationDb, nullptr);
    }
    st.setProperty ("status", (int) sol.status, nullptr);
    st.setProperty ("delayUsed", sol.delayUsed, nullptr);
    st.setProperty ("delayMs", sol.settings.delayMs, nullptr);
    for (int b = 0; b < numStereoBands; ++b)
    {
        const auto k = juce::String (b);
        st.setProperty ("rot" + k, sol.settings.rotationDeg[(size_t) b], nullptr);
        st.setProperty ("width" + k, sol.settings.widthPercent[(size_t) b], nullptr);
        st.setProperty ("bal" + k, sol.settings.balanceDb[(size_t) b], nullptr);
        st.setProperty ("action" + k, (int) sol.action[(size_t) b], nullptr);
        st.setProperty ("gain" + k, sol.monoGainDb[(size_t) b], nullptr);
        st.setProperty ("monoBefore" + k, sol.monoBefore[(size_t) b], nullptr);
        st.setProperty ("monoAfter" + k, sol.monoAfter[(size_t) b], nullptr);
    }
}

void MoonPhaseAudioProcessor::loadStereoExtras()
{
    const auto st = apvts.state.getChildWithName ("STEREO");
    for (int u = 0; u < numStereoUnits; ++u)
        stereoManual[(size_t) u].store (st.isValid() && (bool) st.getProperty ("manual" + juce::String (u), false));

    const juce::ScopedLock rl (resultLock);
    hasSolution = st.isValid() && (bool) st.getProperty ("hasSolution", false);
    latestSolution = StereoSolution();
    if (! hasSolution)
        return;
    latestSolution.status = (StereoSolutionStatus) (int) st.getProperty ("status", 0);
    latestSolution.smoothUsed = st.getProperty ("smoothUsed", false);
    latestSolution.monoOverallBefore = st.getProperty ("monoOverallBefore", 0.0);
    latestSolution.monoOverallAfter = st.getProperty ("monoOverallAfter", 0.0);
    latestSolution.widthBefore = st.getProperty ("widthBefore", 0.0);
    latestSolution.widthAfter = st.getProperty ("widthAfter", 0.0);
    latestSolution.spectralDeviationDb = st.getProperty ("spectralDev", 0.0);
    {
        juce::StringArray v;
        v.addTokens (st.getProperty ("smoothTable", "").toString(), " ", "");
        v.removeEmptyStrings();
        int pos = 0;
        auto next = [&] { return pos < v.size() ? v[pos++].getDoubleValue() : 0.0; };
        for (auto& c : latestSolution.smoothTable)
            for (auto* cas : { &c.left, &c.right })
            {
                cas->n = juce::jlimit (0, AllpassCascade::maxSections, (int) next());
                for (int i = 0; i < cas->n; ++i)
                {
                    cas->s[(size_t) i].a1 = next();
                    cas->s[(size_t) i].a2 = next();
                }
            }
    }
    latestSolution.delayUsed = st.getProperty ("delayUsed", false);
    latestSolution.settings.delayMs = st.getProperty ("delayMs", 0.0);
    for (int b = 0; b < numStereoBands; ++b)
    {
        const auto k = juce::String (b);
        latestSolution.settings.rotationDeg[(size_t) b] = st.getProperty ("rot" + k, 0.0);
        latestSolution.settings.widthPercent[(size_t) b] = st.getProperty ("width" + k, 100.0);
        latestSolution.settings.balanceDb[(size_t) b] = st.getProperty ("bal" + k, 0.0);
        latestSolution.action[(size_t) b] = (BandAction) (int) st.getProperty ("action" + k, 0);
        latestSolution.monoGainDb[(size_t) b] = st.getProperty ("gain" + k, 0.0);
        latestSolution.monoBefore[(size_t) b] = st.getProperty ("monoBefore" + k, 0.0);
        latestSolution.monoAfter[(size_t) b] = st.getProperty ("monoAfter" + k, 0.0);
    }
}

void MoonPhaseAudioProcessor::setParamPlain (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void MoonPhaseAudioProcessor::writeAutoToParams (int unit, const StereoSolution& sol)
{
    if (unit == stereoDelayUnit)
    {
        setParamPlain (param::stereoDelay, (float) sol.settings.delayMs);
        return;
    }
    setParamPlain (param::stereoBandRotation (unit), (float) sol.settings.rotationDeg[(size_t) unit]);
    setParamPlain (param::stereoBandWidth (unit), (float) sol.settings.widthPercent[(size_t) unit]);
    setParamPlain (param::stereoBandBalance (unit), (float) sol.settings.balanceDb[(size_t) unit]);
}

void MoonPhaseAudioProcessor::setStereoManual (int unit, bool manual)
{
    if (unit >= 0 && unit < numStereoUnits)
        stereoManual[(size_t) unit].store (manual);
}

void MoonPhaseAudioProcessor::resetStereoUnitToAuto (int unit)
{
    if (unit < 0 || unit >= numStereoUnits)
        return;
    StereoSolution sol;
    {
        const juce::ScopedLock rl (resultLock);
        sol = latestSolution;
    }
    stereoManual[(size_t) unit].store (false);
    writeAutoToParams (unit, sol);     // without a solution: neutral values
}

void MoonPhaseAudioProcessor::resetAllStereoToAuto()
{
    for (int u = 0; u < numStereoUnits; ++u)
        resetStereoUnitToAuto (u);
}

bool MoonPhaseAudioProcessor::applyPendingStereoSolution()
{
    if (! solutionPending.exchange (false))
        return false;
    StereoSolution sol;
    {
        const juce::ScopedLock rl (resultLock);
        sol = latestSolution;
    }
    for (int u = 0; u < numStereoUnits; ++u)
        if (! stereoManual[(size_t) u].load())
            writeAutoToParams (u, sol);
    setActiveSmooth (sol);
    return true;
}

StereoSettings MoonPhaseAudioProcessor::getEffectiveStereoSettings() const noexcept
{
    StereoSettings s;
    const double a = juce::jlimit (0.0, 1.0, (double) scAmountParam->load() * 0.01);
    // Parameter snapping (start + n * interval) may leave tiny residues instead of the exact
    // neutral value, depending on the compiler (fused multiply-add on Apple silicon gives
    // e.g. 0.0000027 deg instead of 0). Values that close to neutral ARE neutral: otherwise
    // the band path would be engaged with "no" correction.
    auto snap = [] (double v, double neutral, double tolerance) { return std::abs (v - neutral) < tolerance ? neutral : v; };
    s.delayMs = snap (a * scDelayParam->load(), 0.0, 1.0e-4);
    for (int b = 0; b < numStereoBands; ++b)
    {
        s.rotationDeg[(size_t) b] = snap (a * scRotParam[(size_t) b]->load(), 0.0, 1.0e-3);
        s.widthPercent[(size_t) b] = snap (100.0 + a * (scWidthParam[(size_t) b]->load() - 100.0), 100.0, 1.0e-3);
        s.balanceDb[(size_t) b] = snap (a * scBalParam[(size_t) b]->load(), 0.0, 1.0e-4);
    }
    // smooth correction: the precomputed entry for this AMOUNT (10 % steps); the audio
    // thread never waits for the lock, it keeps the previous entry instead
    {
        const juce::SpinLock::ScopedTryLockType tl (smoothLock);
        if (tl.isLocked())
            lastSmooth = activeSmooth[(size_t) juce::jlimit (0, 10, (int) std::lround (a * 10.0))];
    }
    s.smooth = lastSmooth;
    return s;
}

//==============================================================================
void MoonPhaseAudioProcessor::requestTrackAlignAnalysis()
{
    if (taOnParam->load() > 0.5f)
        trackAlign.requestCapture();
}

double MoonPhaseAudioProcessor::currentShiftSamples (double sampleRate) const noexcept
{
    const double ms = taDelayParam->load();
    return std::abs (ms) < 1.0e-4 ? 0.0 : ms * 0.001 * sampleRate;     // snapping residue = 0 (see getEffectiveStereoSettings)
}

bool MoonPhaseAudioProcessor::applyTrackAlignResult()
{
    const auto v = getTrackAlignAnalysis();
    if (v.status != AnalysisStatus::Result)
        return false;

    auto set = [this] (const char* id, float plainValue)
    {
        auto* p = apvts.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
        p->endChangeGesture();
    };

    set (param::trackAlignDelay, (float) v.result.delayMs);
    set (param::trackAlignInvert, v.result.invert ? 1.0f : 0.0f);
    set (param::trackAlignRotationHz, (float) v.result.rotationHz);
    set (param::trackAlignRotation, (float) v.result.rotationDeg);
    return true;
}

double MoonPhaseAudioProcessor::getTrackAlignDelayMs() const noexcept { return taDelayParam->load(); }
bool MoonPhaseAudioProcessor::getTrackAlignInvert() const noexcept    { return taInvertParam->load() > 0.5f; }
double MoonPhaseAudioProcessor::getTrackAlignRotationDeg() const noexcept { return taRotationParam->load(); }
double MoonPhaseAudioProcessor::getTrackAlignRotationHz() const noexcept  { return taRotationHzParam->load(); }

bool MoonPhaseAudioProcessor::runPendingAnalysis()
{
    const juce::ScopedLock sl (analysisLock);
    bool ran = false;

    if (stereoCorrect.getCaptureState() == StereoCorrectEngine::CaptureState::Ready)
    {
        const double sr = sampleRateShared.load();
        auto stereo = analyzeStereo (stereoCorrect.getCapturedLeft(), stereoCorrect.getCapturedRight(),
                                     stereoCorrect.getCaptureLength(), sr);
        std::array<bool, numStereoBands> manual {};
        for (int b = 0; b < numStereoBands; ++b)
            manual[(size_t) b] = stereoManual[(size_t) b].load();
        auto solution = optimizeStereo (stereoCorrect.getCapturedLeft(), stereoCorrect.getCapturedRight(),
                                        stereoCorrect.getCaptureLength(), sr, stereo, manual);
        stereoCorrect.releaseCapture();
        {
            const juce::ScopedLock rl (resultLock);
            latestStereo = std::move (stereo);
            hasStereoResult = true;
            latestSolution = std::move (solution);
            hasSolution = true;
        }
        solutionPending.store (true);
        ran = true;
    }

    if (trackAlign.getCaptureState() != TrackAlignEngine::CaptureState::Ready)
        return ran;

    TrackAlignAnalysisSettings settings;
    settings.sampleRate = sampleRateShared.load();
    settings.minDelayMs = -config::lookaheadMs;
    settings.maxDelayMs = config::maxPositiveDelayMs;

    auto result = analyzeTrackAlign (trackAlign.getCapturedMain(), trackAlign.getCapturedSidechain(),
                                     trackAlign.getCaptureLength(), settings);
    trackAlign.releaseCapture();

    const juce::ScopedLock rl (resultLock);
    latestResult = std::move (result);
    hasResult = true;
    ++resultSequence;
    return true;
}

MoonPhaseAudioProcessor::AnalysisView MoonPhaseAudioProcessor::getTrackAlignAnalysis() const
{
    AnalysisView v;
    v.totalSeconds = config::analysisSeconds;

    const double sr = sampleRateShared.load();
    if (sr > 0.0)
        v.capturedSeconds = trackAlign.getCapturedSamples() / sr;

    {
        const juce::ScopedLock rl (resultLock);
        v.hasResult = hasResult;
        v.result = latestResult;
        v.resultSequence = resultSequence;
    }

    if (taOnParam->load() <= 0.5f)
    {
        v.status = AnalysisStatus::BlockOff;
        return v;
    }

    switch (trackAlign.getCaptureState())
    {
        case TrackAlignEngine::CaptureState::Ready:
            v.status = AnalysisStatus::Calculating;
            break;

        case TrackAlignEngine::CaptureState::Capturing:
            v.status = (trackAlign.isCapturePaused() || ! isAudioFlowing()) ? AnalysisStatus::WaitingForAudio
                                                                            : AnalysisStatus::Capturing;
            break;

        case TrackAlignEngine::CaptureState::Idle:
            if (trackAlign.isCaptureRequested())
                v.status = AnalysisStatus::WaitingForAudio;      // request not picked up: no audio callbacks
            else if (trackAlign.captureFailedNoSidechain())
                v.status = AnalysisStatus::SidechainNotConnected;
            else if (v.hasResult)
                v.status = v.result.status;
            else
                v.status = AnalysisStatus::Idle;
            break;
    }

    return v;
}

//==============================================================================
void MoonPhaseAudioProcessor::requestStereoAnalysis()
{
    if (scOnParam->load() > 0.5f)
        stereoCorrect.requestCapture();
}

MoonPhaseAudioProcessor::StereoView MoonPhaseAudioProcessor::getStereoAnalysis() const
{
    StereoView v;
    v.totalSeconds = config::stereoAnalysisSeconds;

    const double sr = sampleRateShared.load();
    if (sr > 0.0)
        v.capturedSeconds = stereoCorrect.getCapturedSamples() / sr;

    {
        const juce::ScopedLock rl (resultLock);
        v.hasResult = hasStereoResult;
        v.result = latestStereo;
        v.hasSolution = hasSolution;
        v.solution = latestSolution;
    }

    const bool on = scOnParam->load() > 0.5f;
    v.metersValid = on && isAudioFlowing() && stereoCorrect.getMetersValid();
    if (v.metersValid)
    {
        v.correlation = stereoCorrect.getCorrelation();
        v.monoShare = stereoCorrect.getMonoShare();
        v.widthPercent = stereoCorrect.getWidthPercent();
        v.msBalanceDb = stereoCorrect.getMsBalanceDb();
    }

    if (! on)
    {
        v.status = StereoAnalysisStatus::BlockOff;
        return v;
    }
    if (numMainChannels < 2)
    {
        v.status = StereoAnalysisStatus::NeedsStereo;
        return v;
    }

    switch (stereoCorrect.getCaptureState())
    {
        case StereoCorrectEngine::CaptureState::Ready:
            v.status = StereoAnalysisStatus::Calculating;
            break;
        case StereoCorrectEngine::CaptureState::Capturing:
            v.status = (stereoCorrect.isCapturePaused() || ! isAudioFlowing()) ? StereoAnalysisStatus::WaitingForAudio
                                                                              : StereoAnalysisStatus::Capturing;
            break;
        case StereoCorrectEngine::CaptureState::Idle:
            if (stereoCorrect.isCaptureRequested())
                v.status = StereoAnalysisStatus::WaitingForAudio;
            else if (v.hasSolution && v.solution.status == StereoSolutionStatus::Applied)
                v.status = StereoAnalysisStatus::Corrected;
            else if (v.hasSolution && v.solution.status == StereoSolutionStatus::NoSafeImprovement)
                v.status = StereoAnalysisStatus::NoSafeImprovement;
            else if (v.hasSolution && v.solution.status == StereoSolutionStatus::NotValid)
                v.status = StereoAnalysisStatus::SignalTooLow;
            else if (v.hasSolution && v.solution.status == StereoSolutionStatus::NothingToFix)
                v.status = StereoAnalysisStatus::NoProblems;
            else if (v.hasResult)
                v.status = ! v.result.valid ? StereoAnalysisStatus::SignalTooLow
                         : v.result.problemBands > 0 ? StereoAnalysisStatus::ProblemsFound
                                                     : StereoAnalysisStatus::NoProblems;
            else
                v.status = StereoAnalysisStatus::Idle;
            break;
    }
    return v;
}

//==============================================================================
juce::ValueTree MoonPhaseAudioProcessor::getABTree()
{
    return apvts.state.getOrCreateChildWithName ("AB", nullptr);
}

juce::ValueTree MoonPhaseAudioProcessor::captureABSettings() const
{
    juce::ValueTree slot ("SLOT");
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = rp->getParameterID();
            if (id != param::bypass && id != param::listenOriginal && id != param::listenDelta && id != param::monoCheck)   // monitoring controls are not part of a setting
                slot.setProperty (id, rp->getValue(), nullptr);
        }
    return slot;
}

void MoonPhaseAudioProcessor::applyABSettings (const juce::ValueTree& slot)
{
    for (int i = 0; i < slot.getNumProperties(); ++i)
    {
        const auto name = slot.getPropertyName (i);
        if (auto* p = apvts.getParameter (name.toString()))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost ((float) slot.getProperty (name));
            p->endChangeGesture();
        }
    }
}

void MoonPhaseAudioProcessor::toggleAB()
{
    auto ab = getABTree();
    const int active = (int) ab.getProperty ("active", 0);
    const juce::Identifier current (active == 0 ? "A" : "B"), other (active == 0 ? "B" : "A");

    // Store the current settings in the active slot...
    auto stored = captureABSettings();
    if (auto old = ab.getChildWithName (current); old.isValid())
        ab.removeChild (old, nullptr);
    juce::ValueTree currentSlot (current);
    currentSlot.copyPropertiesFrom (stored, nullptr);
    ab.appendChild (currentSlot, nullptr);

    // ...and switch to the other one (a new slot starts as a copy of the current one).
    ab.setProperty ("active", 1 - active, nullptr);
    if (auto otherSlot = ab.getChildWithName (other); otherSlot.isValid())
        applyABSettings (otherSlot);
}

bool MoonPhaseAudioProcessor::isSlotB() const
{
    return (int) apvts.state.getChildWithName ("AB").getProperty ("active", 0) == 1;
}

juce::AudioProcessorEditor* MoonPhaseAudioProcessor::createEditor()
{
    return new MoonPhaseAudioProcessorEditor (*this);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MoonPhaseAudioProcessor();
}
