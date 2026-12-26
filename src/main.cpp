// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
int main(int argc, char **argv) {
    oe::EncoderApplication app(argc,argv);
    app.setOrganizationName("Orange Encoder");
    app.setApplicationName("Orange Encoder");
    app.setApplicationVersion(OE_VERSION);
    oe::installStyle(app);
    oe::MainWindow window;
    window.show();
    app.attach(window);
    if (argc>1) window.addPaths(app.arguments().mid(1));
    return app.exec();
}
