#pragma once
#include <memory>
#include "BybitBot.h"

class ScalpingBot {
public:
    ScalpingBot();
    ~ScalpingBot();

    void start();
    void stop();

private:
    std::unique_ptr<BybitBot> bot;
    bool running;
};
