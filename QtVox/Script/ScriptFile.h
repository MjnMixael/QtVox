#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// One line as written in a script, before anything is decided about it
struct ScriptLine {
    enum class Section { None, CommandBriefing, Briefing, Debriefing, Message };

    Section section = Section::None;
    QString fileName;       // As written, extension included
    QString text;
    QString persona;
    QString sender;
    QString species;        // CSV only
    QString treatment;      // CSV only
};

struct ScriptContents {
    QList<ScriptLine> lines;
    // Text that is not part of any line. Anything here usually means the wrong template.
    QStringList unread;
    QString error;
};

// Reads scripts written by FRED's Voice Acting Manager, and CSV or TSV files
namespace ScriptFile {

// FRED's default entry format
QString defaultTemplate();

// UTF-8 with or without a BOM, UTF-16 with one, and Windows-1252 for anything else.
// Line endings become \n.
QString decode(const QByteArray& data);

// entryFormat is the format the script was generated with in FRED
ScriptContents readFred(const QString& text, const QString& entryFormat);

bool looksLikeFred(const QString& text);

struct CsvColumns {
    // -1 for a column the file does not have
    int fileName = -1;
    int text = -1;
    int speaker = -1;
    int species = -1;
    int treatment = -1;
    bool hasHeader = false;
};

// The separator is found from the first row: tab, semicolon, or comma
QList<QStringList> readCsv(const QString& text);

// Works the columns out from their headings, or from their contents without any
CsvColumns guessColumns(const QList<QStringList>& rows);

ScriptContents linesFromCsv(const QList<QStringList>& rows, const CsvColumns& columns);

} // namespace ScriptFile
