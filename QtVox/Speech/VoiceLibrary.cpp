#include "Speech/VoiceLibrary.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace {

const QString Repository = "https://huggingface.co/rhasspy/piper-voices/resolve/%1/";

QString customFolder;

// False if there is not enough to download it
bool readOffer(const QString& name, const QJsonObject& entry, const QString& base, VoiceOffer& offer)
{
    // It becomes a file name
    if (name.isEmpty() || name.contains('/') || name.contains('\\') || name.contains(':'))
        return false;
    const QJsonObject language = entry["language"].toObject();
    offer = VoiceOffer();
    offer.name = name;
    offer.languageCode = language["code"].toString();
    offer.language = QString("%1 (%2)").arg(language["name_english"].toString(), language["country_english"].toString());
    offer.quality = entry["quality"].toString();
    offer.speakers = entry["num_speakers"].toInt(1);
    VoiceOffer::File model, config;
    const QJsonObject files = entry["files"].toObject();
    for (auto file = files.begin(); file != files.end(); ++file) {
        const QJsonObject details = file.value().toObject();
        const VoiceOffer::File found{ base + file.key(), QString(),
            qint64(details["size_bytes"].toDouble()), details["md5_digest"].toString().toLatin1() };
        if (file.key().endsWith(".onnx.json")) {
            config = found;
            config.name = name + ".onnx.json";
        } else if (file.key().endsWith(".onnx")) {
            model = found;
            model.name = name + ".onnx";
            // Not in the list, but every voice has one in the same place
            offer.sampleUrl = base + file.key().left(file.key().lastIndexOf('/') + 1) + "samples/speaker_0.mp3";
        } else if (file.key().endsWith("MODEL_CARD")) {
            offer.cardUrl = found.url;
        }
    }
    offer.files = { config, model };
    return !model.name.isEmpty() && !config.name.isEmpty();
}

} // namespace

qint64 VoiceOffer::size() const
{
    qint64 total = 0;
    for (const File& file : files)
        total += file.size;
    return total;
}

QString VoiceLibrary::folder()
{
    if (!customFolder.isEmpty())
        return customFolder;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("voices");
}

void VoiceLibrary::setFolder(const QString& path)
{
    customFolder = path;
}

QList<InstalledVoice> VoiceLibrary::installed()
{
    QList<InstalledVoice> voices;
    const QFileInfoList files = QDir(folder()).entryInfoList({ "*.onnx" }, QDir::Files, QDir::Name);
    for (const QFileInfo& info : files) {
        QFile config(info.filePath() + ".json");
        if (!config.open(QIODevice::ReadOnly))
            continue;
        InstalledVoice voice;
        voice.name = info.completeBaseName();
        voice.path = info.filePath();
        const QJsonObject json = QJsonDocument::fromJson(config.readAll()).object();
        const int count = json["num_speakers"].toInt(1);
        if (count > 1) {
            for (int i = 0; i < count; ++i)
                voice.speakers.append(QString::number(i));
            const QJsonObject names = json["speaker_id_map"].toObject();
            for (auto it = names.begin(); it != names.end(); ++it)
                if (const int id = it.value().toInt(-1); id >= 0 && id < count)
                    voice.speakers[id] = it.key();
        }
        voices.append(voice);
    }
    return voices;
}

bool VoiceLibrary::find(const QString& name, InstalledVoice& voice)
{
    for (const InstalledVoice& candidate : installed()) {
        if (candidate.name == name) {
            voice = candidate;
            return true;
        }
    }
    return false;
}

QString VoiceLibrary::cardPath(const QString& name)
{
    return QDir(folder()).filePath(name + ".txt");
}

QString VoiceLibrary::catalogUrl()
{
    return Repository.arg("main") + "voices.json";
}

QList<VoiceOffer> VoiceLibrary::readCatalog(const QByteArray& json)
{
    QList<VoiceOffer> offers;
    const QJsonObject catalog = QJsonDocument::fromJson(json).object();
    for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        VoiceOffer offer;
        if (readOffer(it.key(), it.value().toObject(), Repository.arg("main"), offer))
            offers.append(offer);
    }
    std::sort(offers.begin(), offers.end(), [](const VoiceOffer& a, const VoiceOffer& b) { return a.name < b.name; });
    return offers;
}

QString RecommendedVoice::license() const
{
    for (const QString& line : QString::fromUtf8(card).split('\n'))
        if (const qsizetype at = line.indexOf("License:"); at >= 0)
            return line.mid(at + 8).trimmed();
    return QString();
}

const QList<RecommendedVoice>& VoiceLibrary::recommended()
{
    static const QList<RecommendedVoice> list = [] {
        QList<RecommendedVoice> voices;
        QFile file(":/Voices/recommended.json");
        if (!file.open(QIODevice::ReadOnly))
            return voices;
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        // A fixed revision, so the files always match their checksums
        const QString base = Repository.arg(json["revision"].toString());
        const QJsonArray array = json["voices"].toArray();
        for (const QJsonValue& value : array) {
            RecommendedVoice voice;
            voice.note = value["note"].toString();
            voice.card = value["card"].toString().toUtf8();
            if (readOffer(value["name"].toString(), value["entry"].toObject(), base, voice.offer))
                voices.append(voice);
        }
        return voices;
    }();
    return list;
}
