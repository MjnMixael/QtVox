#include "Speech/SpokenText.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("SpokenText", text);
}

// Replaces every match with what make returns for it
template <typename Make>
void replaceEach(QString& text, const QRegularExpression& pattern, Make make)
{
    QString result;
    qsizetype last = 0;
    for (auto it = pattern.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        result += text.mid(last, match.capturedStart() - last) + make(match);
        last = match.capturedEnd();
    }
    text = result + text.mid(last);
}

} // namespace

SpokenText SpokenText::prepare(const QString& display, bool skipHeadings, const QList<Pronunciation>& pronunciations)
{
    SpokenText result;
    QString text = display;
    text.replace("\r\n", "\n");
    const auto note = [&result](const QString& message) {
        if (!result.notes.contains(message))
            result.notes.append(message);
    };

    static const QRegularExpression HtmlMark("^\\s*!html\\b", QRegularExpression::CaseInsensitiveOption);
    if (text.contains(HtmlMark)) {
        text.remove(HtmlMark);
        if (skipHeadings) {
            static const QRegularExpression Block("<div\\b[^>]*>.*?</div>",
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
            static const QRegularExpression Title("^[ \\t]*<span\\b[^>]*>[^<\\n]*</span>[ \\t]*$",
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
            // Unless there is nothing else to say
            QString rest = text;
            rest.remove(Block).remove(Title);
            static const QRegularExpression Tags("<[^>]*>");
            if (!QString(rest).remove(Tags).trimmed().isEmpty() && rest != text) {
                text = rest;
                note(tr("Headings were left out."));
            }
        }
        static const QRegularExpression Break("<br\\s*/?>|</(div|p)>", QRegularExpression::CaseInsensitiveOption);
        text.replace(Break, "\n");
    }
    // Messages show some HTML tags too, without the mark
    static const QRegularExpression HtmlTag("</?(span|div|p|b|i|u|em|strong|br|h\\d)\\b[^>]*>",
        QRegularExpression::CaseInsensitiveOption);
    text.remove(HtmlTag);
    static const QRegularExpression SoundNote("<([^<>\\n]+)>");
    replaceEach(text, SoundNote, [&note](const QRegularExpressionMatch& match) {
        note(tr("Left out %1").arg(match.captured(0)));
        return QString(" ");
    });

    // FreeSpace writes these two out because the characters mean something in mission files
    text.replace("$quote", "\"").replace("$semicolon", ";");
    // $Tab$ becomes whatever key the player has set
    static const QRegularExpression Key("\\$([^\\s${}|]|[^\\s${}|][^${}|\\n]{0,37}[^\\s${}|])\\$");
    replaceEach(text, Key, [&note](const QRegularExpressionMatch& match) {
        note(tr("%1 is a key the player can change").arg(match.captured(0)));
        return match.captured(1);
    });
    // Colors: $c word, $c{ words $}, and $| to end one early
    static const QRegularExpression Color("\\$(?:\\}|\\||[A-Za-z](?:\\{|\\s+))");
    text.remove(Color);
    static const QRegularExpression Variable("\\$[A-Za-z_][\\w!]*|#[A-Za-z][^#\\n]{0,37}#");
    replaceEach(text, Variable, [&note](const QRegularExpressionMatch& match) {
        note(tr("%1 changes in the game and cannot be spoken").arg(match.captured(0)));
        return QString();
    });

    text.replace(QChar(0x2019), '\'').replace(QChar(0x2018), '\'');
    text.replace(QChar(0x201C), '"').replace(QChar(0x201D), '"');
    text.replace(QChar(0x2026), "...").replace(QChar(0x2014), ", ").replace(QChar(0x2013), ", ");
    text.replace(" & ", " and ");
    static const QRegularExpression Address("(?<=\\w)@(?=\\w)");
    text.replace(Address, " at ");
    static const QRegularExpression Marks("[\\[\\]{}<>*_=|~^\\\\]+");
    text.replace(Marks, " ");

    // A paragraph is a pause even if it does not end like a sentence
    QStringList paragraphs;
    for (const QString& line : text.split('\n')) {
        QString paragraph = line.simplified();
        if (std::none_of(paragraph.begin(), paragraph.end(), [](QChar c) { return c.isLetterOrNumber(); }))
            continue;
        static const QString Endings = ".!?,;:\"')";
        if (!Endings.contains(paragraph.back()))
            paragraph += '.';
        paragraphs.append(paragraph);
    }
    static const QRegularExpression SpaceBefore(" +([.,;:!?])");
    result.text = pronounce(paragraphs.join(' ').replace(SpaceBefore, "\\1"), pronunciations);
    return result;
}

QString SpokenText::pronounce(QString text, const QList<Pronunciation>& pronunciations)
{
    // Longest first, so "GTD Orion" wins over "GTD"
    QList<Pronunciation> sorted;
    for (const Pronunciation& entry : pronunciations)
        if (!entry.word.trimmed().isEmpty())
            sorted.append({ entry.word.trimmed(), entry.say.trimmed() });
    std::stable_sort(sorted.begin(), sorted.end(),
        [](const Pronunciation& a, const Pronunciation& b) { return a.word.size() > b.word.size(); });
    if (sorted.isEmpty())
        return text;

    // In one pass, so a replacement is never itself replaced. Words in capitals must match
    // exactly: IN is not "in".
    QStringList parts;
    for (const Pronunciation& entry : sorted) {
        const QString word = QRegularExpression::escape(entry.word);
        parts.append(entry.word == entry.word.toUpper() ? "(" + word + ")" : "((?i:" + word + "))");
    }
    const QRegularExpression pattern("(?<!\\w)(?:" + parts.join('|') + ")(?!\\w)",
        QRegularExpression::UseUnicodePropertiesOption);
    replaceEach(text, pattern, [&sorted](const QRegularExpressionMatch& match) {
        return sorted[match.lastCapturedIndex() - 1].say;
    });
    return text;
}
