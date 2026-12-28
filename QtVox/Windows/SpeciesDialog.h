#pragma once

#include <QDialog>
#include <QHash>
#include <QSet>

#include <memory>

#include "Project/SoundSetup.h"

class QTableWidgetItem;
namespace Ui { class SpeciesDialog; }

class SpeciesDialog : public QDialog
{
    Q_OBJECT

public:
    // Species in use cannot be removed. Imported sounds go in the project folder.
    SpeciesDialog(const SoundSetup& setup, const QSet<QString>& inUse, const QString& projectFolder,
        QWidget* parent = nullptr);
    ~SpeciesDialog() override;

    const SoundSetup& setup() const { return m_setup; }
    // Old names to new ones, for species that were already there
    QHash<QString, QString> renamed() const;

    bool importFile(const QString& path);
    void addPack(const QString& folder);
    void reject() override;

signals:
    void auditionRequested(const AudioBuffer& audio);

private:
    SpeciesProfile* current();
    void showList(int select);
    void showSpecies();
    void showPacks();
    void showSnippets();
    void readSpecies();
    void onSnippetChanged(QTableWidgetItem* item);
    void filterSnippets();
    void rename();
    void addSpecies(SpeciesProfile profile);
    void removeSpecies();
    void onImport();
    void onExport();

    Ui::SpeciesDialog* ui;
    SoundSetup m_setup;
    QStringList m_originalNames;    // One for each species; empty for new ones
    QSet<QString> m_inUse;
    QString m_projectFolder;
    QStringList m_importedFolders;
    std::shared_ptr<const SnippetPack> m_pack;  // As it comes, without this species' settings
    bool m_loading = false;
};
