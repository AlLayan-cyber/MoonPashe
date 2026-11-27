// MOON PHASE - offline training of the AI-1 band advisor (spec A9).
//
// Generates synthetic stereo clips whose band labels are known by construction
// (in phase / intentionally wide / phase problem), analyses them with the plugin's
// own StereoAnalyzer, trains a small MLP on the band features and writes
// source/ai/BandAdvisorWeights.h. Deterministic (fixed seeds).
//
//   MoonPhaseTrain <path to source/ai/BandAdvisorWeights.h>

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

#include "analysis/StereoAnalyzer.h"
#include "ai/BandAdvisor.h"

using namespace moonphase;

namespace
{
    constexpr double sr = 48000.0;
    constexpr double pi = 3.141592653589793;

    struct Sample { std::array<float, advisor::numFeatures> x; int label; };

    std::vector<float> colouredNoise (int n, std::mt19937& rng)
    {
        std::normal_distribution<float> g (0.0f, 1.0f);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        const float brown = u (rng), tone = u (rng) < 0.3f ? u (rng) : 0.0f;
        std::vector<float> x ((size_t) n);
        float b = 0.0f;
        const double f0 = 40.0 + 300.0 * u (rng);
        for (int i = 0; i < n; ++i)
        {
            const float w = g (rng);
            b = 0.995f * b + 0.05f * w;
            float s = (1.0f - brown) * w * 0.3f + brown * b * 1.5f;
            if (tone > 0.0f)
                for (int h = 1; h <= 6; ++h) s += tone * 0.3f / h * (float) std::sin (2.0 * pi * f0 * h * i / sr + h);
            x[(size_t) i] = s;
        }
        float peak = 1.0e-9f;
        for (float v : x) peak = std::max (peak, std::abs (v));
        const float gain = (0.1f + 0.4f * u (rng)) / peak;
        for (auto& v : x) v *= gain;
        return x;
    }

