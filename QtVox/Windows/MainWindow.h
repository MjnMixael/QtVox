#pragma once

#include <QMainWindow>

namespace Ui { class MainWindow; }

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void setupConnections();
    void restoreLayout();
    void saveLayout();

    void onOptions();
    void onAbout();

    Ui::MainWindow* ui;
};
