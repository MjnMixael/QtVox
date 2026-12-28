#include "Script/ScriptFile.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>

#include <algorithm>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("ScriptFile", text);
}

const QString HeadingPattern = QStringLiteral("(Command Briefings|Briefings|Debriefings|Messages)\n-{5,}(?=\n|$)");

ScriptLine::Section sectionFor(const QString& heading)
{
    if (heading == "Command Briefings")
        return ScriptLine::Section::CommandBriefing;
    if (heading == "Briefings")
        return ScriptLine::Section::Briefing;
    if (heading == "Debriefings")
        return ScriptLine::Section::Debriefing;
    return ScriptLine::Section::Message;
}

// What FRED writes for a field with no value
QString fieldValue(const QString& captured)
{
    static const QRegularExpression empty("^<(none|no \\w+ specified)>$");
    const QString value = captured.trimmed();
    return empty.match(value).hasMatch() ? QString() : value;
}

struct EntryPattern {
    QString full;       // Matches one entry's fixed text and captures its fields
    QString start;      // The part before the first field that can span lines
    QStringList fields; // In capture order
};

EntryPattern entryPattern(const QString& entryFormat)
{
    static const QRegularExpression field("\\$(filename|message|persona|sender|name|note)");
    EntryPattern pattern;
    bool startDone = false;
    const auto add = [&](const QString& text) {
        pattern.full += text;
        if (!startDone)
            pattern.start += text;
    };
    const auto addLiteral = [&add](const QString& text) {
        // Text editors drop trailing spaces, so do not insist on them
        static const QRegularExpression spaces("(\\\\?[ \\t])+");
        add(QRegularExpression::escape(text).replace("\\\n", "\n").replace(spaces, "[ \\t]*"));
    };

    qsizetype at = 0;
    for (auto it = field.globalMatch(entryFormat); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        addLiteral(entryFormat.mid(at, match.capturedStart() - at));
        at = match.capturedEnd();
        const QString name = match.captured(1);
        pattern.fields.append(name);
        if (name == "message" || name == "note") {
            startDone = true;
            pattern.full += "([\\s\\S]*?)";
        } else {
            pattern.full += "([^\n]*?)";
            if (!startDone)
                pattern.start += "[^\n]*?";
        }
    }
    addLiteral(entryFormat.mid(at));
    return pattern;
}

} // namespace

QString ScriptFile::defaultTemplate()
{
    return "Sender: $sender\nPersona: $persona\nFile: $filename\nMessage: $message";
}

QString ScriptFile::decode(const QByteArray& data)
{
    QString text;
    const auto encoding = QStringConverter::encodingForData(data);
    QStringDecoder decoder(encoding.value_or(QStringConverter::Utf8));
    text = decoder.decode(data);
    if (decoder.hasError()) {
        // Windows-1252 is Latin-1 apart from 0x80 to 0x9F
        static const char16_t high[] = u"\u20AC\uFFFD\u201A\u0192\u201E\u2026\u2020\u2021\u02C6\u2030\u0160\u2039\u0152\uFFFD\u017D\uFFFD"
                                       u"\uFFFD\u2018\u2019\u201C\u201D\u2022\u2013\u2014\u02DC\u2122\u0161\u203A\u0153\uFFFD\u017E\u0178";
        text = QString::fromLatin1(data);
        for (QChar& c : text)
            if (c.unicode() >= 0x80 && c.unicode() <= 0x9F)
                c = QChar(high[c.unicode() - 0x80]);
    }
    return text.replace("\r\n", "\n").replace('\r', '\n');
}

ScriptContents ScriptFile::readFred(const QString& text, const QString& entryFormat)
{
    ScriptContents contents;
    const QString format = QString(entryFormat).replace("\r\n", "\n").trimmed();
    if (!format.contains("$filename") || !format.contains("$message")) {
        contents.error = tr("The entry format needs both $filename and $message.");
        return contents;
    }

    // An entry ends at a blank gap followed by another entry, a heading, or the end. The
    // message can hold gaps of its own, so a gap alone is not enough.
    const EntryPattern entry = entryPattern(format);
    const QString next = QString("(?:%1|%2)").arg(HeadingPattern, entry.start.isEmpty() ? QString("[^\n]") : entry.start);
    const QRegularExpression scan(
        QString("^(?:%1|%2(?=\\s*\\z|\n{3,}%3))").arg(HeadingPattern, entry.full, next),
        QRegularExpression::MultilineOption);
    if (!scan.isValid()) {
        contents.error = tr("The entry format cannot be used: %1").arg(scan.errorString());
        return contents;
    }

    // The mission's file name and title come first and are not part of any line
    qsizetype at = 0;
    for (int i = 0; i < 2 && at >= 0; ++i)
        at = text.indexOf('\n', at) + 1;
    const qsizetype body = at;

    const auto addUnread = [&](qsizetype from, qsizetype to) {
        const QString gap = text.mid(from, to - from).trimmed();
        if (!gap.isEmpty())
            contents.unread.append(gap);
    };

    auto section = ScriptLine::Section::None;
    for (auto it = scan.globalMatch(text, body); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        addUnread(at, match.capturedStart());
        at = match.capturedEnd();
        if (match.hasCaptured(1)) {
            section = sectionFor(match.captured(1));
            continue;
        }
        ScriptLine line;
        line.section = section;
        for (int i = 0; i < entry.fields.size(); ++i) {
            const QString value = match.captured(i + 2);
            const QString& field = entry.fields[i];
            if (field == "message")
                line.text = value.trimmed();
            else if (field == "filename")
                line.fileName = fieldValue(value);
            else if (field == "persona")
                line.persona = fieldValue(value);
            else if (field == "sender")
                line.sender = fieldValue(value);
        }
        contents.lines.append(line);
    }
    addUnread(at, text.size());

    if (contents.lines.isEmpty())
        contents.error = tr("No lines match the entry format. It has to be the same as the one used in FRED.");
    return contents;
}

