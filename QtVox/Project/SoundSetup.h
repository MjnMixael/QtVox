#pragma once

#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "Alien/AutoPlace.h"
#include "Alien/SnippetPack.h"
#include "Audio/Preset.h"

class QDir;

enum class Treatment { Radio, Standard };

// Preset names. An empty name leaves the audio as it is.
struct SpeciesTreatment {
    QString mix;        // The whole line
    QString voice;      // Before mixing, for species with an alien track
    QString snippets;
};

struct SpeciesProfile {
    QString name;
    SpeciesTreatment radio;
    SpeciesTreatment standard;
    QStringList importWords;    // In a script's persona or sender, these mean this species

    bool hasAlienTrack = false;
    QStringList packs;          // Folders; ":/Snippets/..." is built in
    SnippetSettingsMap snippetSettings;
    PlacementSettings placement;

    const SpeciesTreatment& treatment(Treatment t) const { return t == Treatment::Radio ? radio : standard; }
    SpeciesTreatment& treatment(Treatment t) { return t == Treatment::Radio ? radio : standard; }

    QJsonObject toJson() const;
    static SpeciesProfile fromJson(const QJsonObject& json);
};

// Everything that shapes a line's sound, with the presets looked up, so it can go to
// another thread
struct LineSound {
    QString problem;    // Why the line cannot be processed; empty if it can
    Preset mix;
    Preset voice;
    Preset snippets;
    bool hasAlienTrack = false;
    QStringList packs;
    SnippetSettingsMap snippetSettings;
    PlacementSettings placement;
};

// Presets and species. Starts with the built-in ones.
struct SoundSetup {
    QList<Preset> presets;          // The built-in ones are not in here
    QList<SpeciesProfile> species = builtInSpecies();

    static const QList<SpeciesProfile>& builtInSpecies();
    static const QList<Preset>& builtInPresets();
    static bool isBuiltInSpecies(const QString& name);
    static bool isBuiltInPreset(const QString& name);

    // nullptr if there is none
    const Preset* preset(const QString& name) const;
    const SpeciesProfile* profile(const QString& species) const;
    LineSound sound(const QString& species, Treatment treatment) const;

    QStringList presetNames() const;
    QStringList speciesNames() const;
    // Species that use a preset
    QStringList usersOf(const QString& preset) const;

    // Only what these species need
    SoundSetup usedBy(const QSet<QString>& names) const;

    // The name with a number after it if it is taken
    QString freePresetName(const QString& name) const;
    QString freeSpeciesName(const QString& name) const;

    // Built-in species are only saved if they were changed, so they follow QtVox otherwise.
    // Paths are relative to the folder.
    void save(QJsonObject& json, const QDir& base) const;
    static bool load(const QJsonObject& json, const QDir& base, SoundSetup& setup, QString* error);

    // Runs every path in a preset or species through a function. Built-in ones are left out.
    using PathMap = std::function<QString(const QString&)>;
    static Preset mapPaths(Preset preset, const PathMap& map);
    static SpeciesProfile mapPaths(SpeciesProfile profile, const PathMap& map);
};
