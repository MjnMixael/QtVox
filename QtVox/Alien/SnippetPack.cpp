#include "Alien/SnippetPack.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QMutex>

#include <algorithm>

#include "Audio/AudioFile.h"
#include "Audio/Dsp.h"

namespace {

constexpr double TrimDb = -45.0;
constexpr double LongestAutoFill = 2.5;

void applySettings(Snippet& snippet, const SnippetSettings& settings)
{
    snippet.autoFill = settings.autoFill.value_or(snippet.autoFill);
    snippet.gainDb += settings.gainDb;
}

// Changes when any of the files does
QString stampOf(const QFileInfoList& files)
{
    QString stamp;
    for (const QFileInfo& file : files)
        stamp += QString("%1/%2/%3|").arg(file.fileName()).arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch());
    return stamp;
}

} // namespace

QJsonObject SnippetSettings::toJson() const
{
    QJsonObject json;
    if (autoFill)
        json["autoFill"] = *autoFill;
    if (gainDb != 0.0)
        json["gainDb"] = gainDb;
    return json;
}

SnippetSettings SnippetSettings::fromJson(const QJsonObject& json)
{
    SnippetSettings settings;
    if (json["autoFill"].isBool())
        settings.autoFill = json["autoFill"].toBool();
    settings.gainDb = std::clamp(json["gainDb"].toDouble(), -60.0, 60.0);
    return settings;
}

const Snippet* SnippetPack::find(const QString& name) const
{
    const auto found = std::find_if(snippets.begin(), snippets.end(),
        [&name](const Snippet& snippet) { return snippet.name == name; });
    return found == snippets.end() ? nullptr : &*found;
}

std::shared_ptr<const SnippetPack> SnippetPack::get(const QString& folder, QString* error)
{
    struct Loaded {
        QString stamp;
        std::shared_ptr<const SnippetPack> pack;
    };
    static QMutex mutex;
    static QHash<QString, Loaded> loaded;
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files, QDir::Name);
    const QString stamp = stampOf(files);
    const QMutexLocker lock(&mutex);
    if (const auto found = loaded.constFind(folder); found != loaded.constEnd() && found->stamp == stamp)
        return found->pack;

    auto pack = std::make_shared<SnippetPack>();
    pack->name = QDir(folder).dirName();
    QJsonObject settings;
    if (QFile file(QDir(folder).filePath("pack.json")); file.open(QIODevice::ReadOnly)) {
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        pack->name = json["name"].toString(pack->name);
        pack->author = json["author"].toString();
        settings = json["snippets"].toObject();
    }
    for (const QFileInfo& file : files) {
        if (!AudioFile::extensions().contains(file.suffix().toLower()))
            continue;
        Snippet snippet;
        snippet.name = file.completeBaseName();
        if (pack->find(snippet.name) || !AudioFile::load(file.filePath(), snippet.audio))
            continue;
        Dsp::trimSilence(snippet.audio, TrimDb);
        if (snippet.audio.empty())
            continue;
        snippet.autoFill = snippet.seconds() <= LongestAutoFill;
        applySettings(snippet, SnippetSettings::fromJson(settings[snippet.name].toObject()));
        pack->snippets.push_back(std::move(snippet));
    }
    if (pack->snippets.empty()) {
        if (error)
            *error = QCoreApplication::translate("SnippetPack", "No snippets could be read from %1.")
                .arg(QDir::toNativeSeparators(folder));
        return nullptr;
    }
    loaded.insert(folder, { stamp, pack });
    return pack;
}

std::shared_ptr<const SnippetPack> SnippetPack::get(const QStringList& folders, const SnippetSettingsMap& settings,
    QString* error)
{
    QList<std::shared_ptr<const SnippetPack>> parts;
    for (const QString& folder : folders) {
        parts.append(get(folder, error));
        if (!parts.last())
            return nullptr;
    }
    if (parts.size() == 1 && settings.isEmpty())
        return parts.first();

    // Kept while in use, so a batch does not copy the audio for every line
    struct Combined {
        QList<std::shared_ptr<const SnippetPack>> parts;
        QJsonObject settings;
        std::shared_ptr<const SnippetPack> pack;
    };
    constexpr int MostKept = 4;
    static QMutex mutex;
    static QList<Combined> kept;
    QJsonObject wanted;
    for (auto it = settings.begin(); it != settings.end(); ++it)
        wanted[it.key()] = it.value().toJson();
    const QMutexLocker lock(&mutex);
    for (const Combined& c : std::as_const(kept))
        if (c.parts == parts && c.settings == wanted)
            return c.pack;

    auto pack = std::make_shared<SnippetPack>();
    for (const auto& part : std::as_const(parts)) {
        for (const Snippet& source : part->snippets) {
            if (pack->find(source.name))
                continue;
            Snippet snippet = source;
            applySettings(snippet, settings.value(snippet.name));
            pack->snippets.push_back(std::move(snippet));
        }
    }
    std::sort(pack->snippets.begin(), pack->snippets.end(),
        [](const Snippet& a, const Snippet& b) { return a.name < b.name; });
    kept.append({ parts, wanted, pack });
    if (kept.size() > MostKept)
        kept.removeFirst();
    return pack;
}
