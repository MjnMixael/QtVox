#pragma once

#include <QFutureWatcher>
#include <QWidget>

#include "Audio/AudioBuffer.h"
#include "Speech/SpeechSettings.h"

namespace Ui { class VoiceSettingsWidget; }

// Picks a voice and how it speaks, with a button to hear it
class VoiceSettingsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit VoiceSettingsWidget(QWidget* parent = nullptr);
    ~VoiceSettingsWidget() override;

    VoiceSettings settings() const;
    void setSettings(const VoiceSettings& settings);
    // What the Hear button says; already prepared for speaking
    void setSample(const QString& text);
    // For windows with a button of their own that calls hear()
    void hideHearButton();

    // Speaks in the background, then emits auditionRequested
    void hear(const QString& text, const VoiceSettings& settings);

signals:
    void auditionRequested(const AudioBuffer& audio);

private:
    struct Sample {
        AudioBuffer audio;
        QString error;
    };

    void updateSpeakers();
    void onVoices();
    void onSpoken();

    Ui::VoiceSettingsWidget* ui;
    QString m_sample;
    int m_speaker = 0;
    QFutureWatcher<Sample> m_watcher;
};
