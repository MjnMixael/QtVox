#pragma once

#include <QString>

#include <memory>

#include "Audio/AudioBuffer.h"
#include "Speech/SpeechSettings.h"

// Makes speech from text. One voice speaks at a time, on any thread.
class SpeechEngine
{
public:
    virtual ~SpeechEngine() = default;

    // Empty if it can speak
    virtual QString problem() = 0;

    // Dry speech at SampleRate. Returns false and sets error on failure.
    virtual bool speak(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error) = 0;

    static SpeechEngine& current();
    // For tests; nullptr goes back to Piper
    static void replace(std::unique_ptr<SpeechEngine> engine);
};
