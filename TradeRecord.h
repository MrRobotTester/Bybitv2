#ifndef TRADERECORD_H
#define TRADERECORD_H

#include <string>
#include <ctime>

struct TradeRecord {
    std::string symbol;
    std::string direction;
    double entry_price;
    double exit_price;
    double quantity;
    double pnl;
    double pnl_percent;
    std::time_t entry_time;
    std::time_t exit_time;
    std::string reason;
    std::string status; // "WIN" arba "LOSS"
};

#endif // TRADERECORD_H