#include "Project/SoundLibrary.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

constexpr int FormatVersion = 1;

QString customFolder;

QString tr(const char* text)
{
    return QCoreApplication::translate("SoundLibrary", text);
}

QString filePath()
{
    return QDir(SoundLibrary::folder()).filePath("sounds.json");
}

QList<QString*> presetNames(SpeciesProfile& profile)
{
    QList<QString*> names;
    for (SpeciesTreatment* t : { &profile.radio, &profile.standard })
        names.append({ &t->mix, &t->voice, &t->snippets });
    return names;
}

bool isUntouched(const SpeciesProfile& profile)
{
    const QList<SpeciesProfile>& builtIn = SoundSetup::builtInSpecies();
    return std::any_of(builtIn.begin(), builtIn.end(),
        [&profile](const SpeciesProfile& p) { return p.toJson() == profile.toJson(); });
}

// The species and its presets are the same in both
bool isSame(SpeciesProfile profile, const SoundSetup& a, const SoundSetup& b)
{
    const SpeciesProfile* other = b.profile(profile.name);
    if (!other || other->toJson() != profile.toJson())
        return false;
    for (const QString* name : presetNames(profile)) {
        const Preset* x = a.preset(*name);
        const Preset* y = b.preset(*name);
        if (x && (!y || x->toJson() != y->toJson()))
            return false;
    }
    return true;
}

bool hasFiles(SpeciesProfile profile, const SoundSetup& setup)
{
    bool found = true;
    const SoundSetup::PathMap look = [&found](const QString& path) {
        found = found && QFileInfo::exists(path);
        return path;
    };
    SoundSetup::mapPaths(profile, look);
    for (const QString* name : presetNames(profile))
        if (const Preset* preset = setup.preset(*name))
            SoundSetup::mapPaths(*preset, look);
    return found;
}

// The same but for the name, which may have had a number added when it was first adopted
template <typename T>
bool isCopy(const T& known, const T& item)
{
    T renamed = known;
    renamed.name = item.name;
    return (known.name == item.name || known.name.startsWith(item.name + " (")) && renamed.toJson() == item.toJson();
}

// The name the preset ends up with
QString addPreset(const Preset& preset, SoundSetup& library)
{
    for (const QString& name : library.presetNames())
        if (isCopy(*library.preset(name), preset))
            return name;
    Preset copy = preset;
    copy.name = library.freePresetName(preset.name);
    library.presets.append(copy);
    return copy.name;
}

} // namespace

QString SoundLibrary::folder()
{
    return customFolder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : customFolder;
}

void SoundLibrary::setFolder(const QString& path)
{
    customFolder = path;
}

SoundSetup SoundLibrary::load(QString* warning)
{
    QFile file(filePath());
    if (!file.exists())
        return SoundSetup();
    SoundSetup setup;
    QString error;
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        if (json["version"].toInt() > FormatVersion)
            error = tr("They were saved by a newer version of QtVox.");
        else if (json["app"].toString() != "QtVox species and presets")
            error = tr("The file is damaged.");
        else if (SoundSetup::load(json, QDir(folder()), setup, &error))
            return setup;
    } else {
        error = file.errorString();
    }
    QString aside;
    for (int n = 1; aside.isEmpty() || QFileInfo::exists(aside); ++n)
        aside = QDir(folder()).filePath(QString("sounds-unread-%1.json").arg(n));
    QFile::copy(filePath(), aside);
    if (warning)
        *warning = tr("Your species and presets could not be read, so the built-in ones are used. %1\n\nA copy of the file is at %2.")
            .arg(error, QDir::toNativeSeparators(aside));
    return SoundSetup();
}

bool SoundLibrary::save(const SoundSetup& setup, QString* error)
{
    QJsonObject json{ { "app", "QtVox species and presets" }, { "version", FormatVersion } };
    setup.save(json, QDir(folder()));
    const QByteArray data = QJsonDocument(json).toJson();
    QDir().mkpath(folder());
    QSaveFile file(filePath());
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        return true;
    if (error)
        *error = tr("Cannot save %1: %2").arg(QDir::toNativeSeparators(filePath()), file.errorString());
    return false;
}

SoundLibrary::Adopted SoundLibrary::adopt(Project& project, SoundSetup& library)
{
    Adopted result;
    const SoundSetup own = project.sounds;
    const bool older = !project.usesLibrary;
    QHash<QString, QString> renamed;
    for (SpeciesProfile profile : own.species) {
        const SpeciesProfile* known = library.profile(profile.name);
        if (known && (!older || isSame(profile, own, library)))
            continue;
        // Changed in the project, and not yet in the library
        const bool replace = known && SoundSetup::isBuiltInSpecies(profile.name) && isUntouched(*known);
        if (!hasFiles(profile, own)) {
            result.missing.append(profile.name);
            continue;
        }
        for (QString* name : presetNames(profile))
            if (const Preset* preset = own.preset(*name))
                *name = addPreset(*preset, library);
        const QString before = profile.name;
        if (replace) {
            for (SpeciesProfile& p : library.species)
                if (p.name == before)
                    p = profile;
            continue;
        }
        const auto copy = std::find_if(library.species.begin(), library.species.end(),
            [&profile](const SpeciesProfile& p) { return isCopy(p, profile); });
        if (copy != library.species.end()) {
            profile.name = copy->name;
        } else {
            profile.name = library.freeSpeciesName(before);
            library.species.append(profile);
            result.added.append(profile.name);
        }
        if (profile.name != before)
            renamed.insert(before, profile.name);
    }
    if (older)
        for (const Preset& preset : own.presets)
            if (own.usersOf(preset.name).isEmpty())
                addPreset(preset, library);

    for (Line& line : project.lines)
        line.species = renamed.value(line.species, line.species);
    QMap<QString, VoiceSettings> voices;
    for (auto it = project.speech.voices.begin(); it != project.speech.voices.end(); ++it)
        voices.insert(renamed.value(it.key(), it.key()), it.value());
    project.speech.voices = voices;
    project.sounds = library;
    project.usesLibrary = true;
    return result;
}
