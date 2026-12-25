#include "dsp.hpp"

namespace TigleSound {

namespace {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kLn2 = 0.69314718055994530942f;
inline constexpr float kInvLn2 = 1.44269504088896340736f;
inline constexpr float kLn10 = 2.30258509299404568402f;

float AbsF(float x) {
    return (x < 0.0f) ? -x : x;
}

float SqrtF(float x) {
    if (x <= 0.0f) return 0.0f;
    float g = x;
    for (int i = 0; i < 8; ++i) {
        g = 0.5f * (g + x / g);
    }
    return g;
}

float ExpF(float x) {
    if (x < -80.0f) return 0.0f;
    if (x > 80.0f) x = 80.0f;
    float kf = x * kInvLn2;
    int k = (kf >= 0.0f) ? static_cast<int>(kf + 0.5f) : static_cast<int>(kf - 0.5f);
    float r = x - static_cast<float>(k) * kLn2;
    float p = 1.0f + r * (1.0f + r * (0.5f + r * (0.16666667f + r * (0.04166667f + r * 0.00833333f))));
    // Multiply by 2^k via IEEE-754 exponent
    union { float f; UINT32 u; } scale;
    int expBits = k + 127;
    if (expBits <= 0) return 0.0f;
    if (expBits >= 255) expBits = 254;
    scale.u = static_cast<UINT32>(expBits) << 23;
    return p * scale.f;
}

float Pow10F(float x) {
    return ExpF(x * kLn10);
}

void SinCosF(float x, float* outSin, float* outCos) {
    // Reduce to [-pi, pi]
    const float twoPi = 2.0f * kPi;
    while (x > kPi) x -= twoPi;
    while (x < -kPi) x += twoPi;

    // Bhaskara / Taylor on [-pi/2, pi/2]
    float signCos = 1.0f;
    if (x > kPi * 0.5f) {
        x = kPi - x;
        signCos = -1.0f;
    } else if (x < -kPi * 0.5f) {
        x = -kPi - x;
        signCos = -1.0f;
    }
    float x2 = x * x;
    *outSin = x * (1.0f - x2 * (0.16666667f - x2 * (0.00833333f - x2 * 0.00019841f)));
    *outCos = signCos * (1.0f - x2 * (0.5f - x2 * (0.04166667f - x2 * 0.00138889f)));
}

void CalcPeaking(BiquadFilter* f, float sr, float freq, float q, float gainDb) {
    if (AbsF(gainDb) < 0.05f || freq >= sr * 0.48f) {
        f->active = false;
        return;
    }
    float A = Pow10F(gainDb / 40.0f);
    float w0 = 2.0f * kPi * freq / sr;
    float sn = 0.0f, cs = 1.0f;
    SinCosF(w0, &sn, &cs);
    float alpha = sn / (2.0f * q);

    float b0 = 1.0f + alpha * A;
    float b1 = -2.0f * cs;
    float b2 = 1.0f - alpha * A;
    float a0 = 1.0f + alpha / A;
    float a1 = -2.0f * cs;
    float a2 = 1.0f - alpha / A;

    float invA0 = 1.0f / a0;
    f->b0 = b0 * invA0;
    f->b1 = b1 * invA0;
    f->b2 = b2 * invA0;
    f->a1 = a1 * invA0;
    f->a2 = a2 * invA0;
    f->active = true;
}

void CalcLowShelf(BiquadFilter* f, float sr, float freq, float gainDb) {
    if (AbsF(gainDb) < 0.05f || freq >= sr * 0.48f) {
        f->active = false;
        return;
    }
    float A = Pow10F(gainDb / 40.0f);
    float w0 = 2.0f * kPi * freq / sr;
    float sn = 0.0f, cs = 1.0f;
    SinCosF(w0, &sn, &cs);
    float alpha = sn * 0.70710678f; // S = 1
    float twoSqrtAAlpha = 2.0f * SqrtF(A) * alpha;

    float b0 = A * ((A + 1.0f) - (A - 1.0f) * cs + twoSqrtAAlpha);
    float b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs);
    float b2 = A * ((A + 1.0f) - (A - 1.0f) * cs - twoSqrtAAlpha);
    float a0 = (A + 1.0f) + (A - 1.0f) * cs + twoSqrtAAlpha;
    float a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cs);
    float a2 = (A + 1.0f) + (A - 1.0f) * cs - twoSqrtAAlpha;

    float invA0 = 1.0f / a0;
    f->b0 = b0 * invA0;
    f->b1 = b1 * invA0;
    f->b2 = b2 * invA0;
    f->a1 = a1 * invA0;
    f->a2 = a2 * invA0;
    f->active = true;
}

void CalcHighShelf(BiquadFilter* f, float sr, float freq, float gainDb) {
    if (AbsF(gainDb) < 0.05f || freq >= sr * 0.48f) {
        f->active = false;
        return;
    }
    float A = Pow10F(gainDb / 40.0f);
    float w0 = 2.0f * kPi * freq / sr;
    float sn = 0.0f, cs = 1.0f;
    SinCosF(w0, &sn, &cs);
    float alpha = sn * 0.70710678f;
    float twoSqrtAAlpha = 2.0f * SqrtF(A) * alpha;

    float b0 = A * ((A + 1.0f) + (A - 1.0f) * cs + twoSqrtAAlpha);
    float b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs);
    float b2 = A * ((A + 1.0f) + (A - 1.0f) * cs - twoSqrtAAlpha);
    float a0 = (A + 1.0f) - (A - 1.0f) * cs + twoSqrtAAlpha;
    float a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cs);
    float a2 = (A + 1.0f) - (A - 1.0f) * cs - twoSqrtAAlpha;

    float invA0 = 1.0f / a0;
    f->b0 = b0 * invA0;
    f->b1 = b1 * invA0;
    f->b2 = b2 * invA0;
    f->a1 = a1 * invA0;
    f->a2 = a2 * invA0;
    f->active = true;
}

