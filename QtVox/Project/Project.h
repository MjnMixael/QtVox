#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

#include "Alien/AutoPlace.h"
#include "Audio/Preset.h"
#include "Speech/SpeechSettings.h"

enum class Treatment { Radio, Standard };

struct Line {
    // Identifies the line while the app runs; not saved
    quint64 id = 0;

    QString fileName;       // Output name, no extension
    QString text;
    QString speaker;
    QString species = "Terran";
    Treatment treatment = Treatment::Radio;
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
};

struct SpeciesTreatment {
    Preset mix;         // The whole line, for species without an alien track
    Preset voice;
    Preset snippets;
};

struct SpeciesProfile {
    QString name;
    SpeciesTreatment radio;
    SpeciesTreatment standard;
    QString snippetFolder;  // Empty for species without an alien track

    bool hasAlienTrack() const { return !snippetFolder.isEmpty(); }
    const SpeciesTreatment& treatment(Treatment t) const { return t == Treatment::Radio ? radio : standard; }
};

// The lines of a job and how they are exported. Saved as JSON with relative paths.
class Project
{
public:
    std::vector<Line> lines;
    ExportSettings exportSettings;
    PlacementSettings placement;
    SpeechSettings speech;

    // Leaves the project untouched on failure
    bool load(const QString& path, QString* error = nullptr);
    bool save(const QString& path, QString* error = nullptr) const;

    static const QList<SpeciesProfile>& profiles();
    static QStringList speciesNames();
    // nullptr if the species is unknown
    static const SpeciesProfile* profileFor(const Line& line);
    static quint64 nextLineId();

    QString outputPath(const Line& line) const;

    // Changes whenever exporting the line again would give a different file
    QString exportKeyFor(const Line& line) const;
    static QString exportKey(const Line& line, const QString& audioStamp, const ExportSettings& settings,
        const PlacementSettings& placement);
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
