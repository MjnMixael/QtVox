#include "ImportDialog.h"
#include "ui_ImportDialog.h"

#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QTimer>

#include <algorithm>

#include "Models/ImportModel.h"
#include "Models/LineListModel.h"
#include "Widgets/ChoiceDelegate.h"

namespace {

const QString TemplateKey = QStringLiteral("import/fredTemplate");
const QString VasudanKey = QStringLiteral("import/vasudanWords");

} // namespace

ImportDialog::ImportDialog(const QString& path, const QByteArray& data, const Project& project, QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::ImportDialog)
    , m_model(new ImportModel(project, this))
    , m_filter(new QSortFilterProxyModel(this))
    , m_readTimer(new QTimer(this))
    , m_text(ScriptFile::decode(data))
{
    ui->setupUi(this);
    setWindowTitle(tr("Import %1").arg(QFileInfo(path).fileName()));

    const QString suffix = QFileInfo(path).suffix().toLower();
    m_isFred = suffix != "csv" && suffix != "tsv" && ScriptFile::looksLikeFred(m_text);
    ui->fredBox->setVisible(m_isFred);
    ui->csvBox->setVisible(!m_isFred);

    QSettings settings;
    ui->templateEdit->setPlainText(settings.value(TemplateKey, ScriptFile::defaultTemplate()).toString());
    ui->templateEdit->setFixedHeight(ui->templateEdit->fontMetrics().lineSpacing() * 5 + 10);
    ui->vasudanEdit->setText(settings.value(VasudanKey, ScriptImport::defaultVasudanWords().join(", ")).toString());

    m_filter->setSourceModel(m_model);
    m_filter->setFilterKeyColumn(-1);
    m_filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    ui->table->setModel(m_filter);
    ui->table->setItemDelegate(new ChoiceDelegate(this));
    QHeaderView* header = ui->table->horizontalHeader();
    header->setSectionResizeMode(ImportModel::Text, QHeaderView::Stretch);
    header->resizeSection(ImportModel::FileName, 200);
    header->resizeSection(ImportModel::Speaker, 150);
    header->resizeSection(ImportModel::Section, 120);
    header->resizeSection(ImportModel::Species, 80);
    header->resizeSection(ImportModel::TreatmentColumn, 85);
    header->resizeSection(ImportModel::Status, 200);

    if (!m_isFred) {
        m_csv = ScriptFile::readCsv(m_text);
        setupCsvColumns();
    }

    // Typing in the options rereads the script; wait for a pause
    m_readTimer->setSingleShot(true);
    m_readTimer->setInterval(300);
    connect(m_readTimer, &QTimer::timeout, this, &ImportDialog::readScript);
    const auto later = [this] { m_readTimer->start(); };
    connect(ui->templateEdit, &QPlainTextEdit::textChanged, this, later);
    connect(ui->vasudanEdit, &QLineEdit::textEdited, this, later);
    connect(ui->templateReset, &QPushButton::clicked, this,
        [this] { ui->templateEdit->setPlainText(ScriptFile::defaultTemplate()); });
    for (QComboBox* combo : { ui->fileColumn, ui->textColumn, ui->speakerColumn, ui->speciesColumn, ui->treatmentColumn })
        connect(combo, &QComboBox::activated, this, &ImportDialog::readScript);
    connect(ui->headerCheck, &QCheckBox::clicked, this, &ImportDialog::readScript);

    connect(ui->filterEdit, &QLineEdit::textChanged, m_filter, &QSortFilterProxyModel::setFilterFixedString);
    connect(ui->table, &QWidget::customContextMenuRequested, this, &ImportDialog::onTableMenu);
    connect(m_model, &QAbstractItemModel::dataChanged, this, &ImportDialog::updateSummary);
    connect(m_model, &QAbstractItemModel::modelReset, this, &ImportDialog::updateSummary);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &ImportDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &ImportDialog::reject);

    readScript();
}

ImportDialog::~ImportDialog()
{
    delete ui;
}

QList<ImportRow> ImportDialog::rows() const
{
    return m_model->rows();
}

void ImportDialog::accept()
{
    // Enter in an option box should show its effect first, not import the old rows
    if (m_readTimer->isActive()) {
        m_readTimer->stop();
        readScript();
        return;
    }
    QSettings settings;
    if (m_isFred)
        settings.setValue(TemplateKey, ui->templateEdit->toPlainText());
    settings.setValue(VasudanKey, ui->vasudanEdit->text());
    QDialog::accept();
}

