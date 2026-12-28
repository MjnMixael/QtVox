#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct Pronunciation {
    QString word;
    QString say;

    bool operator==(const Pronunciation& other) const { return word == other.word && say == other.say; }
};

// Turns a line as the game shows it into one a voice can read
struct SpokenText {
    QString text;
    QStringList notes;  // What had to be left out or guessed, for the user to check

    // Headings are the place and date blocks and title lines of HTML briefings
    static SpokenText prepare(const QString& display, bool skipHeadings, const QList<Pronunciation>& pronunciations);

    static QString pronounce(QString text, const QList<Pronunciation>& pronunciations);
};
