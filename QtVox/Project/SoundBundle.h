#pragma once

#include <QString>
#include <QStringList>

#include "Project/SoundSetup.h"

// Species and presets in one file to share, with the beeps and snippets they use. Built-in
// ones are only named, since every copy of QtVox has them.
namespace SoundBundle {

// Species bring the presets they use
bool save(const QString& path, const SoundSetup& setup, const QStringList& species, const QStringList& presets,
    QString* error = nullptr);

struct Imported {
    QStringList species;    // As named in the setup, which may differ from the file
    QStringList presets;
    QString folder;         // Where audio was put; empty if there was none
};

// Adds what is in the file. Never replaces anything: names that are taken get a number.
// Audio goes in a new folder inside projectFolder/sounds. Leaves the setup and the disk
// as they were on failure.
bool import(const QString& path, const QString& projectFolder, SoundSetup& setup, Imported& imported,
    QString* error = nullptr);

} // namespace SoundBundle
