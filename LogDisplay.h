#ifndef LOGDISPLAY_H
#define LOGDISPLAY_H

#include <QTextEdit>
#include <QDateTime>

class LogDisplay : public QTextEdit
{
    Q_OBJECT

public:
    explicit LogDisplay(QWidget* parent = nullptr);
    void addLog(const QString& message, const QString& level = "INFO");

private:
    QString getColorForLevel(const QString& level);
};

#endif // LOGDISPLAY_H