#include "Speech/LineSpeech.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

#include "Audio/AudioFile.h"
#include "Audio/Dsp.h"
#include "Speech/SpeechEngine.h"

namespace {

// The middle of BtA's raw takes. The radio distortion depends on the level going in.
constexpr double RawLoudnessDb = -23.5;
constexpr double MaxPeakDb = -1.0;

QString tr(const char* text)
{
    return QCoreApplication::translate("LineSpeech", text);
}

} // namespace

bool LineSpeech::isNeeded(const Project& project, const Line& line)
{
    if (line.audioPath.isEmpty() || !QFileInfo(line.audioPath).isFile())
        return true;
    return !line.speechKey.isEmpty() && (line.audioOutdated || line.speechKey != project.speechKeyFor(line));
}

LineSpeech::Plan LineSpeech::plan(const Project& project, const QList<int>& rows, const QString& folder, Existing existing)
{
    Plan plan;
    QSet<QString> taken;
    for (const Line& line : project.lines)
        if (!line.audioPath.isEmpty())
            taken.insert(QDir::cleanPath(line.audioPath).toLower());

    for (const int row : rows) {
        const Line& line = project.lines[size_t(row)];
        if (existing == Existing::Needed && !isNeeded(project, line)) {
            ++plan.skipped;
            continue;
        }
        SpeechJob job;
        job.lineId = line.id;
        job.text = project.spokenTextFor(line).text;
        job.voice = project.voiceFor(line);
        job.key = project.speechKeyFor(line);

        QString error = Project::fileNameProblem(line.fileName);
        if (error.isEmpty() && job.text.isEmpty())
            error = tr("The line has no text to speak.");
        if (error.isEmpty() && job.voice.voice.isEmpty())
            error = tr("No voice is chosen for %1. Choose one in Tools > Speech Settings.").arg(line.species);
        if (!error.isEmpty()) {
            plan.failures.append({ line.id, SpeechResult::Outcome::Failed, QString(), QString(), error });
            continue;
        }

        // Its own earlier take is replaced; anything else in the way is left alone
        const QString own = line.speechKey.isEmpty() ? QString() : QDir::cleanPath(line.audioPath);
        for (int n = 1;; ++n) {
            const QString suffix = n == 1 ? QString() : QString("_%1").arg(n);
            job.path = QDir::cleanPath(QDir(folder).filePath(line.fileName + suffix + ".wav"));
            const QString key = job.path.toLower();
            if (key == own.toLower() || (!taken.contains(key) && !QFileInfo::exists(job.path)))
                break;
        }
        taken.insert(job.path.toLower());
        plan.jobs.append(job);
    }
    return plan;
}

bool LineSpeech::speak(const QString& text, const VoiceSettings& voice, AudioBuffer& audio, QString* error)
{
    if (!SpeechEngine::current().speak(text, voice, audio, error))
        return false;
    // A little quieter if it would clip otherwise
    const double peak = Dsp::peakDb(audio);
    if (peak > -90.0)
        Dsp::applyGain(audio, std::min(RawLoudnessDb - Dsp::loudnessDb(audio), MaxPeakDb - peak));
    return true;
}

SpeechResult LineSpeech::run(const SpeechJob& job)
{
    SpeechResult result;
    result.lineId = job.lineId;
    result.outcome = SpeechResult::Outcome::Failed;
    AudioBuffer audio;
    if (!speak(job.text, job.voice, audio, &result.error) || !AudioFile::saveWav(job.path, audio, &result.error))
        return result;
    result.outcome = SpeechResult::Outcome::Done;
    result.path = job.path;
    result.key = job.key;
    return result;
}
