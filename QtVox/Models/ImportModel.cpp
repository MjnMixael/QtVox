#include "Models/ImportModel.h"

#include <QColor>

#include <algorithm>

#include "Models/LineListModel.h"

ImportModel::ImportModel(const Project& project, QObject* parent)
    : QAbstractTableModel(parent)
    , m_project(project)
{
}

void ImportModel::setRows(const QList<ImportRow>& rows)
{
    beginResetModel();
    m_rows = rows;
    ScriptImport::check(m_rows, m_project);
    endResetModel();
}

int ImportModel::importCount() const
{
    return int(std::count_if(m_rows.begin(), m_rows.end(), willImport));
}

bool ImportModel::willImport(const ImportRow& row)
{
    return row.include && (row.action == ImportRow::Action::Add || row.action == ImportRow::Action::UpdateText);
}

void ImportModel::setIncluded(const QList<int>& rows, bool included)
{
    for (const int row : rows)
        m_rows[row].include = included;
    recheck();
}

void ImportModel::setTreatment(const QList<int>& rows, Treatment treatment)
{
    for (const int row : rows)
        m_rows[row].treatment = treatment;
    recheck();
}

void ImportModel::setSpecies(const QList<int>& rows, const QString& species)
{
    for (const int row : rows)
        m_rows[row].species = species;
    recheck();
}

int ImportModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int ImportModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant ImportModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return QVariant();
    const ImportRow& row = m_rows[index.row()];
    using Action = ImportRow::Action;

    if (role == Qt::CheckStateRole && index.column() == FileName)
        return willImport(row) ? Qt::Checked : Qt::Unchecked;
    if (role == LineListModel::ChoicesRole) {
        if (index.column() == Species)
            return m_project.sounds.speciesNames();
        if (index.column() == TreatmentColumn)
            return QStringList{ LineListModel::treatmentName(Treatment::Radio),
                LineListModel::treatmentName(Treatment::Standard) };
        return QVariant();
    }
    if (role == Qt::ToolTipRole)
        return index.column() == Text ? row.text : index.column() == Status ? row.note : QString();
    if (role == Qt::ForegroundRole && index.column() == Status) {
        if (row.action == Action::Blocked)
            return QColor(214, 84, 84);
        if (row.action == Action::UpdateText || !row.note.isEmpty())
            return QColor(200, 134, 40);
        return QVariant();
    }
    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return QVariant();

    switch (index.column()) {
    case FileName: return row.fileName;
    case Text: return role == Qt::DisplayRole ? row.text.simplified() : row.text;
    case Speaker: return row.speaker;
    case Section: return ScriptImport::sectionName(row.section);
    case Species: return row.species;
    case TreatmentColumn: return LineListModel::treatmentName(row.treatment);
    case Status: {
        const QString action = row.action == Action::Add ? tr("New")
            : row.action == Action::UpdateText ? tr("Text changed")
            : row.action == Action::Unchanged ? tr("Already in project") : QString();
        return action.isEmpty() ? row.note : row.note.isEmpty() ? action : tr("%1: %2").arg(action, row.note);
    }
    }
    return QVariant();
}

QVariant ImportModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant();
    if (orientation == Qt::Vertical)
        return section + 1;
    switch (section) {
    case FileName: return tr("File Name");
    case Text: return tr("Text");
    case Speaker: return tr("Speaker");
    case Section: return tr("Section");
    case Species: return tr("Species");
    case TreatmentColumn: return tr("Treatment");
    case Status: return tr("Status");
    }
    return QVariant();
}

Qt::ItemFlags ImportModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if (!index.isValid())
        return flags;
    const auto action = m_rows[index.row()].action;
    if (index.column() == FileName && (action == ImportRow::Action::Add || action == ImportRow::Action::UpdateText))
        flags |= Qt::ItemIsUserCheckable;
    // Species and treatment belong to the project once a line is in it
    const bool decided = action == ImportRow::Action::UpdateText || action == ImportRow::Action::Unchanged;
    if (index.column() == FileName || index.column() == Text
        || (!decided && (index.column() == Species || index.column() == TreatmentColumn)))
        flags |= Qt::ItemIsEditable;
    return flags;
}

bool ImportModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid())
        return false;
    ImportRow& row = m_rows[index.row()];
    if (role == Qt::CheckStateRole && index.column() == FileName) {
        row.include = value.toInt() == Qt::Checked;
    } else if (role == Qt::EditRole) {
        const QString text = value.toString();
        switch (index.column()) {
        case FileName: row.fileName = Project::withoutAudioExtension(text); break;
        case Text: row.text = text.trimmed(); break;
        case Species: row.species = text; break;
        case TreatmentColumn:
            row.treatment = text == LineListModel::treatmentName(Treatment::Standard) ? Treatment::Standard : Treatment::Radio;
            break;
        default: return false;
        }
    } else {
        return false;
    }
    recheck();
    return true;
}

// One row's name can change what is wrong with another
void ImportModel::recheck()
{
    ScriptImport::check(m_rows, m_project);
    if (!m_rows.isEmpty())
        emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
}
