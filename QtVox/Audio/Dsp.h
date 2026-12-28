#pragma once

#include <vector>

#include "Audio/AudioBuffer.h"

struct EqBand {
    enum class Type { LowShelf, HighShelf, Peak, LowPass, HighPass };

    Type type = Type::Peak;
    double frequency = 1000.0;
    double gainDb = 0.0;    // Unused by the passes
    double width = 1.0;     // Peak: octaves. Shelves: slope. Passes: Q.
};

struct CurvePoint {
    double inDb = 0.0;
    double outDb = 0.0;
};

namespace Dsp {

double toDb(double amplitude);
double fromDb(double db);

// The highest sample level; above 0 clips in the game
double peakDb(const AudioBuffer& buffer);

void applyGain(AudioBuffer& buffer, double db);
void applyEq(AudioBuffer& buffer, const EqBand& band);

// Reshapes each sample by its level. Points must be sorted by inDb; past either
// end the gain of the end point holds.
void applyCurve(AudioBuffer& buffer, const std::vector<CurvePoint>& points);

// Multiplies by a sine wave that starts at zero with the buffer
void applyRingModulation(AudioBuffer& buffer, double frequency, double amplitude);

// Keeps every sample under the ceiling. Turns down smoothly a few milliseconds ahead of a
// peak and recovers over about the release time.
void applyLimiter(AudioBuffer& buffer, double ceilingDb, double releaseMs);

// Drops everything before the first and after the last sample above the threshold.
// Leaves the buffer empty if nothing is.
void trimSilence(AudioBuffer& buffer, double thresholdDb);

// Loudness as Audacity's ReplayGain plugin measures it: the level of the loudest
// 5% of 50 ms windows after equal-loudness filtering.
double loudnessDb(const AudioBuffer& buffer);

// The loudness that plugin normalizes to with its adjustment at 0
constexpr double ReplayGainReferenceDb = -25.6;

} // namespace Dsp
