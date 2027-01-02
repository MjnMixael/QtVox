#include "Windows/VoicesDialog.h"
#include "ui_VoicesDialog.h"

#include <QAudioOutput>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QNetworkReply>
#include <QSaveFile>
#include <QUrl>
#include <QtConcurrentRun>

#include "Audio/AudioFile.h"
#include "Project/LineRender.h"
#include "Speech/LineSpeech.h"

namespace {

const QString RecommendedList = "recommended";
constexpr char SampleText[] = "Alpha 1, this is Command. Hostile ships have jumped in at your position. Return to base.";
constexpr qint64 MaxSampleBytes = 5000000;

struct Effect {
    const char* label;
    const char* species;    // nullptr for the voice as it is
    Treatment treatment;
};

constexpr Effect Effects[] = {
    { QT_TRANSLATE_NOOP("VoicesDialog", "Voice only"), nullptr, Treatment::Radio },
    { QT_TRANSLATE_NOOP("VoicesDialog", "Vasudan Radio"), "Vasudan", Treatment::Radio },
    { QT_TRANSLATE_NOOP("VoicesDialog", "Vasudan Standard"), "Vasudan", Treatment::Standard },
    { QT_TRANSLATE_NOOP("VoicesDialog", "Terran Radio"), "Terran", Treatment::Radio },
};

} // namespace

VoicesDialog::VoicesDialog(QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::VoicesDialog)
{
    ui->setupUi(this);
    ui->progressBar->hide();
    ui->splitter->setSizes({ 300, 360 });
    connect(ui->listButton, &QPushButton::clicked, this, &VoicesDialog::loadCatalog);
    connect(ui->languageCombo, &QComboBox::currentIndexChanged, this, &VoicesDialog::showList);
    connect(ui->voiceList, &QListWidget::currentItemChanged, this, [this] {
        stop();
        showDetails();
    });
    connect(ui->downloadButton, &QPushButton::clicked, this, &VoicesDialog::download);
    connect(ui->removeButton, &QPushButton::clicked, this, &VoicesDialog::removeVoice);
    connect(ui->folderButton, &QPushButton::clicked, this, [] {
        QDir().mkpath(VoiceLibrary::folder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(VoiceLibrary::folder()));
    });
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &VoicesDialog::reject);
    for (const Effect& effect : Effects)
        ui->effectCombo->addItem(tr(effect.label));
    connect(ui->playButton, &QPushButton::clicked, this, &VoicesDialog::play);
    connect(ui->effectCombo, &QComboBox::currentIndexChanged, this, &VoicesDialog::stop);
    connect(&m_sampleWatcher, &QFutureWatcherBase::finished, this, &VoicesDialog::onSample);

    for (const RecommendedVoice& voice : VoiceLibrary::recommended())
        m_cards.insert(voice.offer.name, voice.card);
    ui->languageCombo->insertItem(0, tr("Recommended"), RecommendedList);
    ui->languageCombo->setCurrentIndex(VoiceLibrary::installed().isEmpty() ? 0 : 1);
    showList();
}

VoicesDialog::~VoicesDialog()
{
    for (QNetworkReply* reply : m_network.findChildren<QNetworkReply*>())
        reply->disconnect(this);
    m_sampleWatcher.disconnect(this);
    m_sampleWatcher.waitForFinished();
    delete ui;
}

