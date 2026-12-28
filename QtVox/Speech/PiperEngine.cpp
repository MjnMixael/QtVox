#include "Speech/PiperEngine.h"

#include <QCoreApplication>
#include <QDir>
#include <QLibrary>

#include <cstddef>

#include "Audio/AudioFile.h"
#include "Dependencies/piper/piper.h"
#include "Speech/VoiceLibrary.h"

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("PiperEngine", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

QString piperFolder()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath("piper");
}

// Piper opens files by narrow names. On Windows those are UTF-8 because of QtVox.manifest,
// but versions before 10 1903 ignore that, and then only plain names work. Empty if it cannot be opened.
QByteArray encodedPath(const QString& path)
{
    const QByteArray encoded = QDir::toNativeSeparators(path).toUtf8();
#ifdef Q_OS_WIN
    if (GetACP() != CP_UTF8 && encoded.size() != path.size())
        return QByteArray();
#endif
    return encoded;
}

std::unique_ptr<SpeechEngine>& engine()
{
    static std::unique_ptr<SpeechEngine> instance = std::make_unique<PiperEngine>();
    return instance;
}

} // namespace

SpeechEngine& SpeechEngine::current()
{
    return *engine();
}

void SpeechEngine::replace(std::unique_ptr<SpeechEngine> replacement)
{
    engine() = replacement ? std::move(replacement) : std::make_unique<PiperEngine>();
}

struct PiperEngine::Api {
    decltype(&piper_create) create;
    decltype(&piper_free) free;
    decltype(&piper_default_synthesize_options) defaults;
    decltype(&piper_synthesize_start) start;
    decltype(&piper_synthesize_next) next;
};

PiperEngine::~PiperEngine()
{
    if (m_voice)
        m_api->free(m_voice);
    delete m_api;
}

bool PiperEngine::loadLibrary()
{
    if (m_tried)
        return m_api != nullptr;
    m_tried = true;

    const QDir folder(piperFolder());
#ifdef Q_OS_WIN
    const QString runtimeName = "onnxruntime.dll", libraryName = "piper.dll";
#else
    const QString runtimeName = "libonnxruntime.so.1", libraryName = "libpiper.so";
#endif
    if (!folder.exists(libraryName)) {
        m_problem = tr("This copy of QtVox does not include Piper, which makes the speech.");
        return false;
    }
    // Loaded first and by full path: Windows has its own, older onnxruntime.dll that
    // piper.dll would find instead
    QLibrary runtime(folder.filePath(runtimeName));
    QLibrary library(folder.filePath(libraryName));
    if (!runtime.load() || !library.load()) {
        m_problem = tr("Piper could not be loaded: %1").arg(runtime.isLoaded() ? library.errorString() : runtime.errorString());
        return false;
    }
    Api api;
    api.create = reinterpret_cast<decltype(api.create)>(library.resolve("piper_create"));
    api.free = reinterpret_cast<decltype(api.free)>(library.resolve("piper_free"));
    api.defaults = reinterpret_cast<decltype(api.defaults)>(library.resolve("piper_default_synthesize_options"));
    api.start = reinterpret_cast<decltype(api.start)>(library.resolve("piper_synthesize_start"));
    api.next = reinterpret_cast<decltype(api.next)>(library.resolve("piper_synthesize_next"));
    if (!api.create || !api.free || !api.defaults || !api.start || !api.next) {
        m_problem = tr("The Piper library next to QtVox is not the right version.");
        return false;
    }
    m_api = new Api(api);
    return true;
}

bool PiperEngine::loadVoice(const QString& path, QString* error)
{
    if (m_voice && m_voicePath == path)
        return true;
    if (m_voice)
        m_api->free(m_voice);
    m_voice = nullptr;
    m_voicePath = path;
    const QString data = QDir(piperFolder()).filePath("espeak-ng-data");
    const QByteArray modelName = encodedPath(path), dataName = encodedPath(data);
    if (modelName.isEmpty() || dataName.isEmpty())
        return fail(error, tr("Piper cannot open files in this folder because of the characters in its name: %1")
            .arg(QDir::toNativeSeparators(QFileInfo(modelName.isEmpty() ? path : data).path())));
    try {
        m_voice = m_api->create(modelName.constData(), nullptr, dataName.constData());
    } catch (...) {
        // Piper lets errors from damaged voices out this way
    }
    return m_voice || fail(error, tr("Piper could not load the voice %1.").arg(QDir::toNativeSeparators(path)));
}

QString PiperEngine::problem()
{
    const QMutexLocker lock(&m_mutex);
    loadLibrary();
    return m_problem;
}

bool PiperEngine::speak(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error)
{
    try {
        return speakLine(text, settings, audio, error);
    } catch (...) {
        return fail(error, tr("Piper stopped before the end of the line."));
    }
}

bool PiperEngine::speakLine(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error)
{
    const QMutexLocker lock(&m_mutex);
    audio.clear();
    if (!loadLibrary())
        return fail(error, m_problem);
    InstalledVoice voice;
    if (!VoiceLibrary::find(settings.voice, voice))
        return fail(error, tr("The voice %1 is not installed. Get it in Tools > Voices.").arg(settings.voice));
    if (!loadVoice(voice.path, error))
        return false;

    piper_synthesize_options options = m_api->defaults(m_voice);
    options.speaker_id = settings.speaker < voice.speakers.size() ? settings.speaker : 0;
    options.length_scale = float(options.length_scale / settings.speed);
    options.noise_scale = float(options.noise_scale * settings.variation);
    options.noise_w_scale = float(options.noise_w_scale * settings.variation);
    if (m_api->start(m_voice, text.toUtf8().constData(), &options) != PIPER_OK)
        return fail(error, tr("Piper could not read the text."));

    // One chunk is one sentence
    AudioBuffer raw;
    int rate = 0;
    for (;;) {
        piper_audio_chunk chunk{};
        const int status = m_api->next(m_voice, &chunk);
        if (status < 0)
            return fail(error, tr("Piper stopped before the end of the line."));
        if (chunk.num_samples > 0) {
            rate = chunk.sample_rate;
            if (!raw.empty())
                raw.resize(raw.size() + size_t(settings.pause * rate));
            raw.insert(raw.end(), chunk.samples, chunk.samples + chunk.num_samples);
        }
        if (status == PIPER_DONE)
            break;
    }
    if (raw.empty() || rate <= 0)
        return fail(error, tr("Piper made no sound for this text."));
    audio = AudioFile::resample(raw, rate);
    return true;
}
