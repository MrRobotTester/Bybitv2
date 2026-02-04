#ifndef BYBITBOT_H
#define BYBITBOT_H

#include <string>
#include <memory>
#include <thread>
#include <atomic>

class BybitBot {
public:
    BybitBot(const std::string& api_key, const std::string& api_secret);
    ~BybitBot();

    void start();
    void stop();
    void printReport();

private:
    void runTradingLoop();

    std::string api_key;
    std::string api_secret;
    std::atomic<bool> running;
    std::thread trading_thread;
};

#endif