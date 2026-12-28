#include "ProjectSettingsDialog.h"
#include "ui_ProjectSettingsDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QPushButton>

ProjectSettingsDialog::ProjectSettingsDialog(const ExportSettings& settings, QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::ProjectSettingsDialog)
{
    ui->setupUi(this);

    ui->formatCombo->addItem(tr("OGG Vorbis"), int(ExportSettings::Format::Ogg));
    ui->formatCombo->addItem(tr("WAV"), int(ExportSettings::Format::Wav));

    for (const int rate : Project::sampleRates())
        ui->rateCombo->addItem(tr("%1 Hz").arg(rate), rate);

    const auto update = [this] {
        // A relative path would mean whatever folder QtVox was started from
        const QString folder = QDir::fromNativeSeparators(ui->folderEdit->text().trimmed());
        ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(folder.isEmpty() || QDir::isAbsolutePath(folder));
        ui->qualitySpin->setEnabled(ui->formatCombo->currentData().toInt() == int(ExportSettings::Format::Ogg));
    };
    connect(ui->folderEdit, &QLineEdit::textChanged, this, update);
    connect(ui->formatCombo, &QComboBox::currentIndexChanged, this, update);
    connect(ui->folderBrowse, &QToolButton::clicked, this, &ProjectSettingsDialog::browse);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &ProjectSettingsDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &ProjectSettingsDialog::reject);

    ui->folderEdit->setText(QDir::toNativeSeparators(settings.folder));
    ui->formatCombo->setCurrentIndex(ui->formatCombo->findData(int(settings.format)));
    ui->qualitySpin->setValue(settings.quality);
    ui->rateCombo->setCurrentIndex(ui->rateCombo->findData(settings.sampleRate));
    ui->subfoldersCheck->setChecked(settings.subfolders);
    update();
}

ProjectSettingsDialog::~ProjectSettingsDialog()
{
    delete ui;
}

ExportSettings ProjectSettingsDialog::settings() const
{
    ExportSettings settings;
    const QString folder = QDir::fromNativeSeparators(ui->folderEdit->text().trimmed());
    settings.folder = folder.isEmpty() ? QString() : QDir::cleanPath(folder);
    settings.format = ExportSettings::Format(ui->formatCombo->currentData().toInt());
    settings.quality = ui->qualitySpin->value();
    settings.sampleRate = ui->rateCombo->currentData().toInt();
    settings.subfolders = ui->subfoldersCheck->isChecked();
    return settings;
}

void ProjectSettingsDialog::browse()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Export Folder"), ui->folderEdit->text());
    if (!folder.isEmpty())
        ui->folderEdit->setText(QDir::toNativeSeparators(folder));
}
