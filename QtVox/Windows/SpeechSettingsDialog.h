#pragma once

#include <QDialog>
#include <QMap>

#include "Audio/AudioBuffer.h"
#include "Speech/SpeechSettings.h"

class VoiceSettingsWidget;
namespace Ui { class SpeechSettingsDialog; }

class SpeechSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SpeechSettingsDialog(const SpeechSettings& settings, const QStringList& speciesNames, QWidget* parent = nullptr);
    ~SpeechSettingsDialog() override;

    SpeechSettings settings() const;

signals:
    void auditionRequested(const AudioBuffer& audio);

private:
    void addWord(const Pronunciation& entry);
    void hearWord();

    Ui::SpeechSettingsDialog* ui;
    SpeechSettings m_settings;  // Keeps voices for species this version does not know
    QMap<QString, VoiceSettingsWidget*> m_voices;
};
