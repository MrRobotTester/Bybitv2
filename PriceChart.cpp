#include "PriceChart.h"

PriceChart::PriceChart(QWidget* parent) : QWidget(parent), minPrice(0), maxPrice(0)
{
    setupChart();
}

void PriceChart::setupChart()
{
    QVBoxLayout* layout = new QVBoxLayout(this);

    chart = new QChart();
    chart->setTitle("Price Movement");
    chart->setAnimationOptions(QChart::NoAnimation);
    chart->legend()->setVisible(true);

    chartView = new QChartView(chart);
    chartView->setRenderHint(QPainter::Antialiasing);

    layout->addWidget(chartView);

    // Price series
    priceSeries = new QLineSeries();
    priceSeries->setName("Price");
    priceSeries->setColor(QColor(0, 120, 215));

    // Trade markers
    buyMarkers = new QScatterSeries();
    buyMarkers->setName("Buy Trades");
    buyMarkers->setMarkerShape(QScatterSeries::MarkerShapeCircle);
    buyMarkers->setColor(QColor(0, 255, 0));
    buyMarkers->setBorderColor(QColor(0, 200, 0));
    buyMarkers->setMarkerSize(10);

    sellMarkers = new QScatterSeries();
    sellMarkers->setName("Sell Trades");
    sellMarkers->setMarkerShape(QScatterSeries::MarkerShapeCircle);
    sellMarkers->setColor(QColor(255, 0, 0));
    sellMarkers->setBorderColor(QColor(200, 0, 0));
    sellMarkers->setMarkerSize(10);

    chart->addSeries(priceSeries);
    chart->addSeries(buyMarkers);
    chart->addSeries(sellMarkers);

    // Create axes properly for Qt6
    QValueAxis* axisX = new QValueAxis();
    QValueAxis* axisY = new QValueAxis();

    axisX->setTitleText("Time");
    axisY->setTitleText("Price");

    chart->addAxis(axisX, Qt::AlignBottom);
    chart->addAxis(axisY, Qt::AlignLeft);

    priceSeries->attachAxis(axisX);
    priceSeries->attachAxis(axisY);
    buyMarkers->attachAxis(axisX);
    buyMarkers->attachAxis(axisY);
    sellMarkers->attachAxis(axisX);
    sellMarkers->attachAxis(axisY);
}

// PriceChart.cpp - pakeiskite updatePrice() funkciją:
void PriceChart::updatePrice(const QString& symbol, double price)
{
    static int pointCount = 0;
    pointCount++;

    priceSeries->append(pointCount, price);

    // Update price range
    if (minPrice == 0 || price < minPrice) minPrice = price;
    if (maxPrice == 0 || price > maxPrice) maxPrice = price;

    // Keep only last 100 points
    if (priceSeries->count() > 100) {
        priceSeries->remove(0);
    }

    // Update Y axis range with some padding
    double range = maxPrice - minPrice;
    if (range > 0) {
        // Get the Y axis properly
        QList<QAbstractAxis*> axes = chart->axes(Qt::Vertical);
        if (!axes.isEmpty()) {
            QValueAxis* axisY = qobject_cast<QValueAxis*>(axes.first());
            if (axisY) {
                axisY->setRange(minPrice - range * 0.1, maxPrice + range * 0.1);
            }
        }
    }
}

void PriceChart::addTradeMarker(const TradeRecord& trade)
{
    QScatterSeries* markerSeries = (trade.direction == "BUY") ? buyMarkers : sellMarkers;

    // Use the last point's X coordinate
    double x = priceSeries->count();
    double y = trade.entry_price;

    markerSeries->append(x, y);
}