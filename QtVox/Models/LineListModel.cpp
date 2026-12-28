#include "Models/LineListModel.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <functional>

LineListModel::LineListModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void LineListModel::setProject(Project* project)
{
    beginResetModel();
    m_project = project;
    m_status.clear();
    if (m_project)
        for (const Line& line : m_project->lines)
            m_status.push_back(m_project->status(line));
    endResetModel();
}

void LineListModel::addLines(std::vector<Line> lines)
{
    if (!m_project || lines.empty())
        return;
    const int first = rowCount();
    beginInsertRows(QModelIndex(), first, first + int(lines.size()) - 1);
    for (Line& line : lines) {
        line.id = Project::nextLineId();
        m_status.push_back(m_project->status(line));
        m_project->lines.push_back(std::move(line));
    }
    endInsertRows();
    emit edited();
}

void LineListModel::removeRows(QList<int> rows)
{
    if (rows.isEmpty())
        return;
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (const int row : rows) {
        beginRemoveRows(QModelIndex(), row, row);
        m_project->lines.erase(m_project->lines.begin() + row);
        m_status.erase(m_status.begin() + row);
        endRemoveRows();
    }
    emit edited();
}

void LineListModel::setTreatment(const QList<int>& rows, Treatment treatment)
{
    for (const int row : rows) {
        Line& line = m_project->lines[size_t(row)];
        if (line.treatment == treatment)
            continue;
        line.treatment = treatment;
        lineEdited(row);
    }
}

void LineListModel::setAudio(int row, const QString& path)
{
    m_project->lines[size_t(row)].audioPath = path;
    lineEdited(row);
}

void LineListModel::applyResult(const ExportResult& result)
{
    if (result.outcome == ExportResult::Outcome::Cancelled)
        return;
    const auto line = std::find_if(m_project->lines.begin(), m_project->lines.end(),
        [&result](const Line& l) { return l.id == result.lineId; });
    if (line == m_project->lines.end())
        return;

    line->error = result.error;
    if (result.outcome == ExportResult::Outcome::Done) {
        line->error.clear();
        line->exportKey = result.key;
        emit edited();
    }
    updateRow(int(line - m_project->lines.begin()));
}

void LineListModel::refreshStatus()
{
    for (int row = 0; row < rowCount(); ++row)
        if (m_project->status(m_project->lines[size_t(row)]) != m_status[size_t(row)])
            updateRow(row);
}

int LineListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() || !m_project ? 0 : int(m_project->lines.size());
}

int LineListModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant LineListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_project)
        return QVariant();
    const Line& line = m_project->lines[size_t(index.row())];
    const LineStatus status = m_status[size_t(index.row())];

    if (role == ChoicesRole) {
        if (index.column() == TreatmentColumn)
            return QStringList{ treatmentName(Treatment::Radio), treatmentName(Treatment::Standard) };
        if (index.column() == Species) {
            QStringList names;
            for (const SpeciesProfile& profile : Project::profiles())
                names.append(profile.name);
            return names;
        }
        return QVariant();
    }

    if (role == Qt::ToolTipRole) {
        if (index.column() == Status)
            return line.error;
        if (index.column() == Audio)
            return QDir::toNativeSeparators(line.audioPath);
        if (index.column() == Text)
            return line.text;
        return QVariant();
    }

    if (role == Qt::ForegroundRole && index.column() == Status) {
        // Readable on both light and dark
        if (status == LineStatus::Failed || status == LineStatus::AudioMissing)
            return QColor(214, 84, 84);
        if (status == LineStatus::Exported)
            return QColor(64, 160, 96);
        if (status == LineStatus::Changed)
            return QColor(200, 134, 40);
        return QVariant();
    }

    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return QVariant();
    switch (index.column()) {
    case FileName:
        return line.fileName;
    case Text:
        return role == Qt::DisplayRole ? line.text.simplified() : line.text;
    case Species:
        return line.species;
    case TreatmentColumn:
        return treatmentName(line.treatment);
    case Audio:
        return QFileInfo(line.audioPath).fileName();
    case Status:
        switch (status) {
        case LineStatus::NeedsAudio: return tr("Needs audio");
        case LineStatus::AudioMissing: return tr("Audio missing");
        case LineStatus::Ready: return tr("Ready");
        case LineStatus::Exported: return tr("Exported");
        case LineStatus::Changed: return tr("Changed since export");
        case LineStatus::Failed: return tr("Failed");
        }
    }
    return QVariant();
}

QVariant LineListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant();
    if (orientation == Qt::Vertical)
        return section + 1;
    switch (section) {
    case FileName: return tr("File Name");
    case Text: return tr("Text");
    case Species: return tr("Species");
    case TreatmentColumn: return tr("Treatment");
    case Audio: return tr("Audio");
    case Status: return tr("Status");
    }
    return QVariant();
}

Qt::ItemFlags LineListModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() <= TreatmentColumn)
        flags |= Qt::ItemIsEditable;
    return flags;
}

bool LineListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid() || role != Qt::EditRole)
        return false;
    Line& line = m_project->lines[size_t(index.row())];
    const QString text = value.toString();

    switch (index.column()) {
    case FileName: {
        // Names often come with an extension; the export format decides that here
        QString name = text.trimmed();
        if (name.endsWith(".ogg", Qt::CaseInsensitive) || name.endsWith(".wav", Qt::CaseInsensitive))
            name.chop(4);
        if (name == line.fileName || !Project::fileNameProblem(name).isEmpty())
            return false;
        line.fileName = name;
        break;
    }
    case Text:
        if (text == line.text)
            return false;
        line.text = text;
        break;
    case Species:
        if (text == line.species)
            return false;
        line.species = text;
        break;
    case TreatmentColumn: {
        const Treatment treatment = text == treatmentName(Treatment::Standard) ? Treatment::Standard : Treatment::Radio;
        if (treatment == line.treatment)
            return false;
        line.treatment = treatment;
        break;
    }
    default:
        return false;
    }
    lineEdited(index.row());
    return true;
}

QString LineListModel::treatmentName(Treatment treatment)
{
    return treatment == Treatment::Radio ? tr("Radio") : tr("Standard");
}

void LineListModel::lineEdited(int row)
{
    m_project->lines[size_t(row)].error.clear();
    updateRow(row);
    emit edited();
}

void LineListModel::updateRow(int row)
{
    m_status[size_t(row)] = m_project->status(m_project->lines[size_t(row)]);
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
}
