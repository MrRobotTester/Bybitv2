#ifndef TRADESTABLE_H
#define TRADESTABLE_H

#include <QTableWidget>
#include <QHeaderView>
#include "TradeRecord.h"

class TradesTable : public QTableWidget
{
    Q_OBJECT

public:
    explicit TradesTable(QWidget* parent = nullptr);
    void addTrade(const TradeRecord& trade);

private:
    void setupTable();
};

#endif // TRADESTABLE_H