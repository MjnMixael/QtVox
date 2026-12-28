#pragma once

#include <QJsonObject>
#include <QString>

#include <random>
#include <vector>

#include "Alien/SnippetPack.h"
#include "Audio/AudioBuffer.h"

// A snippet on a line's alien track. Times are in seconds from the start of the mix.
struct SnippetPlacement {
    QString snippet;
    double start = 0.0;
    double gainDb = 0.0;
    bool locked = false;    // Rerolls leave it alone

    bool operator==(const SnippetPlacement& other) const
    {
        return snippet == other.snippet && start == other.start && gainDb == other.gainDb && locked == other.locked;
    }
};

// The defaults were measured from BtA's finished lines; see PLAN.md
struct PlacementSettings {
    double lead = 0.15;         // How long the alien speaks before the translator starts
    double earlyEnd = 0.5;      // How long the translator carries on alone at the end
    double shortestBreak = -0.2;// Between snippets; negative overlaps them
    double longestBreak = 0.1;
    double alienGainDb = 0.0;   // Balance, on top of the species preset

    QJsonObject toJson() const;
    static PlacementSettings fromJson(const QJsonObject& json);

    bool operator==(const PlacementSettings& other) const
    {
        return lead == other.lead && earlyEnd == other.earlyEnd && shortestBreak == other.shortestBreak
            && longestBreak == other.longestBreak && alienGainDb == other.alienGainDb;
    }
};

struct Interval {
    double start = 0.0;
    double end = 0.0;
};

// Lays snippets loosely along a line's phrases. Deliberately not word alignment.
namespace AutoPlace {

using Random = std::mt19937;

// Stretches of speech with no pause of 0.2 s or more inside, in seconds
std::vector<Interval> findPhrases(const AudioBuffer& voice);

// Where alien speech belongs, given when the voice starts in the mix
std::vector<Interval> targets(const std::vector<Interval>& phrases, double voiceStart, const PlacementSettings& settings);

// Fills the targets around the kept placements, and returns both in order of time
std::vector<SnippetPlacement> fill(const std::vector<Interval>& targets, const std::vector<SnippetPlacement>& kept,
    const SnippetPack& pack, const PlacementSettings& settings, Random& random);

// Swaps one placement for another snippet of about the same length
void reroll(std::vector<SnippetPlacement>& placements, size_t index, const SnippetPack& pack, Random& random);

} // namespace AutoPlace