static const float kEqFreqs[kEqBands] = {
    31.0f, 62.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};

} // namespace

void DspEngine::Init(float sampleRate, int channels) {
    m_sampleRate = (sampleRate >= 8000.0f) ? sampleRate : 48000.0f;
    m_channels = (channels >= 1 && channels <= kMaxChannels) ? channels : 2;
    m_lastVersion = -1;
    Reset();
}

void DspEngine::Reset() {
    m_compEnv = 0.0f;
    m_limGain = 1.0f;
    for (int i = 0; i < kNumFilters; ++i) {
        for (int ch = 0; ch < kMaxChannels; ++ch) {
            m_filters[i].z1[ch] = 0.0f;
            m_filters[i].z2[ch] = 0.0f;
        }
    }
}

void DspEngine::UpdateParams(const SoundParams& p) {
    if (p.magic != kParamsMagic) return;
    if (p.version == m_lastVersion) return;
    m_lastVersion = p.version;

    m_enabled = (p.enabled != 0);
    int boost = p.boostPct;
    if (boost < 100) boost = 100;
    if (boost > 400) boost = 400;
    m_boostGain = static_cast<float>(boost) / 100.0f;

    int dyn = p.dynamicPct;
    if (dyn < 0) dyn = 0;
    if (dyn > 100) dyn = 100;
    m_dynamicAmt = static_cast<float>(dyn) / 100.0f;

    float bassDb = static_cast<float>(p.bassPct) * 0.09f;     // up to +9 dB
    float clarityDb = static_cast<float>(p.clarityPct) * 0.08f; // up to +8 dB
    CalcLowShelf(&m_filters[0], m_sampleRate, 80.0f, bassDb);
    CalcHighShelf(&m_filters[1], m_sampleRate, 6000.0f, clarityDb);

    for (int i = 0; i < kEqBands; ++i) {
        int db = p.eqDb[i];
        if (db < -12) db = -12;
        if (db > 12) db = 12;
        CalcPeaking(&m_filters[2 + i], m_sampleRate, kEqFreqs[i], 1.414f, static_cast<float>(db));
    }
}

void DspEngine::Process(float* buffer, UINT32 frames) {
    if (!m_enabled || !buffer || frames == 0) return;

    const float compAttack  = 1.0f - ExpF(-1.0f / (0.002f * m_sampleRate));
    const float compRelease = 1.0f - ExpF(-1.0f / (0.080f * m_sampleRate));
    const float limRelease  = 1.0f - ExpF(-1.0f / (0.050f * m_sampleRate));
    const float ceiling     = 0.944f; // -0.5 dBFS

    const int chCount = m_channels;
    for (UINT32 n = 0; n < frames; ++n) {
        float* frame = buffer + n * static_cast<UINT32>(chCount);
        float framePeak = 0.0f;

        for (int ch = 0; ch < chCount; ++ch) {
            float x = frame[ch];

            // Biquad EQ + Bass + Clarity
            for (int f = 0; f < kNumFilters; ++f) {
                BiquadFilter& bq = m_filters[f];
                if (!bq.active) continue;
                float y = bq.b0 * x + bq.z1[ch];
                float nz1 = bq.b1 * x - bq.a1 * y + bq.z2[ch];
                float nz2 = bq.b2 * x - bq.a2 * y;
                // Flush denormals
                bq.z1[ch] = (AbsF(nz1) < 1e-18f) ? 0.0f : nz1;
                bq.z2[ch] = (AbsF(nz2) < 1e-18f) ? 0.0f : nz2;
                x = y;
            }

            // Apply boost gain
            x *= m_boostGain;
            frame[ch] = x;

            float ax = AbsF(x);
            if (ax > framePeak) framePeak = ax;
        }

        // Dynamic Boost (upward/downward soft-knee loudness)
        if (m_dynamicAmt > 0.001f) {
            float coeff = (framePeak > m_compEnv) ? compAttack : compRelease;
            m_compEnv += coeff * (framePeak - m_compEnv);
            if (m_compEnv < 1e-6f) m_compEnv = 1e-6f;

            // Boost quiet signals up to +6 dB (2.0x) scaled by dynamicAmt
            float targetGain = 1.0f;
            if (m_compEnv < 0.35f) {
                float boostFactor = 1.0f + m_dynamicAmt * (1.0f - m_compEnv / 0.35f) * 1.1f;
                targetGain = boostFactor;
            }
            for (int ch = 0; ch < chCount; ++ch) {
                frame[ch] *= targetGain;
            }
            framePeak *= targetGain;
        }

        // Brickwall Peak Limiter
        float desiredLim = 1.0f;
        if (framePeak > ceiling) {
            desiredLim = ceiling / framePeak;
        }
        if (desiredLim < m_limGain) {
            m_limGain = desiredLim; // instant attack
        } else {
            m_limGain += limRelease * (desiredLim - m_limGain);
        }

        for (int ch = 0; ch < chCount; ++ch) {
            float s = frame[ch] * m_limGain;
            if (s > 0.96f) s = 0.96f;
            else if (s < -0.96f) s = -0.96f;
            frame[ch] = s;
        }
    }
}

} // namespace TigleSound
