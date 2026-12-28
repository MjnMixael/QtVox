#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

#include "Audio/AudioBuffer.h"

// How a snippet differs from the way it comes
struct SnippetSettings {
    std::optional<bool> autoFill;
    double gainDb = 0.0;

    bool isDefault() const { return !autoFill && gainDb == 0.0; }
    QJsonObject toJson() const;
    static SnippetSettings fromJson(const QJsonObject& json);
};

// By snippet name
using SnippetSettingsMap = QMap<QString, SnippetSettings>;

struct Snippet {
    QString name;               // File name without its extension; identifies it in projects
    AudioBuffer audio;          // Trimmed
    bool autoFill = true;       // Off for clips too long to pass for a word or two
    double gainDb = 0.0;        // Applied wherever it is used

    double seconds() const { return double(audio.size()) / SampleRate; }
};

// Alien speech clips from one or more folders. A folder can hold a pack.json:
// { "name": "...", "author": "...", "snippets": { "krax-nif": { "autoFill": false, "gainDb": -3 } } }
struct SnippetPack {
    QString name;                   // Of a single folder
    QString author;
    std::vector<Snippet> snippets;  // Sorted by name

    // nullptr if there is no such snippet
    const Snippet* find(const QString& name) const;

    // Loads a folder once and keeps it until its files change. Safe to call from any thread.
    // Returns nullptr and sets error if nothing in the folder can be read.
    static std::shared_ptr<const SnippetPack> get(const QString& folder, QString* error = nullptr);

    // Several folders as one, with settings on top. The first folder with a name keeps it.
    static std::shared_ptr<const SnippetPack> get(const QStringList& folders, const SnippetSettingsMap& settings,
        QString* error = nullptr);
};
