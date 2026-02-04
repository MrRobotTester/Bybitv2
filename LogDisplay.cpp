#include "LogDisplay.h"
#include <QScrollBar>

LogDisplay::LogDisplay(QWidget* parent) : QTextEdit(parent)
{
    setReadOnly(true);
    setFont(QFont("Consolas", 9));
    setWordWrapMode(QTextOption::NoWrap);
}

void LogDisplay::addLog(const QString& message, const QString& level)
{
    QString color = getColorForLevel(level);
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");

    QString formattedMessage = QString("<span style='color: %1'>[%2] [%3] %4</span>")
        .arg(color)
        .arg(timestamp)
        .arg(level)
        .arg(message.toHtmlEscaped());

    append(formattedMessage);

    // Auto-scroll to bottom
    QScrollBar* scrollBar = verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
}

QString LogDisplay::getColorForLevel(const QString& level)
{
    if (level == "ERROR") return "#FF4444";
    if (level == "WARNING") return "#FFAA00";
    if (level == "SUCCESS") return "#44FF44";
    if (level == "TRADE") return "#4444FF";
    if (level == "PROFIT") return "#00AA00";
    if (level == "LOSS") return "#FF4444";
    return "#CCCCCC"; // Default color
}