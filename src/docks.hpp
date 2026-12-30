#pragma once
#include "ui.hpp"
#include <memory>
#include <optional>
#include <QAction>
#include <QEvent>
#include <QDockWidget>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
class QMessageBox;

namespace odw {
class Docks final : public QObject {
public:
    Docks(QMainWindow *main, QAction *lock, QAction *reset, QAction *trigger, QString path,
          QAction *ungroupAction = nullptr);
    ~Docks() override;
    QList<Choice> choices() const;
    // keepHidden leaves docks hidden that the saved window layout has hidden.
    bool open(const QStringList &ids, bool keepHidden = false);
    // Returns the docks for now; the window reopens at the next launch.
    void restore();
    // Returns the docks and stops reopening. The saved layout is kept.
    void ungroup();
    // Returns the docks before OBS saves its own layout.
    void prepareShutdown();
    // Reopens the window once after OBS has loaded, even while docks are locked.
    // True if it was opened, possibly without docks that are missing.
    bool resume();
    QMainWindow *window() const { return host; }

private:
    struct Loan {
        QPointer<QDockWidget> dock;
        QString id;
        Qt::DockWidgetArea area;
        QDockWidget::DockWidgetFeatures features;
        bool hidden, floating;
        QRect geometry;
        bool locked; // features were read while OBS had them locked
    };
    QPointer<QMainWindow> main, host;
    QList<QPointer<QMainWindow>> retired;
    QPointer<QAction> lock, reset, trigger, ungrouper;
    QPointer<QMessageBox> notice;
    QTimer autosave;
    std::unique_ptr<QObject> session;
    QString file;
    QList<Loan> loans;
    QByteArray before, remainder;
    QList<QPointer<QDockWidget>> activeTabs;
    QList<QPointer<QDockWidget>> others;
    std::optional<Layout> partial; // full layout to keep while some of its docks are missing
    bool busy = false, selecting = false, cancel = false, resetEnabled = false, resumed = false;
    bool resuming = false, reopen = false, saveFailed = false;
    bool eventFilter(QObject *receiver, QEvent *event) override;
    void choose();
    void updateAction();
    void constrain();
    void release(bool persist);
    bool changesLayout(const QObject *receiver, QEvent::Type type) const;
    bool saveWindow();
    bool store(const Layout &layout);
    void notify(const QString &text);
    void applyLock();
    void arrange();
    QList<QPointer<QDockWidget>> remaining() const;
};
}
