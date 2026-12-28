#pragma once

#include <QString>

#include <memory>

#include "Alien/SnippetPack.h"
#include "Project/Project.h"

// A line's audio, before and after its treatment
struct LineRender {
    AudioBuffer original;
    AudioBuffer processed;

    // Seconds to add to a time in the mix to get the same place in the result
    double mixOffset = 0.0;

    // For species with an alien track
    std::shared_ptr<const SnippetPack> pack;
    // The line as rendered. Differs from the one given if its alien track had to be filled.
    Line line;
    bool filled = false;

    // Safe on any thread. On failure, keeps whatever was ready before it.
    static bool render(const Line& line, const PlacementSettings& settings, LineRender& result, QString* error = nullptr);
};

// Edits to a line's alien track. All of them need the line's original audio.
namespace AlienTrack {

// Replaces everything that is not locked
void rerollLine(Line& line, const AudioBuffer& original, const SnippetPack& pack, const PlacementSettings& settings);

// The same for the phrase at a time in the mix
void rerollPhrase(Line& line, double time, const AudioBuffer& original, const SnippetPack& pack,
    const PlacementSettings& settings);

} // namespace AlienTrack
