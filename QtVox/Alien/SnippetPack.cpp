#include "Alien/SnippetPack.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMutex>

#include <algorithm>

#include "Audio/AudioFile.h"
#include "Audio/Dsp.h"

namespace {

constexpr double TrimDb = -45.0;
constexpr double LongestAutoFill = 2.5;

} // namespace

const Snippet* SnippetPack::find(const QString& name) const
{
    const auto found = std::find_if(snippets.begin(), snippets.end(),
        [&name](const Snippet& snippet) { return snippet.name == name; });
    return found == snippets.end() ? nullptr : &*found;
}

std::shared_ptr<const SnippetPack> SnippetPack::get(const QString& folder, QString* error)
{
    static QMutex mutex;
    static QHash<QString, std::shared_ptr<const SnippetPack>> loaded;
    const QMutexLocker lock(&mutex);
    if (const auto found = loaded.constFind(folder); found != loaded.constEnd())
        return *found;

    auto pack = std::make_shared<SnippetPack>();
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo& file : files) {
        if (!AudioFile::extensions().contains(file.suffix().toLower()))
            continue;
        Snippet snippet;
        snippet.name = file.completeBaseName();
        if (!AudioFile::load(file.filePath(), snippet.audio))
            continue;
        Dsp::trimSilence(snippet.audio, TrimDb);
        if (snippet.audio.empty())
            continue;
        snippet.autoFill = snippet.seconds() <= LongestAutoFill;
        pack->snippets.push_back(std::move(snippet));
    }
    if (pack->snippets.empty()) {
        if (error)
            *error = QCoreApplication::translate("SnippetPack", "No snippets could be read from %1.")
                .arg(QDir::toNativeSeparators(folder));
        return nullptr;
    }
    loaded.insert(folder, pack);
    return pack;
}
