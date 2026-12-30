#include "docks.hpp"
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QFile>
#include <QListWidget>
#include <QMenu>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

using namespace odw;
#define CHECK(expr) do { if (!(expr)) qFatal("line %d: %s", __LINE__, #expr); } while (0)

class OBSDock final : public QDockWidget {
    Q_OBJECT
public:
    using QDockWidget::QDockWidget;
};
class Main : public QMainWindow {
public:
    QByteArray saved;
    void closeEvent(QCloseEvent *e) override
    {
        saved = saveState();
        e->ignore(); // simulated cancelled shutdown
    }
};
static void flush()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    qApp->processEvents();
}

void testLayout(const QString &path)
{
    QRect screen(-1920, -100, 1920, 1080), primary(0, 0, 1440, 900);
    const QRect desired(-1600, 0, 840, 640);
    CHECK(fitWindow(desired, {primary, screen}, primary) == desired);
    CHECK(primary.contains(fitWindow(desired, {primary}, primary)));
    CHECK(primary.contains(fitWindow({-200, -9000, 6000, 30000}, {primary}, primary)));
    CHECK(fitWindow({100, -20, 600, 500}, {primary}, primary).top() >= 28);
    CHECK(saveLayout(path, {{"one", "two"}, "state", desired}));
    CHECK(!saveLayout(path, {{"dup", "dup"}, "bad", desired}));
    auto data = loadLayout(path);
    CHECK(data.rect == desired && data.ids.size() == 2 && data.state == "state");
    for (const auto &bad : {QByteArray("broken"),
             QByteArray(R"({"version":1,"ids":["x"],"rect":[0,0,20,1],"state":"!"})"),
             QByteArray(R"({"version":1,"ids":[],"rect":[1e30,0,20,1],"state":""})"),
             QByteArray(1024*1024+1, 'X')}) {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(bad);
        f.close();
        CHECK(loadLayout(path).ids.isEmpty() && loadLayout(path).state.isEmpty());
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString path = tmp.filePath("config/layout.json");
    testLayout(path);
    Main main;
    main.resize(1200, 800);
    auto *preview = new QWidget;
    main.setCentralWidget(preview);
    QMenu menu(&main);
    menu.setObjectName("menuDocks");
    QAction lock, reset, trigger;
    lock.setCheckable(true);
    QStringList ids{"scenesDock","sourcesDock","mixerDock","transitionsDock","statsDock","controlsDock"};
    const auto add = [&](QString id) {
        auto *d = new OBSDock(id, &main);
        d->setObjectName(id);
        d->setWidget(new QWidget);
        main.addDockWidget(Qt::BottomDockWidgetArea, d);
        auto *action = d->toggleViewAction();
        menu.addAction(action);
        QObject::connect(action, &QAction::enabledChanged, action, [action] {
            QSignalBlocker block(action);
            action->setEnabled(true); // OBS setupDockAction
        });
        QObject::disconnect(action, &QAction::triggered, nullptr, nullptr);
        QObject::connect(action, &QAction::triggered, d, [d](bool checked) {
            QSignalBlocker block(d);
            d->setVisible(checked);
        });
        return d;
    };
    QList<QPointer<OBSDock>> docks;
    for (const auto &id : ids)
        docks << add(id);
    auto *external = add("framerelay-monitor");
    external->hide();
    main.addDockWidget(Qt::LeftDockWidgetArea, docks[0]);
    main.splitDockWidget(docks[0], docks[1], Qt::Vertical);
    main.tabifyDockWidget(docks[2], docks[3]);
    docks[4]->setFloating(true);
    docks[4]->setGeometry(80, 150, 400, 230);
    docks[4]->hide();
    main.show();
    flush();
    // OBS connects its feature reset before the plugin registers.
    QObject::connect(&lock, &QAction::toggled, &main, [&](bool locked) {
        for (auto d : std::as_const(docks)) {
            if (d)
                d->setFeatures(locked ? QDockWidget::NoDockWidgetFeatures :
                    QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetMovable);
        }
    });
    Docks c(&main, &lock, &reset, &trigger, path);
    const auto original = main.saveState();
    auto *identity = docks[0]->widget();
    auto *action = docks[0]->toggleViewAction();
    CHECK(!c.open({"scenesDock", "scenesDock"}));
    CHECK(!c.open({"framerelay-monitor"}));
    auto *dup = add("scenesDock");
    CHECK(!c.open({"scenesDock"}));
    delete dup;
    flush();
    CHECK(main.restoreState(original));
    flush();
    lock.setChecked(true);
    CHECK(!trigger.isEnabled() && !c.open(ids));
    lock.setChecked(false);
    const auto floating = docks[4]->geometry();
    const int previewWidth = preview->width();
    for (int i = 0; i < 100; ++i) {
        CHECK(c.open(ids));
        flush();
        auto *host = c.window();
        CHECK(host && !host->parentWidget() && !reset.isEnabled());
        CHECK(preview == main.centralWidget() && preview->width() > previewWidth);
        CHECK(docks[0]->toggleViewAction() == action && identity == docks[0]->widget());
        CHECK(host->findChildren<QDockWidget *>().size() == 6);
        for (auto d : docks)
            CHECK(!d->isHidden() && !d->isFloating() && d->parentWidget() == host);
        if (!i) {
            host->tabifyDockWidget(docks[0], docks[1]);
            action->trigger();
            CHECK(docks[0]->isHidden());
            action->trigger();
            CHECK(!docks[0]->isHidden());
            lock.setChecked(true);
            CHECK(docks[0]->features() == QDockWidget::NoDockWidgetFeatures);
            CHECK(trigger.isEnabled());
            lock.setChecked(false);
            CHECK(docks[0]->features() == QDockWidget::DockWidgetMovable);
        } else {
            CHECK(host->tabifiedDockWidgets(docks[0]).contains(docks[1]));
        }
        if (i % 2)
            trigger.trigger();
        else
            CHECK(host->close());
        CHECK(!c.window() && reset.isEnabled());
        CHECK(host->findChildren<QDockWidget *>().isEmpty());
        flush();
        CHECK(main.tabifiedDockWidgets(docks[2]).contains(docks[3]));
        CHECK(main.dockWidgetArea(docks[0]) == Qt::LeftDockWidgetArea);
        CHECK(docks[4]->isHidden() && docks[4]->isFloating() && docks[4]->geometry() == floating);
        for (auto d : docks)
            CHECK(d && d->parentWidget() == &main);
        CHECK(preview->width() == previewWidth);
    }
    // Emulate a synchronous cancellation after removal but before attaching.
    auto cancel = QObject::connect(docks[0], &QDockWidget::visibilityChanged,
                                  &c, [&](bool on) { if (!on) c.restore(); });
    CHECK(!c.open(ids));
    QObject::disconnect(cancel);
    CHECK(!c.window() && reset.isEnabled() && docks[0]->parentWidget() == &main);
    CHECK(c.open(ids));
    delete c.window();
    CHECK(!c.window() && docks[0] && docks[0]->parentWidget() == &main);
    flush();
    const auto prior = main.saveState();
    CHECK(c.open(ids));
    CHECK(!main.close());
    CHECK(!c.window() && main.saved == prior);
    CHECK(c.open(ids));
    QEvent quit(QEvent::Quit);
    QCoreApplication::sendEvent(&app, &quit);
    CHECK(!c.window());
    external->show();
    flush();
    const auto oldHeight = external->height();
    CHECK(c.open(ids));
    flush();
    CHECK(external->parentWidget() == &main && !external->isHidden());
    c.restore();
    flush();
    CHECK(!external->isHidden() && qAbs(external->height() - oldHeight) <= 1);
    external->hide();
    CHECK(c.open({"scenesDock", "sourcesDock"}));
    external->show();
    auto *late = add("late");
    late->show();
    c.restore();
    CHECK(!external->isHidden() && !late->isHidden());
    CHECK(c.open(ids));
    delete docks[1].data();
    auto *replacement = add("sourcesDock");
    flush();
    CHECK(!c.window() && !docks[1] && replacement->parentWidget() == &main);
    CHECK(docks[0]->parentWidget() == &main && reset.isEnabled());
    QTimer::singleShot(0, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        CHECK(dialog);
        auto *list = dialog->findChild<QListWidget *>();
        CHECK(list && list->count() == 8);
        dialog->accept();
    });
    trigger.trigger();
    CHECK(c.window());
    c.restore();
    flush();
    qInfo("PASS: layout validation, screen fallback, 100 round trips, tab layout, identity,"
          " actions, lock, shutdown, cancellation, removal/replacement, selection");
}
#include "test.moc"
