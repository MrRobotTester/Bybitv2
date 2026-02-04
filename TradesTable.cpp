#include "TradesTable.h"
#include <QDateTime>

TradesTable::TradesTable(QWidget* parent) : QTableWidget(parent)
{
    setupTable();
}

void TradesTable::setupTable()
{
    setColumnCount(7);
    setHorizontalHeaderLabels({
        "Time", "Symbol", "Direction", "Quantity", "PnL", "PnL%", "Status"
        });

    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setAlternatingRowColors(true);
    setSortingEnabled(true);

    horizontalHeader()->setStretchLastSection(true);
    horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
}

void TradesTable::addTrade(const TradeRecord& trade)
{
    int row = rowCount();
    insertRow(row);

    // Time
    setItem(row, 0, new QTableWidgetItem(
        QDateTime::fromSecsSinceEpoch(trade.exit_time).toString("hh:mm:ss")));

    // Symbol
    setItem(row, 1, new QTableWidgetItem(
        QString::fromStdString(trade.symbol)));

    // Direction
    QTableWidgetItem* directionItem = new QTableWidgetItem(
        QString::fromStdString(trade.direction));
    directionItem->setForeground(trade.direction == "BUY" ?
        QColor(0, 128, 0) : QColor(255, 0, 0));
    setItem(row, 2, directionItem);

    // Quantity
    setItem(row, 3, new QTableWidgetItem(
        QString::number(trade.quantity, 'f', 4)));

    // PnL
    setItem(row, 4, new QTableWidgetItem(
        QString::number(trade.pnl, 'f', 2)));

    // PnL%
    QTableWidgetItem* pnlPercentItem = new QTableWidgetItem(
        QString::number(trade.pnl_percent, 'f', 2) + "%");

    if (trade.pnl > 0) {
        pnlPercentItem->setForeground(QColor(0, 128, 0));
        pnlPercentItem->setBackground(QColor(240, 255, 240));
    }
    else {
        pnlPercentItem->setForeground(QColor(255, 0, 0));
        pnlPercentItem->setBackground(QColor(255, 240, 240));
    }
    setItem(row, 5, pnlPercentItem);

    // Status
    QTableWidgetItem* statusItem = new QTableWidgetItem(
        QString::fromStdString(trade.status));

    if (trade.status == "WIN") {
        statusItem->setForeground(QColor(0, 128, 0));
        statusItem->setBackground(QColor(240, 255, 240));
    }
    else {
        statusItem->setForeground(QColor(255, 0, 0));
        statusItem->setBackground(QColor(255, 240, 240));
    }
    setItem(row, 6, statusItem);

    // Scroll to bottom
    scrollToBottom();
}