#pragma once

#include <QDialog>
#include <QNetworkAccessManager>
#include <QPointer>

#include <memory>

#include "Speech/VoiceLibrary.h"

class QNetworkReply;
class QSaveFile;
namespace Ui { class VoicesDialog; }

// Downloads and removes voices. Nothing is fetched until the user asks for the list.
class VoicesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit VoicesDialog(QWidget* parent = nullptr);
    ~VoicesDialog() override;

    // Fills the list as if it had been downloaded
    void setOffers(const QList<VoiceOffer>& offers);

public slots:
    void reject() override;

private:
    void loadCatalog();
    void showList();
    void showDetails();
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
