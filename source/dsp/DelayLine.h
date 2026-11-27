#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace moonphase
{
    // Integer multichannel delay line. A change of delay is applied with a
    // linear crossfade between the old and new read positions (no clicks).
    // All memory is allocated in prepare(); process() is realtime-safe.
    class DelayLine
    {
    public:
        void prepare (int numChannels, int maxDelaySamples, int fadeSamples)
        {
            size = juce::jmax (1, maxDelaySamples + 1);
            buffer.setSize (juce::jmax (1, numChannels), size);
            fadeLength = juce::jmax (1, fadeSamples);
            current = target = from = to = 0;
            reset();
        }

        void reset() noexcept
        {
            buffer.clear();
            writePos = 0;
            current = target;
            fading = false;
            fadePos = 0;
        }

        void setDelay (int delaySamples) noexcept          { target = juce::jlimit (0, size - 1, delaySamples); }
        void setDelayImmediate (int delaySamples) noexcept { current = target = juce::jlimit (0, size - 1, delaySamples); fading = false; }
        int  getDelay() const noexcept                     { return fading ? to : current; }

        void process (juce::AudioBuffer<float>& io, int numChannels, int numSamples) noexcept
        {
            numChannels = juce::jmin (numChannels, io.getNumChannels(), buffer.getNumChannels());

            for (int i = 0; i < numSamples; ++i)
            {
                if (! fading && target != current)
                {
                    fading = true;
                    fadePos = 0;
                    from = current;
                    to = target;
                }

                const float a = fading ? (float) fadePos / (float) fadeLength : 0.0f;

                for (int c = 0; c < numChannels; ++c)
                {
                    float* line = buffer.getWritePointer (c);
                    float* s = io.getWritePointer (c);
                    line[writePos] = s[i];

                    if (! fading)
                        s[i] = line[index (current)];
                    else
                        s[i] = (1.0f - a) * line[index (from)] + a * line[index (to)];
                }

                if (fading && ++fadePos >= fadeLength)
                {
                    fading = false;
                    current = to;
                }

                if (++writePos >= size)
                    writePos = 0;
            }
        }

    private:
        int index (int delay) const noexcept
        {
            int r = writePos - delay;
            return r < 0 ? r + size : r;
        }

        juce::AudioBuffer<float> buffer;
        int size = 1, writePos = 0, fadeLength = 1, fadePos = 0;
        int current = 0, target = 0, from = 0, to = 0;
        bool fading = false;
    };
}
