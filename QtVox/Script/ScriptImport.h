#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Project/Project.h"
#include "Script/ScriptFile.h"

// A script line on its way into a project
struct ImportRow {
    enum class Action {
        Add,            // Not in the project
        UpdateText,     // In the project with different text
        Unchanged,      // In the project already
        Blocked,        // Cannot be imported as it is; see the note
    };

    bool include = true;
    QString fileName;       // No extension
    QString text;
    QString speaker;
    ScriptLine::Section section = ScriptLine::Section::None;
    QString species = "Terran";
    Treatment treatment = Treatment::Radio;

    // Worked out by check()
    Action action = Action::Add;
    QString note;
};

namespace ScriptImport {

struct Rows {
    QList<ImportRow> rows;
    int repeats = 0;        // Entries left out for repeating an earlier file name and text
};

// The species comes from the script if it says, or else from words in the persona or sender
Rows makeRows(const QList<ScriptLine>& lines, const QList<SpeciesProfile>& species);

// Updates every row's action and note. Call after any edit.
void check(QList<ImportRow>& rows, const Project& project);

QString sectionName(ScriptLine::Section section);

// The voice folder for lines from a section
QString voiceFolder(ScriptLine::Section section);

struct Matches {
    QList<QPair<int, QString>> audio;   // Row and file
    QStringList unusedFiles;            // No line has the name
    QStringList ambiguous;              // More than one file has the name
};

// Pairs recordings in a folder and its subfolders with lines that need audio, by file
// name. Lines that already have good audio are left alone.
Matches matchRecordings(const Project& project, const QString& folder);

} // namespace ScriptImport
