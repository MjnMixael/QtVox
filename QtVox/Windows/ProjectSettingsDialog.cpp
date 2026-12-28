#include "ProjectSettingsDialog.h"
#include "ui_ProjectSettingsDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QPushButton>

#include <algorithm>

ProjectSettingsDialog::ProjectSettingsDialog(const ExportSettings& settings, const PlacementSettings& placement,
    QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::ProjectSettingsDialog)
{
    ui->setupUi(this);

    ui->formatCombo->addItem(tr("OGG Vorbis"), int(ExportSettings::Format::Ogg));
    ui->formatCombo->addItem(tr("WAV"), int(ExportSettings::Format::Wav));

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
    update();

    ui->leadSpin->setValue(placement.lead);
    ui->earlyEndSpin->setValue(placement.earlyEnd);
    ui->shortBreakSpin->setValue(placement.shortestBreak);
    ui->longBreakSpin->setValue(placement.longestBreak);
    ui->balanceSpin->setValue(placement.alienGainDb);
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
    return settings;
}

PlacementSettings ProjectSettingsDialog::placement() const
{
    PlacementSettings placement;
    placement.lead = ui->leadSpin->value();
    placement.earlyEnd = ui->earlyEndSpin->value();
    placement.shortestBreak = std::min(ui->shortBreakSpin->value(), ui->longBreakSpin->value());
    placement.longestBreak = std::max(ui->shortBreakSpin->value(), ui->longBreakSpin->value());
    placement.alienGainDb = ui->balanceSpin->value();
    return placement;
}

void ProjectSettingsDialog::browse()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Export Folder"), ui->folderEdit->text());
    if (!folder.isEmpty())
        ui->folderEdit->setText(QDir::toNativeSeparators(folder));
}
