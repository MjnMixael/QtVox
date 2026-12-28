// Developer check, not shipped. Processes raw takes and compares them with finished
// lines of the same name:
//   QtVoxCheck <raw folder> <finished folder> [output folder]
// or exports every line of a project, without saving it:
//   QtVoxCheck --export <project>
// or speaks every line that has no audio first, into a "speech" folder beside the project:
//   QtVoxCheck --speak <project> <voices folder>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <algorithm>
#include <cmath>

#include "Audio/AudioFile.h"
#include "Audio/Preset.h"
#include "Project/LineExport.h"
#include "Speech/LineSpeech.h"
#include "Speech/VoiceLibrary.h"

namespace {

constexpr double RequiredMatch = 0.95;
constexpr double RequiredBeepMatch = 0.99;

// The beep itself, without the near silence the outro clip starts with
constexpr size_t OutroBeepLength = SampleRate * 14 / 100;

double correlationAt(const AudioBuffer& a, const AudioBuffer& b, qint64 lag)
{
    double ab = 0, aa = 0, bb = 0;
    const qint64 first = std::max<qint64>(0, lag);
    const qint64 last = std::min<qint64>(qint64(a.size()), qint64(b.size()) + lag);
    for (qint64 i = first; i < last; ++i) {
        const double x = a[size_t(i)];
        const double y = b[size_t(i - lag)];
        ab += x * y;
        aa += x * x;
        bb += y * y;
    }
    return aa > 0 && bb > 0 ? ab / std::sqrt(aa * bb) : 0.0;
}

AudioBuffer decimate(const AudioBuffer& in, int factor)
{
    AudioBuffer out(in.size() / size_t(factor));
    for (size_t i = 0; i < out.size(); ++i) {
        float sum = 0;
        for (int k = 0; k < factor; ++k)
            sum += in[i * size_t(factor) + size_t(k)];
        out[i] = sum / float(factor);
    }
    return out;
}

AudioBuffer part(const AudioBuffer& in, size_t first, size_t last)
{
    return AudioBuffer(in.begin() + std::ptrdiff_t(first), in.begin() + std::ptrdiff_t(last));
}

// Best match within 0.4 s either way: a coarse search, then a fine one around it.
// 1 is identical.
double bestCorrelation(const AudioBuffer& a, const AudioBuffer& b)
{
    constexpr int Factor = 4;
    const AudioBuffer smallA = decimate(a, Factor);
    const AudioBuffer smallB = decimate(b, Factor);
    const qint64 reach = SampleRate * 4 / 10 / Factor;
    qint64 best = 0;
    double score = -1;
    for (qint64 lag = -reach; lag <= reach; ++lag) {
        const double c = correlationAt(smallA, smallB, lag);
        if (c > score) {
            score = c;
            best = lag;
        }
    }
    score = -1;
    for (qint64 lag = (best - 2) * Factor; lag <= (best + 2) * Factor; ++lag)
        score = std::max(score, correlationAt(a, b, lag));
    return score;
}

} // namespace

