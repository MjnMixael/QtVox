#include "Project/LineExport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>

#include "Audio/AudioFile.h"
#include "Project/LineRender.h"

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("LineExport", text);
}

} // namespace

int LineExport::countExisting(const Project& project, const QList<int>& rows)
{
    int count = 0;
    for (const int row : rows) {
        const Line& line = project.lines[size_t(row)];
        if (Project::fileNameProblem(line.fileName).isEmpty() && QFileInfo::exists(project.outputPath(line)))
            ++count;
    }
    return count;
}

LineExport::Plan LineExport::plan(const Project& project, const QList<int>& rows, Existing existing)
{
    // Case is ignored because Windows and the game ignore it
    QHash<QString, int> names;
    for (const Line& line : project.lines)
        ++names[line.fileName.toLower()];

    Plan plan;
    for (const int row : rows) {
        const Line& line = project.lines[size_t(row)];

        QString problem = Project::fileNameProblem(line.fileName);
        if (problem.isEmpty() && names.value(line.fileName.toLower()) > 1)
            problem = tr("Another line has the same file name.");
        const LineSound sound = project.soundFor(line);
        if (problem.isEmpty())
            problem = sound.problem;
        if (problem.isEmpty() && line.audioPath.isEmpty())
            problem = tr("The line has no audio.");
        const QString output = project.outputPath(line);
        if (problem.isEmpty() && QFileInfo(output) == QFileInfo(line.audioPath))
            problem = tr("Exporting would replace the line's own source audio. Choose another export folder.");
        if (!problem.isEmpty()) {
            plan.failures.append({ line.id, ExportResult::Outcome::Failed, QString(), problem });
            continue;
        }

        const QString key = project.exportKeyFor(line);
        if (existing != Existing::Replace && QFileInfo::exists(output)
            && (existing == Existing::Skip || (!key.isEmpty() && key == line.exportKey))) {
            ++plan.skipped;
            continue;
        }
        plan.jobs.append({ line, output, project.exportSettings, sound });
    }
    return plan;
}

ExportResult LineExport::run(const ExportJob& job)
{
    ExportResult result;
    result.lineId = job.line.id;
    result.outcome = ExportResult::Outcome::Failed;

    // Taken first, so a file that changes meanwhile shows up as changed
    const QString stamp = Project::audioStamp(job.line.audioPath);
    LineRender render;
    if (!LineRender::render(job.line, job.sound, render, &result.error))
        return result;
    const AudioBuffer& buffer = render.processed;

    const QString folder = QFileInfo(job.outputPath).absolutePath();
    if (!QDir().mkpath(folder)) {
        result.error = tr("Cannot create the folder %1.").arg(QDir::toNativeSeparators(folder));
        return result;
    }
    const int rate = job.settings.sampleRate;
    const bool saved = job.settings.format == ExportSettings::Format::Wav
        ? AudioFile::saveWav(job.outputPath, buffer, &result.error, rate)
        : AudioFile::saveOgg(job.outputPath, buffer, float(job.settings.quality) / 10.0f, &result.error, rate);
    if (!saved)
        return result;

    result.outcome = ExportResult::Outcome::Done;
    result.key = Project::exportKey(render.line, stamp, job.settings, job.sound);
    result.filled = render.filled;
    result.snippets = render.line.snippets;
    result.voiceStart = render.line.voiceStart;
    return result;
}
