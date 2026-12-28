#pragma once

#include <QDialog>
#include <QStringList>

#include "Script/ScriptFile.h"
#include "Script/ScriptImport.h"

class ImportModel;
class QComboBox;
class QSortFilterProxyModel;
class QTimer;
namespace Ui { class ImportDialog; }

// Shows what a script holds and lets the user fix it before it goes into the project
class ImportDialog : public QDialog
{
    Q_OBJECT

public:
    ImportDialog(const QString& path, const QByteArray& data, const Project& project, QWidget* parent = nullptr);
    ~ImportDialog() override;

    // Every row; only the ones marked for import change the project
    QList<ImportRow> rows() const;

    void accept() override;

private:
    void setupCsvColumns();
    void readScript();
    void updateSummary();
    void onTableMenu(const QPoint& position);
    QList<int> selectedRows() const;
    QStringList vasudanWords() const;

    Ui::ImportDialog* ui;
    ImportModel* m_model;
    QSortFilterProxyModel* m_filter;
    QTimer* m_readTimer;
    QString m_text;
    bool m_isFred = false;
    QList<QStringList> m_csv;
    ScriptContents m_contents;
    int m_repeats = 0;
};
