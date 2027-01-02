#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QMediaPlayer>
#include <QTimer>

#include <cstdio>

#include "Speech/SpeechEngine.h"
#include "Theme.h"
#include "Windows/MainWindow.h"

namespace {

// Whether everything QtVox ships with is there. Run on finished packages.
int checkInstall()
{
    const QString problem = SpeechEngine::current().problem();
    if (!problem.isEmpty())
        std::fprintf(stderr, "Speech: %s\n", qPrintable(problem));
    const bool playback = QMediaPlayer().isAvailable();
    if (!playback)
        std::fprintf(stderr, "Playback is not available\n");
    return (problem.isEmpty() ? 0 : 2) | (playback ? 0 : 4);
}

} // namespace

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
    if (arguments.contains("--check")) {
        app.processEvents();
        return checkInstall();
    }
    if (arguments.size() > 1)
        window.openProject(QFileInfo(arguments[1]).absoluteFilePath());

    QTimer::singleShot(0, &window, &MainWindow::offerVoice);
    return app.exec();
}
