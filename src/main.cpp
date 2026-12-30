#include "ui/mainwindow.h"
#include "ui/theme.h"
#include <QApplication>
#include <QFileOpenEvent>
#include <functional>

// macOS hands over files opened in the Finder as events instead of command line arguments.
class App : public QApplication {
public:
    using QApplication::QApplication;
    std::function<void(const QString &)> openFile;

protected:
    bool event(QEvent *e) override
    {
        if (e->type() != QEvent::FileOpen || !openFile) return QApplication::event(e);
        openFile(static_cast<QFileOpenEvent *>(e)->file());
        return true;
    }
};

int main(int argc, char **argv)
{
    App app(argc, argv);
    app.setApplicationName("ProjectPortable");
    app.setApplicationVersion(PP_VERSION);
    pp::ui::applyTheme(app);

    pp::ui::MainWindow w;
    app.openFile = [&w](const QString &path) { w.openRequested(path); };
    w.show();
    const QStringList args = app.arguments();
    if (args.size() > 1) w.openFile(args[1]);
    return app.exec();
}