bool ScriptFile::looksLikeFred(const QString& text)
{
    static const QRegularExpression heading('^' + HeadingPattern, QRegularExpression::MultilineOption);
    return heading.match(text).hasMatch();
}

QList<QStringList> ScriptFile::readCsv(const QString& text)
{
    // Pick the separator that appears most in the first row, outside quotes
    QHash<QChar, int> counts;
    bool quoted = false;
    for (const QChar c : text) {
        if (c == '"')
            quoted = !quoted;
        else if (c == '\n' && !quoted)
            break;
        else if (!quoted)
            ++counts[c];
    }
    QChar separator = ',';
    for (const QChar c : { QChar(';'), QChar('\t') })
        if (counts.value(c) > counts.value(separator))
            separator = c;

    QList<QStringList> rows;
    QStringList row;
    QString cell;
    quoted = false;
    bool wasQuoted = false;
    const auto endCell = [&] {
        row.append(wasQuoted ? cell : cell.trimmed());
        cell.clear();
        wasQuoted = false;
    };
    const auto endRow = [&] {
        endCell();
        if (std::any_of(row.begin(), row.end(), [](const QString& c) { return !c.isEmpty(); }))
            rows.append(row);
        row.clear();
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c != '"')
                cell += c;
            else if (i + 1 < text.size() && text[i + 1] == '"')
                cell += text[++i];
            else
                quoted = false;
        } else if (c == '"' && cell.trimmed().isEmpty() && !wasQuoted) {
            cell.clear();
            quoted = wasQuoted = true;
        } else if (c == separator) {
            endCell();
        } else if (c == '\n') {
            endRow();
        } else if (!wasQuoted || !c.isSpace()) {
            cell += c;
        }
    }
    endRow();
    return rows;
}

ScriptFile::CsvColumns ScriptFile::guessColumns(const QList<QStringList>& rows)
{
    CsvColumns columns;
    if (rows.isEmpty())
        return columns;

    const auto find = [&rows](const QStringList& names) {
        for (const QString& name : names)
            for (int i = 0; i < rows.first().size(); ++i)
                if (rows.first()[i].toLower().remove(' ').remove('_') == name)
                    return i;
        return -1;
    };
    columns.fileName = find({ "filename", "file", "wave", "wavename", "output", "id" });
    columns.text = find({ "text", "message", "line", "dialogue", "dialog", "subtitle" });
    columns.speaker = find({ "speaker", "character", "persona", "sender", "actor", "name" });
    columns.species = find({ "species", "race" });
    columns.treatment = find({ "treatment", "type" });
    columns.hasHeader = columns.fileName >= 0 || columns.text >= 0;
    if (columns.hasHeader)
        return columns;

    // No headings: the text is the longest column and names have no spaces
    CsvColumns guess;
    qsizetype longest = 0;
    QList<qsizetype> lengths(rows.first().size());
    QList<bool> spaces(rows.first().size());
    for (const QStringList& row : rows) {
        for (int i = 0; i < std::min(row.size(), lengths.size()); ++i) {
            lengths[i] += row[i].size();
            spaces[i] = spaces[i] || row[i].contains(' ');
        }
    }
    for (int i = 0; i < lengths.size(); ++i) {
        if (lengths[i] > longest) {
            longest = lengths[i];
            guess.text = i;
        }
    }
    for (int i = 0; i < lengths.size() && guess.fileName < 0; ++i)
        if (i != guess.text && lengths[i] > 0 && !spaces[i])
            guess.fileName = i;
    return guess;
}

ScriptContents ScriptFile::linesFromCsv(const QList<QStringList>& rows, const CsvColumns& columns)
{
    ScriptContents contents;
    if (rows.isEmpty())
        contents.error = tr("The file is empty.");
    else if (columns.fileName < 0)
        contents.error = tr("Choose the column with the file names.");
    if (!contents.error.isEmpty())
        return contents;

    for (qsizetype i = columns.hasHeader ? 1 : 0; i < rows.size(); ++i) {
        const auto cell = [&row = rows[i]](int column) { return column >= 0 ? row.value(column).trimmed() : QString(); };
        ScriptLine line;
        line.fileName = cell(columns.fileName);
        line.text = cell(columns.text);
        line.sender = cell(columns.speaker);
        line.species = cell(columns.species);
        line.treatment = cell(columns.treatment);
        contents.lines.append(line);
    }
    return contents;
}
