#include "Project/Project.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <atomic>

#include "Audio/AudioFile.h"

namespace {

constexpr int FormatVersion = 1;

QString tr(const char* text)
{
    return QCoreApplication::translate("Project", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

QString toRelative(const QDir& base, const QString& path)
{
    return path.isEmpty() ? QString() : base.relativeFilePath(path);
}

QString toAbsolute(const QDir& base, const QString& path)
{
    return path.isEmpty() ? QString() : QDir::cleanPath(base.absoluteFilePath(path));
}

} // namespace

bool Project::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, tr("Cannot open %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    const QJsonObject json = document.object();
    if (parseError.error != QJsonParseError::NoError || json["app"].toString() != "QtVox")
        return fail(error, tr("%1 is not a QtVox project.").arg(QDir::toNativeSeparators(path)));
    if (json["version"].toInt() > FormatVersion)
        return fail(error, tr("%1 was made by a newer version of QtVox.").arg(QDir::toNativeSeparators(path)));

    const QDir base = QFileInfo(path).absoluteDir();
    Project loaded;

    const QJsonObject exporting = json["export"].toObject();
    loaded.exportSettings.folder = toAbsolute(base, exporting["folder"].toString());
    loaded.exportSettings.format = exporting["format"].toString() == "wav"
        ? ExportSettings::Format::Wav : ExportSettings::Format::Ogg;
    loaded.exportSettings.quality = std::clamp(exporting["quality"].toInt(10), 0, 10);
    const int rate = exporting["sampleRate"].toInt();
    if (sampleRates().contains(rate))
        loaded.exportSettings.sampleRate = rate;
    loaded.exportSettings.subfolders = exporting["subfolders"].toBool();

    loaded.usesLibrary = json["usesLibrary"].toBool();
    if (!SoundSetup::load(json, base, loaded.sounds, error))
        return false;
    // Before species had their own
    if (json["placement"].isObject() && !json.contains("species"))
        for (SpeciesProfile& profile : loaded.sounds.species)
            if (profile.hasAlienTrack)
                profile.placement = PlacementSettings::fromJson(json["placement"].toObject());

    loaded.speech = SpeechSettings::fromJson(json["speech"].toObject());

    const QJsonArray array = json["lines"].toArray();
    loaded.lines.reserve(size_t(array.size()));
    for (const QJsonValue& value : array) {
        const QJsonObject o = value.toObject();
        Line line;
        line.id = nextLineId();
        line.fileName = o["file"].toString();
        line.text = o["text"].toString();
        line.speaker = o["speaker"].toString();
        line.species = o["species"].toString("Terran");
        line.treatment = o["treatment"].toString() == "standard" ? Treatment::Standard : Treatment::Radio;
        line.audioPath = toAbsolute(base, o["audio"].toString());
        // Anything else could lead outside the export folder
        if (voiceFolders().contains(o["folder"].toString()))
            line.folder = o["folder"].toString();
        line.voiceStart = std::max(0.0, o["voiceStart"].toDouble());
        line.snippetsEdited = o["snippetsEdited"].toBool();
        const QJsonArray snippets = o["snippets"].toArray();
        for (const QJsonValue& s : snippets)
            line.snippets.push_back({ s["snippet"].toString(), std::max(0.0, s["start"].toDouble()),
                s["gainDb"].toDouble(), s["locked"].toBool() });
        line.spokenText = o["spokenText"].toString();
        if (o["voice"].isObject())
            line.voice = VoiceSettings::fromJson(o["voice"].toObject());
        line.speechKey = o["speechKey"].toString();
        line.audioOutdated = o["audioOutdated"].toBool();
        line.exportKey = o["exportKey"].toString();
        loaded.lines.push_back(line);
    }

    *this = loaded;
    return true;
}

bool Project::save(const QString& path, QString* error) const
{
    const QDir base = QFileInfo(path).absoluteDir();

    QJsonArray array;
    for (const Line& line : lines) {
        QJsonObject o{
            { "file", line.fileName },
            { "text", line.text },
            { "speaker", line.speaker },
            { "species", line.species },
            { "treatment", line.treatment == Treatment::Standard ? "standard" : "radio" },
            { "audio", toRelative(base, line.audioPath) },
            { "audioOutdated", line.audioOutdated },
            { "exportKey", line.exportKey },
        };
        if (!line.snippets.empty() || line.snippetsEdited) {
            QJsonArray snippets;
            for (const SnippetPlacement& s : line.snippets)
                snippets.append(QJsonObject{ { "snippet", s.snippet }, { "start", s.start }, { "gainDb", s.gainDb },
                    { "locked", s.locked } });
            o["snippets"] = snippets;
            o["voiceStart"] = line.voiceStart;
            o["snippetsEdited"] = line.snippetsEdited;
        }
        if (!line.folder.isEmpty())
            o["folder"] = line.folder;
        if (!line.spokenText.isEmpty())
            o["spokenText"] = line.spokenText;
        if (line.voice)
            o["voice"] = line.voice->toJson();
        if (!line.speechKey.isEmpty())
            o["speechKey"] = line.speechKey;
        array.append(o);
    }
    QJsonObject json{
        { "app", "QtVox" },
        { "version", FormatVersion },
        { "export", QJsonObject{
            { "folder", toRelative(base, exportSettings.folder) },
            { "format", exportSettings.format == ExportSettings::Format::Wav ? "wav" : "ogg" },
            { "quality", exportSettings.quality },
            { "sampleRate", exportSettings.sampleRate },
            { "subfolders", exportSettings.subfolders },
        } },
        { "speech", speech.toJson() },
        { "lines", array },
    };

    if (usesLibrary) {
        json["usesLibrary"] = true;
        QSet<QString> used;
        for (const Line& line : lines)
            used.insert(line.species);
        sounds.usedBy(used).save(json, base);
    } else {
        sounds.save(json, base);
    }

    const QByteArray data = QJsonDocument(json).toJson();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(error, tr("Cannot save %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
    return true;
}

quint64 Project::nextLineId()
{
    static std::atomic<quint64> next{ 1 };
    return next++;
}

bool Project::hasAlienTrack(const Line& line) const
{
    const SpeciesProfile* profile = sounds.profile(line.species);
    return profile && profile->hasAlienTrack;
}

QString Project::outputPath(const Line& line) const
{
    const char* extension = exportSettings.format == ExportSettings::Format::Wav ? ".wav" : ".ogg";
    const QString inside = exportSettings.subfolders && !line.folder.isEmpty() ? line.folder + '/' : QString();
    return QDir(exportSettings.folder).filePath(inside + line.fileName + extension);
}

const QStringList& Project::voiceFolders()
{
    static const QStringList list{ "briefing", "command_briefings", "debriefing", "personas", "special", "training" };
    return list;
}

const QList<int>& Project::sampleRates()
{
    static const QList<int> list{ 22050, 44100, 48000 };
    return list;
}

QString Project::audioStamp(const QString& path)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return QString();
    return QString("%1/%2").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
}

QString Project::exportKeyFor(const Line& line) const
{
    return exportKey(line, audioStamp(line.audioPath), exportSettings, soundFor(line));
}

QString Project::exportKey(const Line& line, const QString& audioStamp, const ExportSettings& settings,
    const LineSound& sound)
{
    if (!sound.problem.isEmpty() || audioStamp.isEmpty())
        return QString();

    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(line.fileName.toUtf8());
    hash.addData(audioStamp.toLatin1());
    const auto addPreset = [&hash](Preset preset) {
        hash.addData(QJsonDocument(preset.toJson()).toJson(QJsonDocument::Compact));
        for (Stage& stage : preset.stages)
            for (const QString* path : stage.soundPaths())
                if (!path->isEmpty() && !path->startsWith(":/"))
                    hash.addData(Project::audioStamp(*path).toLatin1());
    };
    addPreset(sound.mix);
    if (sound.hasAlienTrack) {
        addPreset(sound.voice);
        addPreset(sound.snippets);
        for (const QString& pack : sound.packs)
            hash.addData(QDir(pack).dirName().toUtf8());
        hash.addData(QByteArray::number(line.voiceStart) + '/' + QByteArray::number(sound.placement.alienGainDb));
        for (const SnippetPlacement& s : line.snippets)
            hash.addData((s.snippet + QString("/%1/%2;").arg(s.start)
                .arg(s.gainDb + sound.snippetSettings.value(s.snippet).gainDb)).toUtf8());
    }
    hash.addData(settings.format == ExportSettings::Format::Wav
        ? QByteArray("wav") : "ogg" + QByteArray::number(settings.quality));
    // Left out at the usual rate, so lines exported before it could change stay exported
    if (settings.sampleRate != SampleRate)
        hash.addData(QByteArray::number(settings.sampleRate));
    return QString::fromLatin1(hash.result().toHex());
}

SpokenText Project::spokenTextFor(const Line& line) const
{
    if (line.spokenText.trimmed().isEmpty())
        return SpokenText::prepare(line.text, speech.skipHeadings, speech.pronunciations);
    return { SpokenText::pronounce(line.spokenText.simplified(), speech.pronunciations), {} };
}

VoiceSettings Project::voiceFor(const Line& line) const
{
    return line.voice ? *line.voice : speech.voices.value(line.species);
}

QString Project::speechKeyFor(const Line& line) const
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QJsonDocument(voiceFor(line).toJson()).toJson(QJsonDocument::Compact));
    hash.addData(spokenTextFor(line).text.toUtf8());
    return QString::fromLatin1(hash.result().toHex());
}

LineStatus Project::status(const Line& line) const
{
    if (!line.error.isEmpty())
        return LineStatus::Failed;
    if (line.audioPath.isEmpty())
        return LineStatus::NeedsAudio;
    if (!QFileInfo(line.audioPath).isFile())
        return LineStatus::AudioMissing;
    if (line.audioOutdated)
        return LineStatus::TextChanged;
    if (!line.speechKey.isEmpty() && line.speechKey != speechKeyFor(line))
        return LineStatus::SpeechChanged;
    if (line.exportKey.isEmpty() || exportSettings.folder.isEmpty() || !QFileInfo::exists(outputPath(line)))
        return LineStatus::Ready;
    return line.exportKey == exportKeyFor(line) ? LineStatus::Exported : LineStatus::Changed;
}

QString Project::withoutAudioExtension(const QString& name)
{
    const QString trimmed = name.trimmed();
    for (const QString& extension : AudioFile::extensions())
        if (trimmed.endsWith('.' + extension, Qt::CaseInsensitive))
            return trimmed.chopped(extension.size() + 1);
    return trimmed;
}

QString Project::fileNameProblem(const QString& name)
{
    if (name.trimmed().isEmpty())
        return tr("The file name is empty.");
    // Also keeps a project file from writing outside the export folder
    static const QString Forbidden = "<>:\"/\\|?*";
    for (const QChar c : name)
        if (c < ' ' || Forbidden.contains(c))
            return tr("The file name cannot contain %1").arg("< > : \" / \\ | ? *");
    if (name.startsWith('.') || name.endsWith('.') || name != name.trimmed())
        return tr("The file name cannot start or end with a dot or a space.");
    return QString();
}
