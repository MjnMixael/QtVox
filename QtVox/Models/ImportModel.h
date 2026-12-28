#pragma once

#include <QAbstractTableModel>
#include <QList>

#include "Script/ScriptImport.h"

// Script lines under review before they go into the project
class ImportModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { FileName, Text, Speaker, Section, Species, TreatmentColumn, Status, ColumnCount };

    explicit ImportModel(const Project& project, QObject* parent = nullptr);

    void setRows(const QList<ImportRow>& rows);
    const QList<ImportRow>& rows() const { return m_rows; }

    // Rows that will change the project
    int importCount() const;
    static bool willImport(const ImportRow& row);

    void setIncluded(const QList<int>& rows, bool included);
    void setTreatment(const QList<int>& rows, Treatment treatment);
    void setSpecies(const QList<int>& rows, const QString& species);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

private:
    void recheck();

    const Project& m_project;
    QList<ImportRow> m_rows;
};
