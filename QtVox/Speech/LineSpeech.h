#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "Project/Project.h"

// Everything needed to speak one line, so it can run on another thread
struct SpeechJob {
    quint64 lineId = 0;
    QString text;           // As it will be read
    VoiceSettings voice;
    QString path;           // WAV to write
    QString key;
};

struct SpeechResult {
    enum class Outcome { Done, Failed, Cancelled };

    quint64 lineId = 0;
    Outcome outcome = Outcome::Cancelled;
    QString path;
    QString key;
    QString error;
};

// Generates the audio of project lines
namespace LineSpeech {

// Needed leaves recordings and up to date speech alone
enum class Existing { Replace, Needed };

struct Plan {
    QList<SpeechJob> jobs;
    QList<SpeechResult> failures;   // Lines that cannot be tried, with the reason
    int skipped = 0;
};

// Whether the line has no audio, or has generated audio that is out of date
bool isNeeded(const Project& project, const Line& line);

// Files go in the folder. A file that is not the line's own speech is never overwritten.
Plan plan(const Project& project, const QList<int>& rows, const QString& folder, Existing existing);

SpeechResult run(const SpeechJob& job);

// Copies the lines' audio in one folder to another without replacing anything, and gives
// old paths with new ones. Leaves nothing behind on failure.
bool copyAudio(const Project& project, const QString& from, const QString& to, QHash<QString, QString>& copies,
    QString* error);

// To the level the effects expect of a raw recording, or less if it would clip
void setLevel(AudioBuffer& audio);

// Speaks at the level the effects expect of a raw recording
bool speak(const QString& text, const VoiceSettings& voice, AudioBuffer& audio, QString* error);

} // namespace LineSpeech
