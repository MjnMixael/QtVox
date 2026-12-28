#include "Project/SoundBundle.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>

#include "Audio/AudioFile.h"
#include "Project/Project.h"

namespace {

constexpr int FormatVersion = 1;
const QString Prefix = "bundle:";

QString tr(const char* text)
{
    return QCoreApplication::translate("SoundBundle", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

bool readAll(const QString& path, QByteArray& data, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, tr("Cannot open %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
    data = file.readAll();
    return true;
}

// The file comes from someone else, so a name must not lead out of the folder or make
// anything but audio
bool isSafe(const QString& name)
{
    const QStringList parts = name.split('/');
    for (const QString& part : parts)
        if (!Project::fileNameProblem(part).isEmpty())
            return false;
    return parts.last() == "pack.json" || AudioFile::extensions().contains(QFileInfo(name).suffix().toLower());
}

} // namespace

bool SoundBundle::save(const QString& path, const SoundSetup& setup, const QStringList& species,
    const QStringList& presets, QString* error)
{
    QCborMap files;
    QHash<QString, QString> names;  // Paths already in the bundle
    QString problem;
    const auto addFile = [&](const QString& source, const QString& name) {
        QByteArray data;
        if (problem.isEmpty() && readAll(source, data, &problem))
            files.insert(name, data);
    };
    const auto addClip = [&](const QString& source) {
        if (!names.contains(source)) {
            const QString name = QString("clips/%1/%2").arg(names.size() + 1).arg(QFileInfo(source).fileName());
            names.insert(source, name);
            addFile(source, name);
        }
        return Prefix + names.value(source);
    };
    const auto addPack = [&](const QString& source) {
        if (!names.contains(source)) {
            const QString name = QString("packs/%1/%2").arg(names.size() + 1).arg(QDir(source).dirName());
            names.insert(source, name);
            const QFileInfoList entries = QDir(source).entryInfoList(QDir::Files, QDir::Name);
            for (const QFileInfo& entry : entries)
                if (entry.fileName() == "pack.json" || AudioFile::extensions().contains(entry.suffix().toLower()))
                    addFile(entry.filePath(), name + '/' + entry.fileName());
        }
        return Prefix + names.value(source);
    };

    QStringList wanted = presets;
    QCborArray speciesArray, presetArray;
    for (const QString& name : species) {
        const SpeciesProfile* profile = setup.profile(name);
        if (!profile)
            continue;
        for (const SpeciesTreatment* t : { &profile->radio, &profile->standard })
            wanted << t->mix << t->voice << t->snippets;
        speciesArray.append(QCborValue::fromJsonValue(SoundSetup::mapPaths(*profile, addPack).toJson()));
    }
    wanted.removeDuplicates();
    for (const Preset& preset : setup.presets)
        if (wanted.contains(preset.name))
            presetArray.append(QCborValue::fromJsonValue(SoundSetup::mapPaths(preset, addClip).toJson()));
    if (!problem.isEmpty())
        return fail(error, problem);

    const QCborMap bundle{
        { QStringLiteral("app"), QStringLiteral("QtVox sounds") },
        { QStringLiteral("version"), FormatVersion },
        { QStringLiteral("species"), speciesArray },
        { QStringLiteral("presets"), presetArray },
        { QStringLiteral("files"), files },
    };
    const QByteArray data = QCborValue(bundle).toCbor();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(error, tr("Cannot save %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
    return true;
}

bool SoundBundle::import(const QString& path, const QString& projectFolder, SoundSetup& setup, Imported& imported,
    QString* error)
{
    QByteArray data;
    if (!readAll(path, data, error))
        return false;
    QCborParserError parseError;
    const QCborMap bundle = QCborValue::fromCbor(data, &parseError).toMap();
    data.clear();
    if (parseError.error != QCborError::NoError || bundle.value("app").toString() != "QtVox sounds")
        return fail(error, tr("%1 is not a QtVox species or preset file.").arg(QDir::toNativeSeparators(path)));
    if (bundle.value("version").toInteger() > FormatVersion)
        return fail(error, tr("%1 was made by a newer version of QtVox.").arg(QDir::toNativeSeparators(path)));

    const QCborMap files = bundle.value("files").toMap();
    for (auto it = files.begin(); it != files.end(); ++it)
        if (!isSafe(it.key().toString()))
            return fail(error, tr("%1 holds a file QtVox will not unpack: %2")
                .arg(QDir::toNativeSeparators(path), it.key().toString()));
    if (!files.isEmpty() && projectFolder.isEmpty())
        return fail(error, tr("Save the project first. The sounds in this file are kept in a folder beside it."));

    // Read everything before touching the disk
    Imported result;
    if (!files.isEmpty()) {
        const QDir sounds(QDir(projectFolder).filePath("sounds"));
        QString base = QFileInfo(path).completeBaseName();
        if (!Project::fileNameProblem(base).isEmpty())
            base = "imported";
        QString name = base;
        for (int n = 2; sounds.exists(name); ++n)
            name = QString("%1_%2").arg(base).arg(n);
        result.folder = QDir::cleanPath(sounds.filePath(name));
    }
    bool outside = false;
    const SoundSetup::PathMap unpacked = [&](const QString& source) {
        // Anything else would be a path on the computer it was made on
        const QString inside = source.mid(Prefix.size());
        if (!source.startsWith(Prefix) || inside.contains("..")) {
            outside = true;
            return QString();
        }
        return QDir::cleanPath(result.folder + '/' + inside);
    };

    SoundSetup changed = setup;
    QHash<QString, QString> renamed;
    const QCborArray presetArray = bundle.value("presets").toArray();
    for (const QCborValue& value : presetArray) {
        Preset preset;
        if (!Preset::fromJson(value.toJsonValue().toObject(), preset, error))
            return false;
        preset = SoundSetup::mapPaths(preset, unpacked);
        if (preset.name.trimmed().isEmpty())
            preset.name = tr("Imported");
        // Importing two species that share a preset does not need two copies
        const Preset* same = changed.preset(preset.name);
        if (same && same->toJson() == preset.toJson())
            continue;
        const QString name = changed.freePresetName(preset.name);
        renamed.insert(preset.name, name);
        preset.name = name;
        changed.presets.append(preset);
        result.presets.append(name);
    }
    const QCborArray speciesArray = bundle.value("species").toArray();
    for (const QCborValue& value : speciesArray) {
        SpeciesProfile profile
            = SoundSetup::mapPaths(SpeciesProfile::fromJson(value.toJsonValue().toObject()), unpacked);
        if (profile.name.trimmed().isEmpty())
            profile.name = tr("Imported");
        profile.name = changed.freeSpeciesName(profile.name);
        for (SpeciesTreatment* t : { &profile.radio, &profile.standard })
            for (QString* name : { &t->mix, &t->voice, &t->snippets })
                *name = renamed.value(*name, *name);
        changed.species.append(profile);
        result.species.append(profile.name);
    }
    if (outside)
        return fail(error, tr("%1 is damaged.").arg(QDir::toNativeSeparators(path)));

    for (auto it = files.begin(); it != files.end(); ++it) {
        const QString target = result.folder + '/' + it.key().toString();
        const QByteArray content = it.value().toByteArray();
        QFile file(target);
        if (!QDir().mkpath(QFileInfo(target).path()) || !file.open(QIODevice::WriteOnly)
            || file.write(content) != content.size()) {
            const QString reason = file.errorString();
            file.close();
            // Nothing was in this folder before
            QDir(result.folder).removeRecursively();
            return fail(error, tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(target), reason));
        }
    }
    setup = changed;
    imported = result;
    return true;
}
