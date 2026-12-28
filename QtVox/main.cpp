#include <QApplication>
#include <QFileInfo>
#include <QIcon>

#include "Theme.h"
#include "Windows/MainWindow.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("QtVox");
    QCoreApplication::setApplicationName("QtVox");
    QCoreApplication::setApplicationVersion(QTVOX_VERSION);
    app.setWindowIcon(QIcon(":/Resources/icon.png"));
    Theme::apply(Theme::saved());

    MainWindow window;
    window.show();

    const QStringList arguments = app.arguments();
    if (arguments.size() > 1)
        window.openProject(QFileInfo(arguments[1]).absoluteFilePath());

    return app.exec();
}
