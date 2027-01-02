#include "Widgets/VoiceSettingsWidget.h"
#include "ui_VoiceSettingsWidget.h"

#include <QtConcurrentRun>

#include "Speech/LineSpeech.h"
#include "Speech/SpeechEngine.h"
#include "Speech/VoiceLibrary.h"
#include "Windows/VoicesDialog.h"

VoiceSettingsWidget::VoiceSettingsWidget(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::VoiceSettingsWidget)
    , m_sample("Command, this is Alpha 1. We have multiple contacts inbound. Requesting support.")
{
    ui->setupUi(this);
    setSettings(VoiceSettings());
    connect(ui->voiceCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_speaker = 0;
        updateSpeakers();
    });
    connect(ui->voicesButton, &QPushButton::clicked, this, &VoiceSettingsWidget::onVoices);
    connect(ui->hearButton, &QPushButton::clicked, this, [this] { hear(m_sample, settings()); });
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &VoiceSettingsWidget::onSpoken);
}

VoiceSettingsWidget::~VoiceSettingsWidget()
{
    m_watcher.waitForFinished();
    delete ui;
}

VoiceSettings VoiceSettingsWidget::settings() const
{
    VoiceSettings settings;
    settings.voice = ui->voiceCombo->currentData().toString();
    settings.speaker = std::max(0, ui->speakerCombo->currentIndex());
    settings.speed = ui->speedSpin->value() / 100.0;
    settings.pitch = ui->pitchSpin->value();
    settings.variation = ui->variationSpin->value() / 100.0;
    settings.pause = ui->pauseSpin->value();
    return settings;
}

void VoiceSettingsWidget::setSettings(const VoiceSettings& settings)
{
    const QSignalBlocker blocker(ui->voiceCombo);
    ui->voiceCombo->clear();
    ui->voiceCombo->addItem(tr("None"), QString());
    for (const InstalledVoice& voice : VoiceLibrary::installed())
        ui->voiceCombo->addItem(voice.name, voice.name);
    int index = ui->voiceCombo->findData(settings.voice);
    if (index < 0) {
        // Someone else on the team has it
        ui->voiceCombo->addItem(tr("%1 (not installed)").arg(settings.voice), settings.voice);
        index = ui->voiceCombo->count() - 1;
    }
    ui->voiceCombo->setCurrentIndex(index);
    m_speaker = settings.speaker;
    updateSpeakers();
    ui->speedSpin->setValue(qRound(settings.speed * 100));
    ui->pitchSpin->setValue(settings.pitch);
    ui->variationSpin->setValue(qRound(settings.variation * 100));
    ui->pauseSpin->setValue(settings.pause);
}

void VoiceSettingsWidget::setSample(const QString& text)
{
    if (!text.isEmpty())
        m_sample = text;
}

void VoiceSettingsWidget::hideHearButton()
{
    ui->hearButton->hide();
}

void VoiceSettingsWidget::hear(const QString& text, const VoiceSettings& settings)
{
    if (m_watcher.isRunning())
        return;
    if (settings.voice.isEmpty() || text.isEmpty()) {
        ui->message->setText(text.isEmpty() ? tr("There is nothing to say.") : tr("Choose a voice first."));
        return;
    }
    ui->hearButton->setEnabled(false);
    ui->message->setText(tr("Speaking..."));
    m_watcher.setFuture(QtConcurrent::run([text, settings] {
        Sample sample;
        LineSpeech::speak(text, settings, sample.audio, &sample.error);
        return sample;
    }));
}

void VoiceSettingsWidget::onSpoken()
{
    const Sample sample = m_watcher.result();
    ui->hearButton->setEnabled(true);
    ui->message->setText(sample.error);
    if (sample.error.isEmpty())
        emit auditionRequested(sample.audio);
}

void VoiceSettingsWidget::updateSpeakers()
{
    InstalledVoice voice;
    VoiceLibrary::find(ui->voiceCombo->currentData().toString(), voice);
    ui->speakerCombo->clear();
    ui->speakerCombo->addItems(voice.speakers);
    // Keeps the choice of a voice that is not installed here
    while (ui->speakerCombo->count() <= m_speaker && m_speaker > 0)
        ui->speakerCombo->addItem(QString::number(ui->speakerCombo->count()));
    ui->speakerCombo->setCurrentIndex(m_speaker);
    ui->speakerCombo->setVisible(ui->speakerCombo->count() > 1);
    ui->speakerLabel->setVisible(ui->speakerCombo->count() > 1);
}

void VoiceSettingsWidget::onVoices()
{
    VoicesDialog(this).exec();
    setSettings(settings());
}
