#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

struct InstalledVoice {
    QString name;           // File name without .onnx
    QString path;
    QStringList speakers;   // Empty if there is only one
};

// A voice that can be downloaded
struct VoiceOffer {
    struct File {
        QString url;
        QString name;       // To save it as
        qint64 size = 0;
        QByteArray md5;     // Hex; empty if not published
    };

    QString name;
    QString language;       // English (United States)
    QString languageCode;   // en_US
    QString quality;
    int speakers = 1;
    QList<File> files;      // The model comes last, so a voice only appears once complete
    QString cardUrl;        // Where it came from and its license
    QString sampleUrl;      // A short MP3

    qint64 size() const;
};

struct RecommendedVoice {
    VoiceOffer offer;
    QString note;
    QByteArray card;

    QString license() const;
};

namespace VoiceLibrary {

QString folder();
// For tests and tools; empty goes back to the usual place
void setFolder(const QString& path);
QList<InstalledVoice> installed();
bool find(const QString& name, InstalledVoice& voice);
// Where a voice's model card is kept, for its license
QString cardPath(const QString& name);

QString catalogUrl();
// Reads the Piper voice list; empty if it is not one
QList<VoiceOffer> readCatalog(const QByteArray& json);
// Comes with QtVox, best first
const QList<RecommendedVoice>& recommended();

} // namespace VoiceLibrary
