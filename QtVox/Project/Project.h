#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

#include "Project/SoundSetup.h"
#include "Speech/SpeechSettings.h"

struct Line {
    // Identifies the line while the app runs; not saved
    quint64 id = 0;

    QString fileName;       // Output name, no extension
    QString text;
    QString speaker;
    QString species = "Terran";
    Treatment treatment = Treatment::Radio;
    QString folder;         // One of Project::voiceFolders(), or empty
    QString audioPath;      // Absolute; empty until there is audio
    // The alien track, for species that have one
    std::vector<SnippetPlacement> snippets;
    double voiceStart = 0.0;    // Seconds into the mix
    bool snippetsEdited = false;// By hand, so nothing may replace them unasked

    QString spokenText;         // Typed by hand; empty to work it out from the text
    std::optional<VoiceSettings> voice; // Instead of the one for its species
    QString speechKey;          // What the audio was generated from; empty for recordings

    bool audioOutdated = false; // The script changed after the audio was made
    QString exportKey;      // What the last export was made from; empty if never exported
    QString error;          // Why the last export failed; not saved
};

enum class LineStatus { NeedsAudio, AudioMissing, TextChanged, SpeechChanged, Ready, Exported, Changed, Failed };

struct ExportSettings {
    enum class Format { Ogg, Wav };

    QString folder;         // Absolute; empty until chosen
    Format format = Format::Ogg;
    int quality = 10;       // OGG only, 0 to 10
    int sampleRate = 44100;
    bool subfolders = false;    // Each line in its voice folder
};

// The lines of a job and how they are exported. Saved as JSON with relative paths.
class Project
{
public:
    std::vector<Line> lines;
    ExportSettings exportSettings;
    SoundSetup sounds;
    bool usesLibrary = false;   // Its species and presets are copies; see SoundLibrary
    SpeechSettings speech;

    // Leaves the project untouched on failure
    bool load(const QString& path, QString* error = nullptr);
    bool save(const QString& path, QString* error = nullptr) const;

    LineSound soundFor(const Line& line) const { return sounds.sound(line.species, line.treatment); }
    bool hasAlienTrack(const Line& line) const;
    static quint64 nextLineId();

    QString outputPath(const Line& line) const;
    // The folders the game looks for voices in, inside data/voice
    static const QStringList& voiceFolders();
    static const QList<int>& sampleRates();

    // Changes whenever exporting the line again would give a different file
    QString exportKeyFor(const Line& line) const;
    static QString exportKey(const Line& line, const QString& audioStamp, const ExportSettings& settings,
        const LineSound& sound);
    // Changes when the file does; empty if it is missing
    static QString audioStamp(const QString& path);

    SpokenText spokenTextFor(const Line& line) const;
    VoiceSettings voiceFor(const Line& line) const;
    // Changes whenever generating the line again would say something else or sound different
    QString speechKeyFor(const Line& line) const;

    LineStatus status(const Line& line) const;

    // Empty if the name can be used for an output file
    static QString fileNameProblem(const QString& name);

    // Scripts and people often add one; the export format decides it instead
    static QString withoutAudioExtension(const QString& name);
};