    std::vector<float> delayed (const std::vector<float>& x, double d)
    {
        std::vector<float> y (x.size(), 0.0f);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double p = (double) i - d;
            if (p < 0) continue;
            const size_t k = (size_t) p;
            const double f = p - k;
            if (k + 1 < x.size()) y[i] = (float) ((1.0 - f) * x[k] + f * x[k + 1]);
        }
        return y;
    }

    std::vector<float> firstOrderAllpass (const std::vector<float>& x, double f0)
    {
        const double w = std::tan (pi * f0 / sr), a = (w - 1.0) / (w + 1.0);
        std::vector<float> y (x.size());
        double x1 = 0, y1 = 0;
        for (size_t i = 0; i < x.size(); ++i) { const double v = a * x[i] + x1 - a * y1; x1 = x[i]; y1 = v; y[i] = (float) v; }
        return y;
    }

    double bandCentre (int b) { return std::sqrt (stereoBandEdgesHz[(size_t) b] * stereoBandEdgesHz[(size_t) b + 1]); }

    // phase lag (deg) of the first-order all-pass at f
    double allpassLag (double f0, double f) { return 2.0 * std::atan (f / f0) * 180.0 / pi; }

    void addClip (std::vector<Sample>& out, std::mt19937& rng)
    {
        std::uniform_real_distribution<double> u (0.0, 1.0);
        const int n = (int) (3.0 * sr);
        const int scenario = (int) (u (rng) * 8.0);
        auto c = colouredNoise (n, rng);
        std::vector<float> L = c, R = c;
        std::array<int, numStereoBands> label {};
        label.fill (-1);

        switch (scenario)
        {
            case 0: // mono (+ a little independent noise)
            {
                auto e = colouredNoise (n, rng);
                for (int i = 0; i < n; ++i) R[(size_t) i] += 0.02f * e[(size_t) i];
                label.fill (0);
                break;
            }
            case 1: // centre + independent sides: label by coherence (ambiguous middle skipped)
            {
                const double a = 2.0 * u (rng);
                auto s1 = colouredNoise (n, rng), s2 = colouredNoise (n, rng);
                for (int i = 0; i < n; ++i) { L[(size_t) i] += (float) a * s1[(size_t) i]; R[(size_t) i] += (float) a * s2[(size_t) i]; }
                const double icc = 1.0 / (1.0 + a * a);
                label.fill (icc > 0.75 ? 0 : icc < 0.45 ? 1 : -1);
                break;
            }
            case 2: // Haas: R is L delayed 8..30 ms -> intentionally wide
                R = delayed (c, (0.008 + 0.022 * u (rng)) * sr);
                label.fill (1);
                break;
            case 3: // chorus-like: modulated delay
            {
                const double base = (0.008 + 0.012 * u (rng)) * sr, depth = (0.001 + 0.002 * u (rng)) * sr, rate = 0.3 + 1.7 * u (rng);
                for (int i = 0; i < n; ++i)
                {
                    const double p = i - (base + depth * std::sin (2.0 * pi * rate * i / sr));
                    if (p < 0) { R[(size_t) i] = 0.0f; continue; }
                    const size_t k = (size_t) p; const double f = p - k;
                    R[(size_t) i] = k + 1 < (size_t) n ? (float) ((1 - f) * c[k] + f * c[k + 1]) : 0.0f;
                }
                label.fill (1);
                break;
            }
            case 4: // polarity
                for (auto& v : R) v = -v * (float) (0.7 + 0.3 * u (rng));
                label.fill (2);
                break;
            case 5: // first-order all-pass on R
            {
                const double f0 = 100.0 * std::pow (60.0, u (rng));
                R = firstOrderAllpass (c, f0);
                for (int b = 0; b < numStereoBands; ++b)
                {
                    const double lag = allpassLag (f0, bandCentre (b));
                    label[(size_t) b] = lag > 75.0 ? 2 : lag < 40.0 ? 0 : -1;
                }
                break;
            }
            case 6: // short inter-channel delay 0.05..3 ms (comb in mono)
            {
                const double d = 0.00005 + 0.003 * u (rng) * u (rng);
                R = delayed (c, d * sr);
                for (int b = 0; b < numStereoBands; ++b)
                {
                    const double ph = 360.0 * bandCentre (b) * d;
                    label[(size_t) b] = ph > 75.0 ? 2 : ph < 35.0 ? 0 : -1;
                }
                break;
            }
            default: // reverb-like: centre + decorrelated decaying tails
            {
                const double wet = u (rng);
                auto t1 = colouredNoise (n, rng), t2 = colouredNoise (n, rng);
                double e1 = 0, e2 = 0;
                const double k = 1.0 - std::exp (-1.0 / (0.05 * sr));
                for (int i = 0; i < n; ++i)
                {
                    e1 += k * (t1[(size_t) i] - e1); e2 += k * (t2[(size_t) i] - e2);
                    L[(size_t) i] += (float) (wet * 3.0 * e1);
                    R[(size_t) i] += (float) (wet * 3.0 * e2);
                }
                label.fill (wet < 0.15 ? 0 : wet > 0.5 ? 1 : -1);
                break;
            }
        }

        const auto r = analyzeStereo (L.data(), R.data(), n, sr);
        if (! r.valid) return;
        for (int b = 0; b < numStereoBands; ++b)
        {
            if (label[(size_t) b] < 0 || r.bands[(size_t) b].cls == BandClass::NoSignal) continue;
            if (r.bands[(size_t) b].energyDb < -60.0) continue;
            out.push_back ({ advisor::features (r, b), label[(size_t) b] });
        }
    }

    // ---- training: softmax cross-entropy, Adam, analytic backprop
    struct Trainer
    {
        MlpWeights w, m, v;
        int step = 0;

        explicit Trainer (unsigned seed)
        {
            std::mt19937 rng (seed);
            auto init = [&rng] (float* p, size_t n, int fanIn)
            {
                std::normal_distribution<float> g (0.0f, 1.0f / std::sqrt ((float) fanIn));
                for (size_t i = 0; i < n; ++i) p[i] = g (rng);
            };
            init (w.w1.data(), w.w1.size(), advisor::numFeatures);
            init (w.w2.data(), w.w2.size(), advisor::hidden);
            init (w.w3.data(), w.w3.size(), advisor::hidden);
        }

        void train (const std::vector<Sample>& data, const std::array<float, 3>& classWeight, int epochs, unsigned seed)
        {
            using namespace advisor;
            std::mt19937 rng (seed);
            std::vector<size_t> order (data.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            constexpr int batch = 32;
            for (int e = 0; e < epochs; ++e)
            {
                std::shuffle (order.begin(), order.end(), rng);
                for (size_t start = 0; start < order.size(); start += batch)
                {
                    MlpWeights g {};
                    const size_t end = std::min (order.size(), start + batch);
                    for (size_t q = start; q < end; ++q)
                    {
                        const auto& s = data[order[q]];
                        // forward
                        std::array<float, hidden> h1 {}, h2 {};
                        for (int j = 0; j < hidden; ++j)
                        {
                            float a = w.b1[(size_t) j];
                            for (int i = 0; i < numFeatures; ++i) a += w.w1[(size_t) (j * numFeatures + i)] * s.x[(size_t) i];
                            h1[(size_t) j] = std::tanh (a);
                        }
                        for (int j = 0; j < hidden; ++j)
                        {
                            float a = w.b2[(size_t) j];
                            for (int i = 0; i < hidden; ++i) a += w.w2[(size_t) (j * hidden + i)] * h1[(size_t) i];
                            h2[(size_t) j] = std::tanh (a);
                        }
                        std::array<float, numClasses> o {};
                        float mx = -1e30f;
                        for (int k = 0; k < numClasses; ++k)
                        {
                            float a = w.b3[(size_t) k];
                            for (int i = 0; i < hidden; ++i) a += w.w3[(size_t) (k * hidden + i)] * h2[(size_t) i];
                            o[(size_t) k] = a; mx = std::max (mx, a);
                        }
                        float sum = 0; for (auto& x : o) { x = std::exp (x - mx); sum += x; }
                        for (auto& x : o) x /= sum;
                        // backward
                        const float cw = classWeight[(size_t) s.label];
                        std::array<float, numClasses> d3 {};
                        for (int k = 0; k < numClasses; ++k) d3[(size_t) k] = cw * (o[(size_t) k] - (k == s.label ? 1.0f : 0.0f));
                        std::array<float, hidden> d2 {}, d1 {};
                        for (int k = 0; k < numClasses; ++k)
                        {
                            g.b3[(size_t) k] += d3[(size_t) k];
                            for (int i = 0; i < hidden; ++i)
                            {
                                g.w3[(size_t) (k * hidden + i)] += d3[(size_t) k] * h2[(size_t) i];
                                d2[(size_t) i] += d3[(size_t) k] * w.w3[(size_t) (k * hidden + i)];
                            }
                        }
                        for (int j = 0; j < hidden; ++j) d2[(size_t) j] *= 1.0f - h2[(size_t) j] * h2[(size_t) j];
                        for (int j = 0; j < hidden; ++j)
                        {
                            g.b2[(size_t) j] += d2[(size_t) j];
                            for (int i = 0; i < hidden; ++i)
                            {
                                g.w2[(size_t) (j * hidden + i)] += d2[(size_t) j] * h1[(size_t) i];
                                d1[(size_t) i] += d2[(size_t) j] * w.w2[(size_t) (j * hidden + i)];
                            }
                        }
                        for (int j = 0; j < hidden; ++j) d1[(size_t) j] *= 1.0f - h1[(size_t) j] * h1[(size_t) j];
                        for (int j = 0; j < hidden; ++j)
                        {
                            g.b1[(size_t) j] += d1[(size_t) j];
                            for (int i = 0; i < numFeatures; ++i) g.w1[(size_t) (j * numFeatures + i)] += d1[(size_t) j] * s.x[(size_t) i];
                        }
                    }
                    adam (g, 1.0f / (float) (end - start));
                }
            }
        }

        void adam (const MlpWeights& g, float scale)
        {
            ++step;
            const float lr = 0.003f, b1 = 0.9f, b2 = 0.999f, eps = 1e-8f;
            const float c1 = 1.0f - std::pow (b1, (float) step), c2 = 1.0f - std::pow (b2, (float) step);
            auto upd = [&] (auto& p, const auto& gr, auto& mm, auto& vv)
            {
                for (size_t i = 0; i < p.size(); ++i)
                {
                    const float gi = gr[i] * scale;
                    mm[i] = b1 * mm[i] + (1 - b1) * gi;
                    vv[i] = b2 * vv[i] + (1 - b2) * gi * gi;
                    p[i] -= lr * (mm[i] / c1) / (std::sqrt (vv[i] / c2) + eps);
                }
            };
            upd (w.w1, g.w1, m.w1, v.w1); upd (w.b1, g.b1, m.b1, v.b1);
            upd (w.w2, g.w2, m.w2, v.w2); upd (w.b2, g.b2, m.b2, v.b2);
            upd (w.w3, g.w3, m.w3, v.w3); upd (w.b3, g.b3, m.b3, v.b3);
        }
    };

    template <size_t N>
    void writeArray (std::ofstream& f, const char* name, const std::array<float, N>& a)
    {
        f << "    inline constexpr float " << name << "[" << N << "] {";
        for (size_t i = 0; i < N; ++i) f << (i % 8 == 0 ? "\n        " : " ") << juce::String (a[i], 7) << "f,";
        f << "\n    };\n";
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc < 2) { std::cout << "usage: MoonPhaseTrain <BandAdvisorWeights.h>\n"; return 1; }

    std::mt19937 rng (20261128);
    std::vector<Sample> data;
    const int clips = 2400;
    for (int c = 0; c < clips; ++c)
    {
        addClip (data, rng);
        if (c % 400 == 0) std::cout << "clips " << c << " samples " << data.size() << std::endl;
    }

    // split: every 5th sample held out
    std::vector<Sample> train, test;
    for (size_t i = 0; i < data.size(); ++i) (i % 5 == 0 ? test : train).push_back (data[i]);

    std::array<int, 3> count {};
    for (auto& s : train) ++count[(size_t) s.label];
    std::array<float, 3> cw {};
    for (int k = 0; k < 3; ++k) cw[(size_t) k] = (float) train.size() / (3.0f * (float) std::max (1, count[(size_t) k]));
    std::cout << "train " << train.size() << " (in phase " << count[0] << ", wide " << count[1] << ", problem " << count[2] << "), test " << test.size() << std::endl;

    Trainer t (7);
    t.train (train, cw, 120, 11);

    // evaluation: confusion matrix of the network and of the DSP rules
    auto dspLabel = [] (const std::array<float, advisor::numFeatures>&) { return -1; };
    (void) dspLabel;
    std::array<std::array<int, 3>, 3> conf {};
    int correct = 0;
    for (auto& s : test)
    {
        const auto p = mlpForward (t.w, s.x);
        const int k = (int) (std::max_element (p.begin(), p.end()) - p.begin());
        ++conf[(size_t) s.label][(size_t) k];
        correct += k == s.label ? 1 : 0;
    }
    std::cout << "held-out accuracy " << juce::String (100.0 * correct / (double) test.size(), 1) << " %\n";
    const char* names[3] = { "in phase", "wide", "problem" };
    for (int a = 0; a < 3; ++a)
        std::cout << "  true " << names[a] << ": " << conf[(size_t) a][0] << " / " << conf[(size_t) a][1] << " / " << conf[(size_t) a][2] << "\n";

    std::ofstream f (argv[1]);
    f << "#pragma once\n// Generated by tools/TrainAdvisor.cpp (MoonPhaseTrain): AI-1 band advisor weights.\n"
      << "// Synthetic training set: " << clips << " clips, " << train.size() << " band samples; held-out accuracy "
      << juce::String (100.0 * correct / (double) test.size(), 1) << " %.\n"
      << "namespace moonphase::advisorweights\n{\n    inline constexpr bool trained = true;\n";
    writeArray (f, "w1", t.w.w1); writeArray (f, "b1", t.w.b1);
    writeArray (f, "w2", t.w.w2); writeArray (f, "b2", t.w.b2);
    writeArray (f, "w3", t.w.w3); writeArray (f, "b3", t.w.b3);
    f << "}\n";
    std::cout << "written " << argv[1] << std::endl;
    return 0;
}
