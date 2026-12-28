#pragma once

#include <QMutex>

#include "Speech/SpeechEngine.h"

struct piper_synthesizer;

// Piper, from a library next to the program that is loaded on first use, so QtVox also
// builds and runs without it
class PiperEngine : public SpeechEngine
{
public:
    ~PiperEngine() override;

    QString problem() override;
    bool speak(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error) override;

private:
    struct Api;

    // Both need the mutex held
    bool loadLibrary();
    bool loadVoice(const QString& path, QString* error);
    bool speakLine(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error);

    QMutex m_mutex;
    Api* m_api = nullptr;
    QString m_problem;
    bool m_tried = false;
    piper_synthesizer* m_voice = nullptr;   // The last one used; loading takes about a second
    QString m_voicePath;
};
