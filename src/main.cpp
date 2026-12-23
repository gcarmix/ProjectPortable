#include "ui/mainwindow.h"
#include "ui/theme.h"
#include <QApplication>


int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("ProjectPortable");
    app.setApplicationVersion(PP_VERSION);
    pp::ui::applyTheme(app);

    pp::ui::MainWindow w;
    w.show();
    const QStringList args = app.arguments();
    if (args.size() > 1) w.openFile(args[1]);
    return app.exec();
}
