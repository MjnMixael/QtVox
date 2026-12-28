#include "Windows/VoicesDialog.h"
#include "ui_VoicesDialog.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QNetworkReply>
#include <QSaveFile>
#include <QUrl>

VoicesDialog::VoicesDialog(QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::VoicesDialog)
{
    ui->setupUi(this);
    ui->progressBar->hide();
    ui->splitter->setSizes({ 300, 360 });
    connect(ui->listButton, &QPushButton::clicked, this, &VoicesDialog::loadCatalog);
    connect(ui->languageCombo, &QComboBox::currentIndexChanged, this, &VoicesDialog::showList);
    connect(ui->voiceList, &QListWidget::currentItemChanged, this, &VoicesDialog::showDetails);
    connect(ui->downloadButton, &QPushButton::clicked, this, &VoicesDialog::download);
    connect(ui->removeButton, &QPushButton::clicked, this, &VoicesDialog::removeVoice);
    connect(ui->folderButton, &QPushButton::clicked, this, [] {
        QDir().mkpath(VoiceLibrary::folder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(VoiceLibrary::folder()));
    });
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &VoicesDialog::reject);
    showList();
}

VoicesDialog::~VoicesDialog()
{
    for (QNetworkReply* reply : m_network.findChildren<QNetworkReply*>())
        reply->disconnect(this);
    delete ui;
}

void VoicesDialog::reject()
{
    if (m_fileIndex < 0) {
        QDialog::reject();
        return;
    }
    // Close stops a download first
    finishDownload(tr("Download stopped."));
}

QNetworkReply* VoicesDialog::get(const QString& url)
{
    QNetworkRequest request{ QUrl(url) };
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, "QtVox");
    request.setTransferTimeout(30000);
    return m_network.get(request);
}

void VoicesDialog::loadCatalog()
{
    ui->listButton->setEnabled(false);
    ui->message->setText(tr("Getting the list..."));
    QNetworkReply* reply = get(VoiceLibrary::catalogUrl());
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        ui->listButton->setEnabled(true);
        const QList<VoiceOffer> offers = reply->error() == QNetworkReply::NoError
            ? VoiceLibrary::readCatalog(reply->readAll()) : QList<VoiceOffer>();
        if (offers.isEmpty()) {
            ui->message->setText(tr("Could not get the list of voices. %1")
                .arg(reply->error() == QNetworkReply::NoError ? QString() : reply->errorString()));
            return;
        }
        ui->message->clear();
        setOffers(offers);
    });
}

void VoicesDialog::setOffers(const QList<VoiceOffer>& offers)
{
    m_offers = offers;
    const QSignalBlocker blocker(ui->languageCombo);
    ui->languageCombo->clear();
    ui->languageCombo->addItem(tr("Installed voices"));
    ui->languageCombo->addItem(tr("All English"), "en");
    QMap<QString, QString> languages;
    for (const VoiceOffer& offer : offers)
        languages.insert(offer.language, offer.languageCode);
    for (auto it = languages.begin(); it != languages.end(); ++it)
        ui->languageCombo->addItem(it.key(), it.value());
    ui->languageCombo->setCurrentIndex(1);
    showList();
}

void VoicesDialog::showList()
{
    const QString keep = selected();
    const QString language = ui->languageCombo->currentData().toString();
    const QList<InstalledVoice> installed = VoiceLibrary::installed();
    QStringList names;
    ui->voiceList->clear();
    const auto add = [this, &keep](const QString& name, const QString& label) {
        auto* item = new QListWidgetItem(label, ui->voiceList);
        item->setData(Qt::UserRole, name);
        if (name == keep)
            ui->voiceList->setCurrentItem(item);
    };
    for (const InstalledVoice& voice : installed) {
        names.append(voice.name);
        if (language.isEmpty())
            add(voice.name, voice.name);
    }
    for (const VoiceOffer& offer : m_offers) {
        if (language.isEmpty() || !offer.languageCode.startsWith(language))
            continue;
        QString label = tr("%1  (%2 MB)").arg(offer.name).arg(double(offer.size()) / 1e6, 0, 'f', 0);
        if (offer.speakers > 1)
            label += tr(", %n speaker(s)", nullptr, offer.speakers);
        if (names.contains(offer.name))
            label += tr(", installed");
        add(offer.name, label);
    }
    if (!ui->voiceList->currentItem())
        ui->voiceList->setCurrentRow(0);
    if (m_offers.isEmpty() && installed.isEmpty())
        ui->message->setText(tr("No voices are installed. Get the list to choose one."));
    showDetails();
}

