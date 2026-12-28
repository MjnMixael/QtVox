#pragma once

#include <vector>

// Everything is processed as mono float at this rate. Samples may go past +/-1 between stages.
constexpr int SampleRate = 44100;

using AudioBuffer = std::vector<float>;