void VoicesDialog::reject()
{
    stop();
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
    ui->languageCombo->addItem(tr("Recommended"), RecommendedList);
    ui->languageCombo->addItem(tr("Installed voices"));
    ui->languageCombo->addItem(tr("All English"), "en");
    QMap<QString, QString> languages;
    for (const VoiceOffer& offer : offers)
        languages.insert(offer.language, offer.languageCode);
    for (auto it = languages.begin(); it != languages.end(); ++it)
        ui->languageCombo->addItem(it.key(), it.value());
    ui->languageCombo->setCurrentIndex(2);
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
    if (language == RecommendedList) {
        for (const RecommendedVoice& voice : VoiceLibrary::recommended()) {
            QString label = tr("%1  (%2 MB)").arg(voice.offer.name).arg(double(voice.offer.size()) / 1e6, 0, 'f', 0);
            if (names.contains(voice.offer.name))
                label += tr(", installed");
            add(voice.offer.name, label + "\n    " + voice.note);
        }
    }
    for (const VoiceOffer& offer : m_offers) {
        if (language.isEmpty() || language == RecommendedList || !offer.languageCode.startsWith(language))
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
    showDetails();
}

void VoicesDialog::showDetails()
{
    const QString name = selected();
    updatePlayButton();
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

void VoicesDialog::updatePlayButton()
{
    const QString name = selected();
    const VoiceOffer* offer = offerNamed(name);
    InstalledVoice voice;
    const bool playing = m_player && m_player->playbackState() == QMediaPlayer::PlayingState;
    const bool busy = m_sampleReply || m_sampleWatcher.isRunning();
    ui->playButton->setText(playing ? tr("&Stop") : tr("&Play Sample"));
    ui->playButton->setEnabled(playing || (!busy && ((offer && !offer->sampleUrl.isEmpty()) || VoiceLibrary::find(name, voice))));
}

void VoicesDialog::stop()
{
    if (m_player) {
        m_player->stop();
        m_player->setSourceDevice(nullptr);
        m_playBuffer->close();
    }
    updatePlayButton();
}

void VoicesDialog::play()
{
    if (m_player && m_player->playbackState() == QMediaPlayer::PlayingState) {
        stop();
        return;
    }
    const QString name = selected();
    InstalledVoice voice;
    const VoiceOffer* offer = offerNamed(name);
    // An installed voice speaks for itself
    if (m_samplePaths.contains(name) || VoiceLibrary::find(name, voice) || !offer) {
        prepareSample(name);
        return;
    }
    ui->message->setText(tr("Getting the sample..."));
    QNetworkReply* reply = get(offer->sampleUrl);
    m_sampleReply = reply;
    updatePlayButton();
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
        if (received > MaxSampleBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
        reply->deleteLater();
        m_sampleReply = nullptr;
        const QString path = m_samples.filePath(QString::number(m_samplePaths.size()) + ".mp3");
        QFile file(path);
        QString error;
        if (reply->error() != QNetworkReply::NoError)
            error = reply->errorString();
        else if (!file.open(QIODevice::WriteOnly) || file.write(reply->readAll()) <= 0)
            error = file.errorString();
        file.close();
        if (!error.isEmpty()) {
            ui->message->setText(tr("Could not get the sample. %1").arg(error));
            updatePlayButton();
            emit samplePrepared({});
            return;
        }
        m_samplePaths.insert(name, path);
        // Another voice may have been picked meanwhile
        if (selected() == name)
            prepareSample(name);
        else
            ui->message->clear();
        updatePlayButton();
    });
}

void VoicesDialog::prepareSample(const QString& name)
{
    if (m_sampleWatcher.isRunning())
        return;
    const QString path = m_samplePaths.value(name);
    const Effect effect = Effects[std::max(0, ui->effectCombo->currentIndex())];
    const QString file = m_samples.filePath("line.wav");
    ui->message->setText(tr("Preparing the sample..."));
    m_sampleWatcher.setFuture(QtConcurrent::run([name, path, effect, file] {
        Sample sample{ name, {}, {} };
        if (path.isEmpty()) {
            VoiceSettings voice;
            voice.voice = name;
            if (!LineSpeech::speak(SampleText, voice, sample.audio, &sample.error))
                return sample;
        } else if (AudioFile::load(path, sample.audio, &sample.error)) {
            LineSpeech::setLevel(sample.audio);
        } else {
            return sample;
        }
        if (!effect.species)
            return sample;
        Line line;
        line.species = effect.species;
        line.treatment = effect.treatment;
        line.audioPath = file;
        LineRender render;
        if (AudioFile::saveWav(file, sample.audio, &sample.error)
            && LineRender::render(line, SoundSetup().sound(line.species, line.treatment), render, &sample.error))
            sample.audio = render.processed;
        return sample;
    }));
    updatePlayButton();
}

void VoicesDialog::onSample()
{
    const Sample sample = m_sampleWatcher.result();
    ui->message->setText(sample.error);
    if (sample.error.isEmpty() && sample.name == selected() && isVisible()) {
        if (!m_player) {
            m_player = new QMediaPlayer(this);
            m_audioOutput = new QAudioOutput(this);
            m_playBuffer = new QBuffer(this);
            m_player->setAudioOutput(m_audioOutput);
            connect(m_player, &QMediaPlayer::playbackStateChanged, this, &VoicesDialog::updatePlayButton);
            connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& text) {
                ui->message->setText(tr("Could not play the sample: %1").arg(text));
            });
        }
        stop();
        m_playBuffer->setData(AudioFile::toWav(sample.audio));
        m_playBuffer->open(QIODevice::ReadOnly);
        m_player->setSourceDevice(m_playBuffer, QUrl("sample.wav"));
        m_player->play();
    }
    updatePlayButton();
    emit samplePrepared(sample.error.isEmpty() ? sample.audio : AudioBuffer());
}

void VoicesDialog::startDownload(const QString& name)
{
    for (int i = 0; i < ui->voiceList->count(); ++i)
        if (ui->voiceList->item(i)->data(Qt::UserRole).toString() == name) {
            ui->voiceList->setCurrentRow(i);
            download();
            return;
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
    if (error.isEmpty())
        m_downloaded.append(m_target.name);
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
    const RecommendedVoice* voice = recommendedNamed(name);
    return voice ? &voice->offer : nullptr;
}

const RecommendedVoice* VoicesDialog::recommendedNamed(const QString& name) const
{
    for (const RecommendedVoice& voice : VoiceLibrary::recommended())
        if (voice.offer.name == name)
            return &voice;
    return nullptr;
}

QString VoicesDialog::selected() const
{
    const QListWidgetItem* item = ui->voiceList->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}
