#include "ScalpingBot.h"
#include "BybitBot.h"
#include <iostream>

ScalpingBot::ScalpingBot() : running(false) {}

ScalpingBot::~ScalpingBot() {
    stop();
}

void ScalpingBot::start() {
    if (running) return;
    running = true;

    std::string api_key = "F";
    std::string api_secret = "Xy";

    bot = std::make_unique<BybitBot>(api_key, api_secret);
    bot->start();
}

void ScalpingBot::stop() {
    if (!running) return;
    running = false;
    if (bot) bot->stop();
}
