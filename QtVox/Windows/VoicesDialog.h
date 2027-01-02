#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QHash>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTemporaryDir>

#include <memory>

#include "Audio/AudioBuffer.h"
#include "Speech/VoiceLibrary.h"

class QAudioOutput;
class QBuffer;
class QMediaPlayer;
class QNetworkReply;
class QSaveFile;
namespace Ui { class VoicesDialog; }

// Plays, downloads, and removes voices. Nothing is fetched until the user asks for it.
class VoicesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit VoicesDialog(QWidget* parent = nullptr);
    ~VoicesDialog() override;

    // Fills the list as if it had been downloaded
    void setOffers(const QList<VoiceOffer>& offers);

    void startDownload(const QString& name);
    QStringList downloaded() const { return m_downloaded; }

signals:
    // Ready to hear; empty if it failed
    void samplePrepared(const AudioBuffer& audio);

public slots:
    void reject() override;

private:
    void loadCatalog();
    void showList();
    void showDetails();
    void play();
    void prepareSample(const QString& name);
    void onSample();
    void stop();
    void updatePlayButton();
    const RecommendedVoice* recommendedNamed(const QString& name) const;
    void download();
    void downloadNext();
    void finishDownload(const QString& error);
    void removeVoice();
    QNetworkReply* get(const QString& url);
    const VoiceOffer* offerNamed(const QString& name) const;
    QString selected() const;

    Ui::VoicesDialog* ui;
    QNetworkAccessManager m_network;
    QList<VoiceOffer> m_offers;

    struct Sample {
        QString name;
        AudioBuffer audio;
        QString error;
    };
    QTemporaryDir m_samples;
    QHash<QString, QString> m_samplePaths;  // By voice; what has been fetched or spoken
    QFutureWatcher<Sample> m_sampleWatcher;
    QPointer<QNetworkReply> m_sampleReply;
    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_audioOutput = nullptr;
    QBuffer* m_playBuffer = nullptr;

    QStringList m_downloaded;
    // The download under way
    VoiceOffer m_target;
    QByteArray m_targetCard;
    int m_fileIndex = -1;       // -1 when idle
    qint64 m_doneBytes = 0;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QSaveFile> m_file;

    QPointer<QNetworkReply> m_cardReply;
    QHash<QString, QByteArray> m_cards;
};
