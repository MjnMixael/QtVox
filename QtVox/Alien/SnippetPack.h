#pragma once

#include <QString>

#include <memory>
#include <vector>

#include "Audio/AudioBuffer.h"

struct Snippet {
    QString name;               // File name without its extension; identifies it in projects
    AudioBuffer audio;          // Trimmed
    bool autoFill = true;       // Off for clips too long to pass for a word or two

    double seconds() const { return double(audio.size()) / SampleRate; }
};

// A folder of alien speech clips
struct SnippetPack {
    std::vector<Snippet> snippets;  // Sorted by name

    // nullptr if there is no such snippet
    const Snippet* find(const QString& name) const;

    // Loads a folder once and keeps it. Safe to call from any thread. Returns nullptr
    // and sets error if nothing in the folder can be read.
    static std::shared_ptr<const SnippetPack> get(const QString& folder, QString* error = nullptr);
};
