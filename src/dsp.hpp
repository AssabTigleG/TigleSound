#pragma once

#include <windows.h>
#include "shared.hpp"

namespace TigleSound {

inline constexpr int kMaxChannels = 8;
inline constexpr int kNumFilters  = 12; // 0: Bass, 1: Clarity, 2..11: 10-band EQ

struct BiquadFilter {
    bool active;
    float b0, b1, b2, a1, a2;
    float z1[kMaxChannels];
    float z2[kMaxChannels];
};

class DspEngine {
public:
    void Init(float sampleRate, int channels);
    void Reset();
    void UpdateParams(const SoundParams& p);
    void Process(float* buffer, UINT32 frames);

private:
    float m_sampleRate = 48000.0f;
    int   m_channels = 2;
    LONG  m_lastVersion = -1;

    bool  m_enabled = true;
    float m_boostGain = 1.0f;
    float m_dynamicAmt = 0.0f;

    float m_compEnv = 0.0f;
    float m_limGain = 1.0f;

    BiquadFilter m_filters[kNumFilters] = {};
};

} // namespace TigleSound
