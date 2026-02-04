#include <QApplication>
#include "TradingGUI.h"
#include "ScalpingBot.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    ScalpingBot* bot = new ScalpingBot();
    TradingGUI gui;
    gui.setBot(bot);
    gui.show();

    return app.exec();
}
