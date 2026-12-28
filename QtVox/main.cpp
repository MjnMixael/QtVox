#include <QApplication>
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

    return app.exec();
}