void VoicesDialog::showDetails()
{
    const QString name = selected();
    const VoiceOffer* offer = offerNamed(name);
    InstalledVoice voice;
    const bool installed = VoiceLibrary::find(name, voice);
    ui->downloadButton->setEnabled(offer && !installed && m_fileIndex < 0 && m_cards.contains(name));
    ui->removeButton->setEnabled(installed && m_fileIndex < 0);

    QFile card(VoiceLibrary::cardPath(name));
    if (m_cards.contains(name)) {
        ui->cardView->setPlainText(QString::fromUtf8(m_cards.value(name)));
    } else if (installed && card.open(QIODevice::ReadOnly)) {
        ui->cardView->setPlainText(QString::fromUtf8(card.readAll()));
    } else if (offer && !offer->cardUrl.isEmpty()) {
        // Has to be read before the voice can be downloaded
        ui->cardView->setPlainText(tr("Getting the license..."));
        if (m_cardReply)
            m_cardReply->abort();
        QNetworkReply* reply = get(offer->cardUrl);
        m_cardReply = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::OperationCanceledError)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                if (selected() == name)
                    ui->cardView->setPlainText(tr("Could not get the license. %1").arg(reply->errorString()));
                return;
            }
            m_cards.insert(name, reply->readAll());
            if (selected() == name)
                showDetails();
        });
    } else {
        ui->cardView->clear();
    }
}

void VoicesDialog::download()
{
    const VoiceOffer* offer = offerNamed(selected());
    if (!offer || m_fileIndex >= 0)
        return;
    if (!QDir().mkpath(VoiceLibrary::folder())) {
        ui->message->setText(tr("Cannot create the folder %1.").arg(QDir::toNativeSeparators(VoiceLibrary::folder())));
        return;
    }
    m_target = *offer;
    m_targetCard = m_cards.value(offer->name);
    m_fileIndex = 0;
    m_doneBytes = 0;
    ui->progressBar->setValue(0);
    ui->progressBar->show();
    ui->message->setText(tr("Downloading %1...").arg(m_target.name));
    showDetails();
    downloadNext();
}

void VoicesDialog::downloadNext()
{
    if (m_fileIndex == m_target.files.size()) {
        QFile card(VoiceLibrary::cardPath(m_target.name));
        if (card.open(QIODevice::WriteOnly))
            card.write(m_targetCard);
        finishDownload(QString());
        return;
    }
    const VoiceOffer::File file = m_target.files[m_fileIndex];
    m_file = std::make_unique<QSaveFile>(QDir(VoiceLibrary::folder()).filePath(file.name));
    if (!m_file->open(QIODevice::WriteOnly)) {
        finishDownload(tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(m_file->fileName()), m_file->errorString()));
        return;
    }
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Md5);
    QNetworkReply* reply = get(file.url);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, hash] {
        const QByteArray data = reply->readAll();
        hash->addData(data);
        m_file->write(data);
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        if (const qint64 total = m_target.size(); total > 0)
            ui->progressBar->setValue(int((m_doneBytes + received) * 100 / total));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, hash, file] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            finishDownload(tr("The download failed. %1").arg(reply->errorString()));
        } else if (!file.md5.isEmpty() && hash->result().toHex() != file.md5.toLower()) {
            finishDownload(tr("The download was damaged. Try again."));
        } else if (!m_file->commit()) {
            finishDownload(tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(m_file->fileName()), m_file->errorString()));
        } else {
            m_doneBytes += file.size;
            ++m_fileIndex;
            downloadNext();
        }
    });
}

void VoicesDialog::finishDownload(const QString& error)
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_file.reset();     // Drops an unfinished file
    m_fileIndex = -1;
    ui->progressBar->hide();
    ui->message->setText(error.isEmpty() ? tr("%1 is ready to use.").arg(m_target.name) : error);
    showList();
}

void VoicesDialog::removeVoice()
{
    InstalledVoice voice;
    if (!VoiceLibrary::find(selected(), voice))
        return;
    if (QMessageBox::question(this, tr("Remove Voice"),
            tr("Delete %1? You can download it again.").arg(voice.name)) != QMessageBox::Yes)
        return;
    const bool removed = QFile::remove(voice.path);
    if (removed) {
        QFile::remove(voice.path + ".json");
        QFile::remove(VoiceLibrary::cardPath(voice.name));
    }
    ui->message->setText(removed ? QString() : tr("%1 is in use. Restart QtVox and try again.").arg(voice.name));
    showList();
}

const VoiceOffer* VoicesDialog::offerNamed(const QString& name) const
{
    for (const VoiceOffer& offer : m_offers)
        if (offer.name == name)
            return &offer;
    return nullptr;
}

QString VoicesDialog::selected() const
{
    const QListWidgetItem* item = ui->voiceList->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}
