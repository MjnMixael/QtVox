#include "Widgets/StageEditor.h"
#include "ui_StageEditor.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QSettings>

#include <algorithm>

#include "Audio/AudioFile.h"
#include "Models/LineListModel.h"
#include "Widgets/ChoiceDelegate.h"

namespace {

// In the order of EqBand::Type
QStringList bandNames()
{
    return { StageEditor::tr("Low shelf"), StageEditor::tr("High shelf"), StageEditor::tr("Peak"),
        StageEditor::tr("Low pass"), StageEditor::tr("High pass") };
}

// Shows the limit if the number is past it
double numberIn(QTableWidgetItem* item, double low, double high)
{
    const double typed = item->data(Qt::EditRole).toDouble();
    const double value = std::clamp(typed, low, high);
    if (value != typed)
        item->setData(Qt::EditRole, value);
    return value;
}

QTableWidgetItem* numberItem(double value)
{
    auto* item = new QTableWidgetItem;
    item->setData(Qt::EditRole, value);
    return item;
}

} // namespace

StageEditor::StageEditor(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::StageEditor)
{
    ui->setupUi(this);
    ui->bandTable->setItemDelegate(new ChoiceDelegate(this));
    for (QTableWidget* table : { ui->bandTable, ui->pointTable }) {
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        connect(table, &QTableWidget::itemChanged, this, &StageEditor::read);
    }
    for (QDoubleSpinBox* spin : findChildren<QDoubleSpinBox*>())
        connect(spin, &QDoubleSpinBox::valueChanged, this, &StageEditor::read);
    for (QComboBox* combo : { ui->introCombo, ui->outroCombo, ui->backgroundCombo })
        connect(combo, &QComboBox::currentIndexChanged, this, &StageEditor::read);

    connect(ui->addBandButton, &QPushButton::clicked, this, [this] {
        addBand(EqBand());
        read();
    });
    connect(ui->addPointButton, &QPushButton::clicked, this, [this] {
        addPoint(CurvePoint());
        read();
    });
    connect(ui->removeBandButton, &QPushButton::clicked, this, [this] {
        ui->bandTable->removeRow(ui->bandTable->currentRow());
        read();
    });
    connect(ui->removePointButton, &QPushButton::clicked, this, [this] {
        ui->pointTable->removeRow(ui->pointTable->currentRow());
        read();
    });
    connect(ui->introBrowse, &QPushButton::clicked, this, [this] { browseClip(ui->introCombo); });
    connect(ui->outroBrowse, &QPushButton::clicked, this, [this] { browseClip(ui->outroCombo); });
    connect(ui->backgroundBrowse, &QPushButton::clicked, this, [this] { browseClip(ui->backgroundCombo); });
    clear();
}

StageEditor::~StageEditor()
{
    delete ui;
}

QList<Stage> StageEditor::newStages()
{
    return {
        { EqStage{ { EqBand() } } },
        { DistortionStage{ { { -60.0, -60.0 }, { 0.0, 0.0 } } } },
        { GainStage() },
        { RingModulationStage() },
        { TrimStage() },
        { NormalizeStage() },
        { LimiterStage() },
        { BackgroundStage() },
        { ClipsStage{ ":/Clips/MsgIntro.wav", 0.0, ":/Clips/MsgOutro.wav", 0.0 } },
    };
}

QString StageEditor::stageName(const Stage& stage)
{
    static const char* const Names[] = { QT_TR_NOOP("EQ"), QT_TR_NOOP("Distortion"), QT_TR_NOOP("Volume"),
        QT_TR_NOOP("Ring modulation"), QT_TR_NOOP("Trim silence"), QT_TR_NOOP("Normalize"), QT_TR_NOOP("Limiter"),
        QT_TR_NOOP("Background sound"), QT_TR_NOOP("Beeps") };
    static_assert(std::size(Names) == std::variant_size_v<decltype(Stage::settings)>);
    return tr(Names[stage.settings.index()]);
}

void StageEditor::clear()
{
    ui->pages->setCurrentWidget(ui->emptyPage);
}

void StageEditor::setStage(const Stage& stage)
{
    m_loading = true;
    m_stage = stage;
    // The pages follow the variant, after the empty one
    ui->pages->setCurrentIndex(int(stage.settings.index()) + 1);
    std::visit([this](const auto& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, EqStage>) {
            ui->bandTable->setRowCount(0);
            for (const EqBand& band : s.bands)
                addBand(band);
        } else if constexpr (std::is_same_v<T, DistortionStage>) {
            ui->pointTable->setRowCount(0);
            for (const CurvePoint& point : s.points)
                addPoint(point);
        } else if constexpr (std::is_same_v<T, GainStage>) {
            ui->gainSpin->setValue(s.gainDb);
        } else if constexpr (std::is_same_v<T, RingModulationStage>) {
            ui->ringFrequencySpin->setValue(s.frequency);
            ui->ringAmountSpin->setValue(s.amplitude);
        } else if constexpr (std::is_same_v<T, TrimStage>) {
            ui->trimSpin->setValue(s.thresholdDb);
        } else if constexpr (std::is_same_v<T, NormalizeStage>) {
            ui->normalizeSpin->setValue(s.gainDb);
        } else if constexpr (std::is_same_v<T, LimiterStage>) {
            ui->ceilingSpin->setValue(s.ceilingDb);
            ui->releaseSpin->setValue(s.releaseMs);
        } else if constexpr (std::is_same_v<T, BackgroundStage>) {
            showClip(ui->backgroundCombo, s.path);
            ui->backgroundGain->setValue(s.gainDb);
        } else {
            showClip(ui->introCombo, s.introPath);
            ui->introGain->setValue(s.introGainDb);
            showClip(ui->outroCombo, s.outroPath);
            ui->outroGain->setValue(s.outroGainDb);
        }
    }, stage.settings);
    m_loading = false;
}

