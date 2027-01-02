#pragma once

#include <QString>
#include <QStringList>

#include "Project/Project.h"

// The species and presets shared by all projects, kept in the app's own folder. Projects
// carry a copy of what their lines use, for computers that do not have it.
namespace SoundLibrary {

QString folder();
// For tests; empty goes back to the usual place
void setFolder(const QString& path);

// The built-in ones if there is no library yet. A damaged library is set aside, with a
// warning, so saving does not lose it.
SoundSetup load(QString* warning = nullptr);
bool save(const SoundSetup& setup, QString* error = nullptr);

struct Adopted {
    QStringList added;      // Species the library did not have
    QStringList missing;    // Left out because their sound files are not on this computer
};

// Gives a project just loaded the library's species and presets. Where both have one with the
// same name the library's is used, except for projects from before there was a library: theirs
// are added under another name, and their lines follow.
Adopted adopt(Project& project, SoundSetup& library);

} // namespace SoundLibrary
