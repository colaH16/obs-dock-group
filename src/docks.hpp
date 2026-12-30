#pragma once
#include "ui.hpp"
#include <memory>
#include <QAction>
#include <QDockWidget>
#include <QMainWindow>
#include <QPointer>

namespace odw {
class Docks final : public QObject {
public:
    Docks(QMainWindow *main, QAction *lock, QAction *reset, QAction *trigger, QString path);
    ~Docks() override;
    QList<Choice> choices() const;
    bool open(const QStringList &ids);
    void restore();
    QMainWindow *window() const { return host; }

private:
    struct Loan {
        QPointer<QDockWidget> dock;
        QString id;
        Qt::DockWidgetArea area;
        QDockWidget::DockWidgetFeatures features;
        bool hidden, floating;
        QRect geometry;
    };
    QPointer<QMainWindow> main, host;
    QList<QPointer<QMainWindow>> retired;
    QPointer<QAction> lock, reset, trigger;
    std::unique_ptr<QObject> session;
    QString file;
    QList<Loan> loans;
    QByteArray before, remainder;
    QList<QPointer<QDockWidget>> others;
    bool busy = false, selecting = false, cancel = false, resetEnabled = false;
    bool eventFilter(QObject *receiver, QEvent *event) override;
    void choose();
    void updateAction();
    void constrain();
    void release(bool persist);
    void applyLock();
    void arrange();
    QList<QPointer<QDockWidget>> remaining() const;
};
}