void StageEditor::read()
{
    if (m_loading || ui->pages->currentWidget() == ui->emptyPage)
        return;
    m_loading = true;   // Numbers out of range are corrected in the tables
    std::visit([this](auto& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, EqStage>) {
            const auto number = [this](int row, int column, double low, double high) {
                return numberIn(ui->bandTable->item(row, column), low, high);
            };
            s.bands.clear();
            for (int row = 0; row < ui->bandTable->rowCount(); ++row) {
                const int type = int(bandNames().indexOf(ui->bandTable->item(row, 0)->text()));
                s.bands.push_back({ EqBand::Type(std::max(0, type)), number(row, 1, 10, 20000), number(row, 2, -60, 60),
                    number(row, 3, 0.05, 10) });
            }
        } else if constexpr (std::is_same_v<T, DistortionStage>) {
            const auto number = [this](int row, int column) {
                return numberIn(ui->pointTable->item(row, column), -120.0, 40.0);
            };
            s.points.clear();
            for (int row = 0; row < ui->pointTable->rowCount(); ++row)
                s.points.push_back({ number(row, 0), number(row, 1) });
            std::stable_sort(s.points.begin(), s.points.end(),
                [](const CurvePoint& a, const CurvePoint& b) { return a.inDb < b.inDb; });
        } else if constexpr (std::is_same_v<T, GainStage>) {
            s.gainDb = ui->gainSpin->value();
        } else if constexpr (std::is_same_v<T, RingModulationStage>) {
            s.frequency = ui->ringFrequencySpin->value();
            s.amplitude = ui->ringAmountSpin->value();
        } else if constexpr (std::is_same_v<T, TrimStage>) {
            s.thresholdDb = ui->trimSpin->value();
        } else if constexpr (std::is_same_v<T, NormalizeStage>) {
            s.gainDb = ui->normalizeSpin->value();
        } else if constexpr (std::is_same_v<T, LimiterStage>) {
            s.ceilingDb = ui->ceilingSpin->value();
            s.releaseMs = ui->releaseSpin->value();
        } else if constexpr (std::is_same_v<T, BackgroundStage>) {
            s.path = ui->backgroundCombo->currentData().toString();
            s.gainDb = ui->backgroundGain->value();
        } else {
            s.introPath = ui->introCombo->currentData().toString();
            s.introGainDb = ui->introGain->value();
            s.outroPath = ui->outroCombo->currentData().toString();
            s.outroGainDb = ui->outroGain->value();
        }
    }, m_stage.settings);
    m_loading = false;
    emit edited();
}

void StageEditor::addBand(const EqBand& band)
{
    const bool loading = std::exchange(m_loading, true);
    const int row = ui->bandTable->rowCount();
    ui->bandTable->insertRow(row);
    auto* type = new QTableWidgetItem(bandNames().value(int(band.type)));
    type->setData(LineListModel::ChoicesRole, bandNames());
    ui->bandTable->setItem(row, 0, type);
    ui->bandTable->setItem(row, 1, numberItem(band.frequency));
    ui->bandTable->setItem(row, 2, numberItem(band.gainDb));
    ui->bandTable->setItem(row, 3, numberItem(band.width));
    ui->bandTable->setCurrentCell(row, 1);
    m_loading = loading;
}

void StageEditor::addPoint(const CurvePoint& point)
{
    const bool loading = std::exchange(m_loading, true);
    const int row = ui->pointTable->rowCount();
    ui->pointTable->insertRow(row);
    ui->pointTable->setItem(row, 0, numberItem(point.inDb));
    ui->pointTable->setItem(row, 1, numberItem(point.outDb));
    ui->pointTable->setCurrentCell(row, 0);
    m_loading = loading;
}

void StageEditor::showClip(QComboBox* combo, const QString& path)
{
    combo->clear();
    combo->addItem(tr("None"), QString());
    if (combo != ui->backgroundCombo) {
        combo->addItem(tr("Built-in intro beep"), ":/Clips/MsgIntro.wav");
        combo->addItem(tr("Built-in outro beep"), ":/Clips/MsgOutro.wav");
    }
    if (combo->findData(path) < 0) {
        combo->addItem(QFileInfo(path).fileName(), path);
        combo->setItemData(combo->count() - 1, QDir::toNativeSeparators(path), Qt::ToolTipRole);
    }
    combo->setCurrentIndex(combo->findData(path));
}

void StageEditor::browseClip(QComboBox* combo)
{
    QSettings settings;
    QStringList patterns;
    for (const QString& extension : AudioFile::extensions())
        patterns.append("*." + extension);
    const QString path = QFileDialog::getOpenFileName(this, tr("Choose Sound"),
        settings.value("paths/lastClipDir").toString(), tr("Audio files (%1)").arg(patterns.join(' ')));
    if (path.isEmpty())
        return;
    settings.setValue("paths/lastClipDir", QFileInfo(path).absolutePath());
    m_loading = true;
    showClip(combo, QDir::cleanPath(path));
    m_loading = false;
    read();
}