void ImportDialog::setupCsvColumns()
{
    const ScriptFile::CsvColumns guess = ScriptFile::guessColumns(m_csv);
    const QStringList first = m_csv.value(0);
    const auto fill = [&first](QComboBox* combo, int current) {
        combo->addItem(tr("(None)"), -1);
        for (int i = 0; i < first.size(); ++i)
            combo->addItem(tr("%1: %2").arg(i + 1).arg(first[i].simplified().left(30)), i);
        combo->setCurrentIndex(current + 1);
    };
    fill(ui->fileColumn, guess.fileName);
    fill(ui->textColumn, guess.text);
    fill(ui->speakerColumn, guess.speaker);
    fill(ui->speciesColumn, guess.species);
    fill(ui->treatmentColumn, guess.treatment);
    ui->headerCheck->setChecked(guess.hasHeader);
}

void ImportDialog::readScript()
{
    m_readTimer->stop();
    if (m_isFred) {
        m_contents = ScriptFile::readFred(m_text, ui->templateEdit->toPlainText());
    } else {
        ScriptFile::CsvColumns columns;
        columns.fileName = ui->fileColumn->currentData().toInt();
        columns.text = ui->textColumn->currentData().toInt();
        columns.speaker = ui->speakerColumn->currentData().toInt();
        columns.species = ui->speciesColumn->currentData().toInt();
        columns.treatment = ui->treatmentColumn->currentData().toInt();
        columns.hasHeader = ui->headerCheck->isChecked();
        m_contents = ScriptFile::linesFromCsv(m_csv, columns);
    }
    const ScriptImport::Rows rows = ScriptImport::makeRows(m_contents.lines, vasudanWords());
    m_repeats = rows.repeats;
    m_model->setRows(rows.rows);
}

void ImportDialog::updateSummary()
{
    const int count = m_model->importCount();
    QPushButton* ok = ui->buttonBox->button(QDialogButtonBox::Ok);
    ok->setText(tr("Import %n Line(s)", nullptr, count));
    ok->setEnabled(count > 0);

    if (!m_contents.error.isEmpty()) {
        ui->summary->setText(m_contents.error);
        return;
    }
    const auto counted = [this](ImportRow::Action action) {
        return int(std::count_if(m_model->rows().begin(), m_model->rows().end(),
            [action](const ImportRow& row) { return row.action == action; }));
    };
    QStringList parts{ tr("%n new", nullptr, counted(ImportRow::Action::Add)) };
    if (const int n = counted(ImportRow::Action::UpdateText))
        parts.append(tr("%n with changed text", nullptr, n));
    if (const int n = counted(ImportRow::Action::Unchanged))
        parts.append(tr("%n already in the project", nullptr, n));
    if (const int n = counted(ImportRow::Action::Blocked))
        parts.append(tr("%n that cannot be imported", nullptr, n));
    if (m_repeats > 0)
        parts.append(tr("%n repeated and left out", nullptr, m_repeats));
    QString text = parts.join(", ");
    if (!m_contents.unread.isEmpty())
        text += '\n' + tr("%n part(s) of the script do not match the entry format, starting with: %1", nullptr,
            int(m_contents.unread.size())).arg(m_contents.unread.first().simplified().left(80));
    ui->summary->setText(text);
}

void ImportDialog::onTableMenu(const QPoint& position)
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty())
        return;
    QMenu menu(this);
    menu.addAction(tr("&Include"), this, [this, rows] { m_model->setIncluded(rows, true); });
    menu.addAction(tr("&Leave Out"), this, [this, rows] { m_model->setIncluded(rows, false); });
    menu.addSeparator();
    for (const Treatment treatment : { Treatment::Radio, Treatment::Standard })
        menu.addAction(tr("Set to %1").arg(LineListModel::treatmentName(treatment)), this,
            [this, rows, treatment] { m_model->setTreatment(rows, treatment); });
    menu.addSeparator();
    for (const QString& species : Project::speciesNames())
        menu.addAction(tr("Set to %1").arg(species), this, [this, rows, species] { m_model->setSpecies(rows, species); });
    menu.exec(ui->table->viewport()->mapToGlobal(position));
}

QList<int> ImportDialog::selectedRows() const
{
    QList<int> rows;
    const QModelIndexList indexes = ui->table->selectionModel()->selectedRows();
    for (const QModelIndex& index : indexes)
        rows.append(m_filter->mapToSource(index).row());
    return rows;
}

QStringList ImportDialog::vasudanWords() const
{
    QStringList words;
    for (const QString& word : ui->vasudanEdit->text().split(',', Qt::SkipEmptyParts))
        if (!word.trimmed().isEmpty())
            words.append(word.trimmed());
    return words;
}
