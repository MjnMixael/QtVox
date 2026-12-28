#include "Windows/SpeechSettingsDialog.h"
#include "ui_SpeechSettingsDialog.h"

#include <QHeaderView>

#include "Project/Project.h"
#include "Widgets/VoiceSettingsWidget.h"

SpeechSettingsDialog::SpeechSettingsDialog(const SpeechSettings& settings, QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::SpeechSettingsDialog)
    , m_settings(settings)
{
    ui->setupUi(this);
    for (const QString& species : Project::speciesNames()) {
        auto* voice = new VoiceSettingsWidget(ui->speciesTabs);
        voice->setSettings(settings.voices.value(species));
        connect(voice, &VoiceSettingsWidget::auditionRequested, this, &SpeechSettingsDialog::auditionRequested);
        ui->speciesTabs->addTab(voice, species);
        m_voices.insert(species, voice);
    }
    ui->headingsCheck->setChecked(settings.skipHeadings);

    ui->wordTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for (const Pronunciation& entry : settings.pronunciations)
        addWord(entry);
    connect(ui->addWordButton, &QPushButton::clicked, this, [this] {
        addWord({});
        ui->wordTable->editItem(ui->wordTable->item(ui->wordTable->rowCount() - 1, 0));
    });
    connect(ui->removeWordButton, &QPushButton::clicked, this, [this] { ui->wordTable->removeRow(ui->wordTable->currentRow()); });
    connect(ui->hearWordButton, &QPushButton::clicked, this, &SpeechSettingsDialog::hearWord);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

SpeechSettingsDialog::~SpeechSettingsDialog()
{
    delete ui;
}

SpeechSettings SpeechSettingsDialog::settings() const
{
    SpeechSettings settings = m_settings;
    for (auto it = m_voices.begin(); it != m_voices.end(); ++it)
        settings.voices[it.key()] = it.value()->settings();
    settings.skipHeadings = ui->headingsCheck->isChecked();
    settings.pronunciations.clear();
    for (int row = 0; row < ui->wordTable->rowCount(); ++row) {
        const Pronunciation entry{ ui->wordTable->item(row, 0)->text().trimmed(), ui->wordTable->item(row, 1)->text().trimmed() };
        if (!entry.word.isEmpty())
            settings.pronunciations.append(entry);
    }
    return settings;
}

void SpeechSettingsDialog::addWord(const Pronunciation& entry)
{
    const int row = ui->wordTable->rowCount();
    ui->wordTable->insertRow(row);
    ui->wordTable->setItem(row, 0, new QTableWidgetItem(entry.word));
    ui->wordTable->setItem(row, 1, new QTableWidgetItem(entry.say));
    ui->wordTable->setCurrentCell(row, 0);
}

void SpeechSettingsDialog::hearWord()
{
    const int row = ui->wordTable->currentRow();
    auto* voice = qobject_cast<VoiceSettingsWidget*>(ui->speciesTabs->currentWidget());
    if (row >= 0 && voice)
        voice->hear(ui->wordTable->item(row, 1)->text().trimmed(), voice->settings());
}