static int exportProject(const QString& path, QTextStream& out, bool speak = false)
{
    Project project;
    QString error;
    if (!project.load(path, &error)) {
        out << error << "\n";
        return 2;
    }
    if (!QDir().mkpath(project.exportSettings.folder)) {
        out << "Cannot create " << project.exportSettings.folder << "\n";
        return 2;
    }
    int failed = 0;
    QList<int> rows;
    for (int i = 0; i < int(project.lines.size()); ++i)
        rows.append(i);
    if (speak) {
        const QString folder = QFileInfo(path).absoluteDir().filePath("speech");
        const LineSpeech::Plan speech = LineSpeech::plan(project, rows, folder, LineSpeech::Existing::Needed);
        QDir().mkpath(folder);
        for (const SpeechResult& failure : speech.failures)
            out << failure.error << "\n";
        for (const SpeechJob& job : speech.jobs) {
            QElapsedTimer timer;
            timer.start();
            const SpeechResult result = LineSpeech::run(job);
            out << job.path << ": " << (result.error.isEmpty() ? QString("%1 ms").arg(timer.elapsed()) : result.error) << "\n";
            for (Line& line : project.lines) {
                if (line.id == job.lineId && result.error.isEmpty()) {
                    line.audioPath = result.path;
                    line.speechKey = result.key;
                }
            }
        }
    }
    const LineExport::Plan plan = LineExport::plan(project, rows, LineExport::Existing::Replace);
    for (const ExportResult& failure : plan.failures) {
        out << failure.error << "\n";
        ++failed;
    }
    for (const ExportJob& job : plan.jobs) {
        const ExportResult result = LineExport::run(job);
        out << job.outputPath << (result.error.isEmpty() ? QString() : ": " + result.error) << "\n";
        for (const SnippetPlacement& p : result.snippets)
            out << "  " << p.start << "  " << p.snippet << "\n";
        failed += !result.error.isEmpty();
    }
    out << plan.jobs.size() << " tried, " << failed << " failed\n";
    return failed == 0 && !plan.jobs.isEmpty() ? 0 : 1;
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const QStringList args = app.arguments();
    if (args.size() == 3 && args.at(1) == "--export")
        return exportProject(args.at(2), out);
    if (args.size() == 4 && args.at(1) == "--speak") {
        VoiceLibrary::setFolder(args.at(3));
        return exportProject(args.at(2), out, true);
    }
    if (args.size() < 3) {
        out << "Usage: QtVoxCheck <raw folder> <finished folder> [output folder]\n";
        return 2;
    }
    const QDir raw(args.at(1));
    const QDir finished(args.at(2));
    const QString outputPath = args.value(3);
    if (!outputPath.isEmpty() && !QDir().mkpath(outputPath)) {
        out << "Cannot create " << outputPath << "\n";
        return 2;
    }

    int failures = 0;
    QString error;

    // Presets must survive saving and loading
    for (const Preset& preset : Preset::builtIns()) {
        Preset copy;
        const QByteArray json = QJsonDocument(preset.toJson()).toJson();
        const bool same = Preset::fromJson(QJsonDocument::fromJson(json).object(), copy, &error)
            && copy.toJson() == preset.toJson();
        out << (same ? "ok    " : "FAIL  ") << preset.name << " saves and loads\n";
        failures += same ? 0 : 1;
    }

    AudioBuffer intro;
    if (!AudioFile::load(":/Clips/MsgIntro.wav", intro, &error)) {
        out << "FAIL  " << error << "\n";
        return 1;
    }

    const Preset preset = Preset::terranRadio();
    int compared = 0;
    const QStringList files = raw.entryList({ "*.wav", "*.ogg", "*.mp3", "*.flac" }, QDir::Files, QDir::Name);
    for (const QString& file : files) {
        const QString name = QFileInfo(file).completeBaseName();
        const QString target = finished.filePath(name + ".ogg");
        if (!QFileInfo::exists(target))
            continue;
        ++compared;

        AudioBuffer line, reference;
        if (!AudioFile::load(raw.filePath(file), line, &error) || !preset.process(line, &error)
            || !AudioFile::load(target, reference, &error)) {
            out << "FAIL  " << name << ": " << error << "\n";
            ++failures;
            continue;
        }

        // Compare what was exported, so the encoder is checked as well
        const QDir outputDir(outputPath.isEmpty() ? QDir::tempPath() : outputPath);
        const QString exported = outputDir.filePath(outputPath.isEmpty() ? "QtVoxCheck.ogg" : name + ".ogg");
        AudioBuffer result;
        if (!AudioFile::saveOgg(exported, line, 1.0f, &error) || !AudioFile::load(exported, result, &error)) {
            out << "FAIL  " << name << ": " << error << "\n";
            ++failures;
            continue;
        }
        const size_t shortest = intro.size() + OutroBeepLength;
        if (reference.size() <= shortest || result.size() <= shortest) {
            out << "FAIL  " << name << ": too short to hold both beeps\n";
            ++failures;
            continue;
        }

        // Speech and beeps are scored apart: the pause before the outro was placed by
        // hand in the finished lines, so the beeps do not line up when the speech does
        const auto speech = [&](const AudioBuffer& b) { return part(b, intro.size(), b.size() - OutroBeepLength); };
        const auto start = [&](const AudioBuffer& b) { return part(b, 0, intro.size()); };
        const auto end = [&](const AudioBuffer& b) { return part(b, b.size() - OutroBeepLength, b.size()); };
        const double match = bestCorrelation(speech(reference), speech(result));
        const double introMatch = correlationAt(start(reference), start(result), 0);
        const double outroMatch = correlationAt(end(reference), end(result), 0);
        const bool ok = match >= RequiredMatch && introMatch >= RequiredBeepMatch
            && outroMatch >= RequiredBeepMatch && result.size() == line.size();
        failures += ok ? 0 : 1;
        out << (ok ? "ok    " : "FAIL  ") << name << "  match " << QString::number(match, 'f', 3)
            << "  beeps " << QString::number(introMatch, 'f', 3) << " " << QString::number(outroMatch, 'f', 3)
            << "  loudness " << QString::number(Dsp::loudnessDb(speech(result)), 'f', 1) << " / "
            << QString::number(Dsp::loudnessDb(speech(reference)), 'f', 1) << " dB  length "
            << QString::number(double(result.size()) / SampleRate, 'f', 2) << " / "
            << QString::number(double(reference.size()) / SampleRate, 'f', 2) << " s\n";
        out.flush();
    }

    if (compared == 0) {
        out << "No raw takes matched a finished line.\n";
        return 2;
    }
    out << compared << " compared, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
