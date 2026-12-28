#include "Windows/SpokenTextDialog.h"
#include "ui_SpokenTextDialog.h"

SpokenTextDialog::SpokenTextDialog(const Project& project, const Line& line, QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::SpokenTextDialog)
    , m_speech(project.speech)
    , m_speciesVoice(project.speech.voices.value(line.species))
{
    ui->setupUi(this);
    setWindowTitle(tr("Spoken Text: %1").arg(line.fileName));
    const SpokenText automatic = SpokenText::prepare(line.text, m_speech.skipHeadings, {});
    m_automatic = automatic.text;
    ui->displayEdit->setPlainText(line.text);
    ui->spokenEdit->setPlainText(line.spokenText.isEmpty() ? m_automatic : line.spokenText);
    ui->notesLabel->setText(automatic.notes.join('\n'));
    ui->notesLabel->setVisible(!automatic.notes.isEmpty());

    ui->voiceBox->setTitle(tr("Use a different voice from other %1 lines").arg(line.species));
    ui->voiceBox->setChecked(line.voice.has_value());
    ui->voiceSettings->setSettings(line.voice.value_or(m_speciesVoice));

    connect(ui->spokenEdit, &QPlainTextEdit::textChanged, this, &SpokenTextDialog::updateState);
    connect(ui->resetButton, &QPushButton::clicked, this, [this] { ui->spokenEdit->setPlainText(m_automatic); });
    connect(ui->hearButton, &QPushButton::clicked, this, [this] {
        ui->voiceSettings->hear(SpokenText::pronounce(ui->spokenEdit->toPlainText().simplified(), m_speech.pronunciations),
            voice().value_or(m_speciesVoice));
    });
    connect(ui->voiceSettings, &VoiceSettingsWidget::auditionRequested, this, &SpokenTextDialog::auditionRequested);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    ui->voiceSettings->hideHearButton();
    updateState();
}

SpokenTextDialog::~SpokenTextDialog()
{
    delete ui;
}

QString SpokenTextDialog::spokenText() const
{
    const QString text = ui->spokenEdit->toPlainText().trimmed();
    return text == m_automatic ? QString() : text;
}

std::optional<VoiceSettings> SpokenTextDialog::voice() const
{
    if (!ui->voiceBox->isChecked())
        return std::nullopt;
    return ui->voiceSettings->settings();
}

void SpokenTextDialog::updateState()
{
    ui->resetButton->setEnabled(!spokenText().isEmpty());
}
