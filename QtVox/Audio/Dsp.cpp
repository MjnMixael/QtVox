#include "Audio/Dsp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>

namespace {

constexpr double Pi = 3.14159265358979323846;

struct Biquad {
    double b0, b1, b2, a0, a1, a2;
};

Biquad design(const EqBand& band)
{
    const double w = 2.0 * Pi * std::clamp(band.frequency, 1.0, SampleRate * 0.499) / SampleRate;
    const double s = std::sin(w);
    const double c = std::cos(w);
    const double A = std::pow(10.0, band.gainDb / 40.0);
    const double width = std::max(band.width, 0.01);

    switch (band.type) {
    case EqBand::Type::Peak: {
        const double alpha = s * std::sinh(std::log(2.0) / 2.0 * width * w / s);
        return { 1 + alpha * A, -2 * c, 1 - alpha * A, 1 + alpha / A, -2 * c, 1 - alpha / A };
    }
    case EqBand::Type::LowShelf:
    case EqBand::Type::HighShelf: {
        const double b = std::sqrt(std::max(0.0, (A * A + 1) / width - (A - 1) * (A - 1))) * s;
        // The high shelf is the low shelf with the cosine terms mirrored
        const double m = band.type == EqBand::Type::LowShelf ? 1.0 : -1.0;
        const double k = m * c;
        return { A * (A + 1 - k * (A - 1) + b), m * 2 * A * (A - 1 - k * (A + 1)), A * (A + 1 - k * (A - 1) - b),
            A + 1 + k * (A - 1) + b, m * -2 * (A - 1 + k * (A + 1)), A + 1 + k * (A - 1) - b };
    }
    case EqBand::Type::LowPass: {
        const double alpha = s * std::sinh(0.5 / width);
        return { (1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha };
    }
    case EqBand::Type::HighPass: {
        const double alpha = s * std::sinh(0.5 / width);
        return { (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha };
    }
    }
    return { 1, 0, 0, 1, 0, 0 };
}

} // namespace

double Dsp::toDb(double amplitude)
{
    return 20.0 * std::log10(std::max(amplitude, 1e-10));
}

double Dsp::fromDb(double db)
{
    return std::pow(10.0, db / 20.0);
}

double Dsp::peakDb(const AudioBuffer& buffer)
{
    float peak = 0;
    for (const float v : buffer)
        peak = std::max(peak, std::abs(v));
    return toDb(peak);
}

void Dsp::applyGain(AudioBuffer& buffer, double db)
{
    const float gain = float(fromDb(db));
    for (float& v : buffer)
        v *= gain;
}

void Dsp::applyEq(AudioBuffer& buffer, const EqBand& band)
{
    const Biquad q = design(band);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (float& v : buffer) {
        const double x = v;
        const double y = (q.b0 * x + q.b1 * x1 + q.b2 * x2 - q.a1 * y1 - q.a2 * y2) / q.a0;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        v = float(y);
    }
}

void Dsp::applyCurve(AudioBuffer& buffer, const std::vector<CurvePoint>& points)
{
    if (points.empty())
        return;

    const auto gainAt = [&points](double level) {
        if (level <= points.front().inDb)
            return points.front().outDb - points.front().inDb;
        for (size_t i = 1; i < points.size(); ++i) {
            const CurvePoint& a = points[i - 1];
            const CurvePoint& b = points[i];
            if (level <= b.inDb) {
                const double span = b.inDb - a.inDb;
                const double t = span > 0 ? (level - a.inDb) / span : 1.0;
                return a.outDb + t * (b.outDb - a.outDb) - level;
            }
        }
        return points.back().outDb - points.back().inDb;
    };

    for (float& v : buffer) {
        const double amplitude = std::abs(double(v));
        if (amplitude > 1e-7)
            v = float(v * fromDb(gainAt(toDb(amplitude))));
    }
}

void Dsp::applyRingModulation(AudioBuffer& buffer, double frequency, double amplitude)
{
    const double step = 2.0 * Pi * frequency / SampleRate;
    for (size_t i = 0; i < buffer.size(); ++i)
        buffer[i] = float(double(buffer[i]) * amplitude * std::sin(step * double(i)));
}

void Dsp::applyLimiter(AudioBuffer& buffer, double ceilingDb, double releaseMs)
{
    constexpr size_t LookAhead = SampleRate * 5 / 1000;
    const double ceiling = fromDb(ceilingDb);
    const double recovery = 1.0 - std::exp(-1000.0 / (std::max(1.0, releaseMs) * SampleRate));
    const size_t size = buffer.size();
    const auto needed = [&buffer, ceiling](size_t i) {
        const double level = std::abs(double(buffer[i]));
        return level > ceiling ? ceiling / level : 1.0;
    };

    // held[i] is the least gain any sample in the next stretch needs, and averaging over the
    // stretch before a sample ramps to it. Every value averaged is at or under what that
    // sample needs, so nothing gets over the ceiling. Index i stands for i - LookAhead.
    std::vector<double> held(size + LookAhead);
    std::deque<size_t> lowest;      // Samples that could be the least, in rising order of gain
    double gain = 1.0;
    for (size_t i = 0; i < held.size(); ++i) {
        if (i < size) {
            while (!lowest.empty() && needed(lowest.back()) >= needed(i))
                lowest.pop_back();
            lowest.push_back(i);
        }
        while (!lowest.empty() && lowest.front() + LookAhead < i)
            lowest.pop_front();
        const double least = lowest.empty() ? 1.0 : needed(lowest.front());
        gain = std::min(least, gain + (1.0 - gain) * recovery);
        held[i] = gain;
    }
    double sum = 0;
    for (size_t i = 0; i < LookAhead; ++i)
        sum += held[i];
    for (size_t i = 0; i < size; ++i) {
        sum += held[i + LookAhead];
        const double limited = double(buffer[i]) * sum / double(LookAhead + 1);
        sum -= held[i];
        // Only rounding is left to catch
        buffer[i] = float(std::clamp(limited, -ceiling, ceiling));
    }
}

void Dsp::trimSilence(AudioBuffer& buffer, double thresholdDb)
{
    const double threshold = fromDb(thresholdDb);
    const auto loud = [threshold](float v) { return std::abs(double(v)) > threshold; };
    const auto first = std::find_if(buffer.begin(), buffer.end(), loud);
    const auto last = std::find_if(buffer.rbegin(), buffer.rend(), loud).base();
    if (first == buffer.end()) {
        buffer.clear();
        return;
    }
    buffer = AudioBuffer(first, last);
}

double Dsp::loudnessDb(const AudioBuffer& buffer)
{
    // Equal-loudness curve
    static const EqBand Curve[] = {
        { EqBand::Type::LowPass, 4000, 0, 0.9 },
        { EqBand::Type::HighPass, 140, 0, 0.5 },
        { EqBand::Type::LowShelf, 2200, -6, 2 },
        { EqBand::Type::Peak, 1400, -4, 1 },
        { EqBand::Type::Peak, 10000, -10, 1 },
        { EqBand::Type::Peak, 12000, 14, 0.7 },
        { EqBand::Type::HighPass, 20, 0, 0.7071 },
        { EqBand::Type::LowPass, 16000, 0, 0.7071 },
    };
    AudioBuffer filtered = buffer;
    for (const EqBand& band : Curve)
        applyEq(filtered, band);

    // Count 50 ms windows by level, in tenths of a dB below full scale
    constexpr size_t Window = SampleRate / 20;
    constexpr int Lowest = 960;
    std::array<int, Lowest + 1> levels{};
    int windows = 0;
    for (size_t start = 0; start < filtered.size(); start += Window) {
        const size_t end = std::min(filtered.size(), start + Window);
        double sum = 0;
        for (size_t i = start; i < end; ++i)
            sum += double(filtered[i]) * filtered[i];
        const double level = std::min(0.0, toDb(std::sqrt(sum / double(Window))));
        ++levels[size_t(std::min<long>(Lowest, std::lround(-10.0 * level)))];
        ++windows;
    }

    // The step past the 95% mark comes from the plugin, kept so results match it
    int level = Lowest;
    int count = 0;
    while (level >= 0 && count < windows * 0.95)
        count += levels[size_t(level--)];
    return -0.1 * level;
}
