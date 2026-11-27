#include "BandAdvisor.h"
#include "BandAdvisorWeights.h"

namespace moonphase
{
    bool bandAdvisorAvailable() { return advisorweights::trained; }

    BandAdvice adviseBand (const StereoAnalysisResult& r, int band)
    {
        BandAdvice a;
        if (! advisorweights::trained || ! r.valid || r.bands[(size_t) band].cls == BandClass::NoSignal)
            return a;   // DSP fallback: no advice

        static const MlpWeights w = []
        {
            MlpWeights m;
            std::copy (std::begin (advisorweights::w1), std::end (advisorweights::w1), m.w1.begin());
            std::copy (std::begin (advisorweights::b1), std::end (advisorweights::b1), m.b1.begin());
            std::copy (std::begin (advisorweights::w2), std::end (advisorweights::w2), m.w2.begin());
            std::copy (std::begin (advisorweights::b2), std::end (advisorweights::b2), m.b2.begin());
            std::copy (std::begin (advisorweights::w3), std::end (advisorweights::w3), m.w3.begin());
            std::copy (std::begin (advisorweights::b3), std::end (advisorweights::b3), m.b3.begin());
            return m;
        }();

        const auto p = mlpForward (w, advisor::features (r, band));
        a.pInPhase = p[0];
        a.pWide = p[1];
        a.pProblem = p[2];
        a.valid = true;
        return a;
    }
}
