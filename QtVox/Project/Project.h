#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <vector>

#include "Audio/Preset.h"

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
    bool audioOutdated = false; // The script changed after the audio was made
    QString exportKey;      // What the last export was made from; empty if never exported
    QString error;          // Why the last export failed; not saved
};

enum class LineStatus { NeedsAudio, AudioMissing, TextChanged, Ready, Exported, Changed, Failed };

struct ExportSettings {
    enum class Format { Ogg, Wav };

    QString folder;         // Absolute; empty until chosen
    Format format = Format::Ogg;
    int quality = 10;       // OGG only, 0 to 10
};

struct SpeciesProfile {
    QString name;
    Preset radio;
    Preset standard;
};

// The lines of a job and how they are exported. Saved as JSON with relative paths.
class Project
{
public:
    std::vector<Line> lines;
    ExportSettings exportSettings;

    // Leaves the project untouched on failure
    bool load(const QString& path, QString* error = nullptr);
    bool save(const QString& path, QString* error = nullptr) const;

    static const QList<SpeciesProfile>& profiles();
    // Includes species that cannot be processed yet
    static QStringList speciesNames();
    static quint64 nextLineId();

    // nullptr if the species is unknown
    const Preset* presetFor(const Line& line) const;

    QString outputPath(const Line& line) const;

    // Changes whenever exporting the line again would give a different file
    QString exportKeyFor(const Line& line) const;

    LineStatus status(const Line& line) const;

    // Empty if the name can be used for an output file
    static QString fileNameProblem(const QString& name);

    // Scripts and people often add one; the export format decides it instead
    static QString withoutAudioExtension(const QString& name);
};
