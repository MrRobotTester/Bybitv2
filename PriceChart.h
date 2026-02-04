#ifndef PRICECHART_H
#define PRICECHART_H

#include <QWidget>
#include <QtCharts>
#include "TradeRecord.h"

class PriceChart : public QWidget
{
    Q_OBJECT

public:
    explicit PriceChart(QWidget* parent = nullptr);
    void updatePrice(const QString& symbol, double price);
    void addTradeMarker(const TradeRecord& trade);

private:
    void setupChart();

    QChart* chart;
    QChartView* chartView;
    QLineSeries* priceSeries;
    QScatterSeries* buyMarkers;
    QScatterSeries* sellMarkers;

    double minPrice;
    double maxPrice;
};

#endif // PRICECHART_H