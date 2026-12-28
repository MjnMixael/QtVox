#include "Script/ScriptImport.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include "Audio/AudioFile.h"

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("ScriptImport", text);
}

} // namespace

ScriptImport::Rows ScriptImport::makeRows(const QList<ScriptLine>& lines, const QList<SpeciesProfile>& species)
{
    const auto speciesOf = [&species](const ScriptLine& line) {
        for (const SpeciesProfile& profile : species)
            for (const QString& word : profile.importWords)
                if (!word.isEmpty() && (line.persona.contains(word, Qt::CaseInsensitive)
                                        || line.sender.contains(word, Qt::CaseInsensitive)))
                    return profile.name;
        return QStringLiteral("Terran");
    };

    Rows result;
    QSet<QString> seen;
    for (const ScriptLine& line : lines) {
        ImportRow row;
        row.fileName = Project::withoutAudioExtension(line.fileName);
        // The names the engine takes to mean no voice
        if (row.fileName.compare("none", Qt::CaseInsensitive) == 0
            || row.fileName.compare("emptymsg", Qt::CaseInsensitive) == 0)
            row.fileName.clear();
        row.text = line.text;
        row.section = line.section;
        row.speaker = line.sender.isEmpty() || line.sender == line.persona ? line.persona
            : line.persona.isEmpty() ? line.sender : tr("%1 (%2)").arg(line.sender, line.persona);

        if (!line.species.isEmpty()) {
            row.species = line.species;
            for (const SpeciesProfile& profile : species)
                if (profile.name.compare(line.species, Qt::CaseInsensitive) == 0)
                    row.species = profile.name;
        } else {
            row.species = speciesOf(line);
        }
        const bool briefing = line.section == ScriptLine::Section::CommandBriefing
            || line.section == ScriptLine::Section::Briefing || line.section == ScriptLine::Section::Debriefing;
        if (briefing || line.treatment.compare("standard", Qt::CaseInsensitive) == 0)
            row.treatment = Treatment::Standard;

        // Missions often send the same message from several places
        if (!row.fileName.isEmpty()) {
            const QString key = row.fileName.toLower() + '\n' + row.text;
            if (seen.contains(key)) {
                ++result.repeats;
                continue;
            }
            seen.insert(key);
        }
        result.rows.append(row);
    }
    return result;
}

void ScriptImport::check(QList<ImportRow>& rows, const Project& project)
{
    QHash<QString, const Line*> existing;
    for (const Line& line : project.lines)
        existing.insert(line.fileName.toLower(), &line);

    // Only the first included row can have a name
    QSet<QString> used;
    for (ImportRow& row : rows) {
        const QString key = row.fileName.toLower();
        const Line* line = existing.value(key);
        row.note.clear();
        if (row.fileName.isEmpty()) {
            row.action = ImportRow::Action::Blocked;
            row.note = tr("No file name");
        } else if (const QString problem = Project::fileNameProblem(row.fileName); !problem.isEmpty()) {
            row.action = ImportRow::Action::Blocked;
            row.note = problem;
        } else if (used.contains(key)) {
            row.action = ImportRow::Action::Blocked;
            row.note = tr("Another line has this file name with different text");
        } else {
            row.action = !line ? ImportRow::Action::Add
                : line->text == row.text ? ImportRow::Action::Unchanged : ImportRow::Action::UpdateText;
            if (row.text.isEmpty())
                row.note = tr("No text");
            else if (row.action == ImportRow::Action::UpdateText && !line->audioPath.isEmpty() && !line->text.isEmpty())
                row.note = tr("The audio may no longer match");
            if (row.include)
                used.insert(key);
        }
    }
}

QString ScriptImport::voiceFolder(ScriptLine::Section section)
{
    switch (section) {
    case ScriptLine::Section::None: return QString();
    case ScriptLine::Section::CommandBriefing: return "command_briefings";
    case ScriptLine::Section::Briefing: return "briefing";
    case ScriptLine::Section::Debriefing: return "debriefing";
    case ScriptLine::Section::Message: return "special";
    }
    return QString();
}

QString ScriptImport::sectionName(ScriptLine::Section section)
{
    switch (section) {
    case ScriptLine::Section::None: return QString();
    case ScriptLine::Section::CommandBriefing: return tr("Command Briefing");
    case ScriptLine::Section::Briefing: return tr("Briefing");
    case ScriptLine::Section::Debriefing: return tr("Debriefing");
    case ScriptLine::Section::Message: return tr("Message");
    }
    return QString();
}

ScriptImport::Matches ScriptImport::matchRecordings(const Project& project, const QString& folder)
{
    // Finished lines have the same names, so never pick up QtVox's own exports
    const QString exports = project.exportSettings.folder.isEmpty()
        ? QString() : QDir(project.exportSettings.folder).canonicalPath();
    QHash<QString, QStringList> files;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (!AudioFile::extensions().contains(info.suffix().toLower()))
            continue;
        if (!exports.isEmpty() && info.canonicalPath() == exports)
            continue;
        files[info.completeBaseName().toLower()].append(QDir::cleanPath(info.absoluteFilePath()));
    }

    Matches matches;
    for (size_t i = 0; i < project.lines.size(); ++i) {
        const Line& line = project.lines[i];
        const auto found = files.find(line.fileName.toLower());
        if (found == files.end())
            continue;
        const bool needsAudio = line.audioPath.isEmpty() || line.audioOutdated || !QFileInfo(line.audioPath).isFile();
        if (needsAudio) {
            if (found->size() == 1)
                matches.audio.append({ int(i), found->first() });
            else
                matches.ambiguous.append(line.fileName);
        }
        files.erase(found);
    }
    for (const QStringList& paths : std::as_const(files))
        matches.unusedFiles.append(paths);
    matches.unusedFiles.sort();
    return matches;
}
