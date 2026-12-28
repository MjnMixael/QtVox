#include "Speech/VoiceLibrary.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace {

const QString Repository = "https://huggingface.co/rhasspy/piper-voices/resolve/main/";

QString customFolder;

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
    return Repository + "voices.json";
}

QList<VoiceOffer> VoiceLibrary::readCatalog(const QByteArray& json)
{
    QList<VoiceOffer> offers;
    const QJsonObject catalog = QJsonDocument::fromJson(json).object();
    for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const QJsonObject language = entry["language"].toObject();
        VoiceOffer offer;
        offer.name = it.key();
        // It becomes a file name
        if (offer.name.isEmpty() || offer.name.contains('/') || offer.name.contains('\\') || offer.name.contains(':'))
            continue;
        offer.languageCode = language["code"].toString();
        offer.language = QString("%1 (%2)").arg(language["name_english"].toString(), language["country_english"].toString());
        offer.quality = entry["quality"].toString();
        offer.speakers = entry["num_speakers"].toInt(1);
        VoiceOffer::File model, config;
        const QJsonObject files = entry["files"].toObject();
        for (auto file = files.begin(); file != files.end(); ++file) {
            const QJsonObject details = file.value().toObject();
            const VoiceOffer::File found{ Repository + file.key(), QString(),
                qint64(details["size_bytes"].toDouble()), details["md5_digest"].toString().toLatin1() };
            if (file.key().endsWith(".onnx.json")) {
                config = found;
                config.name = offer.name + ".onnx.json";
            } else if (file.key().endsWith(".onnx")) {
                model = found;
                model.name = offer.name + ".onnx";
            } else if (file.key().endsWith("MODEL_CARD")) {
                offer.cardUrl = found.url;
            }
        }
        if (model.name.isEmpty() || config.name.isEmpty())
            continue;
        offer.files = { config, model };
        offers.append(offer);
    }
    std::sort(offers.begin(), offers.end(), [](const VoiceOffer& a, const VoiceOffer& b) { return a.name < b.name; });
    return offers;
}
