#pragma once

#include <QDialog>

#include <optional>

#include "Project/Project.h"

namespace Ui { class SpokenTextDialog; }

// How one line is read: its words, and optionally its own voice
class SpokenTextDialog : public QDialog
{
    Q_OBJECT

public:
    SpokenTextDialog(const Project& project, const Line& line, QWidget* parent = nullptr);
    ~SpokenTextDialog() override;

    // Empty if the text was left as QtVox works it out
    QString spokenText() const;
    std::optional<VoiceSettings> voice() const;

signals:
    void auditionRequested(const AudioBuffer& audio);

private:
    void updateState();

    Ui::SpokenTextDialog* ui;
    SpeechSettings m_speech;
    QString m_automatic;    // Before pronunciations, which are applied when speaking
    VoiceSettings m_speciesVoice;
};
