#include "docks.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QStyleOptionButton>
#include <QTemporaryDir>
#include <QTabBar>
#include <QTimer>
#include <algorithm>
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

static void clickAt(QWidget *w, QPoint pos)
{
    const QPointF local(pos), global(w->mapToGlobal(pos));
    QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(w, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(w, &release);
}
static void pressSpace(QWidget *w)
{
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ");
    QCoreApplication::sendEvent(w, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, " ");
    QCoreApplication::sendEvent(w, &release);
}
static QPushButton *button(QDialog *dialog, const QString &prefix)
{
    for (auto *b : dialog->findChildren<QPushButton *>())
        if (b->text().startsWith(prefix))
            return b;
    qFatal("missing button: %s", qPrintable(prefix));
}
static void checkCount(QDialog *dialog, int count)
{
    auto *open = button(dialog, "열기");
    CHECK(open->text() == QString("열기 (%1개)").arg(count));
    CHECK(open->isEnabled() == (count > 0));
}
// Runs act on the shown dialog, which must close it, and returns the selection.
template <typename Act>
static QStringList choose(const QList<Choice> &choices, const QStringList &previous, Act act)
{
    bool ran = false;
    QTimer::singleShot(0, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        CHECK(dialog);
        qApp->processEvents();
        const auto rows = dialog->findChildren<QCheckBox *>();
        CHECK(rows.size() == choices.size());
        act(dialog, rows);
        ran = true;
    });
    const auto result = selectDocks(nullptr, choices, previous);
    CHECK(ran);
    return result;
}

void testSelector()
{
    using Rows = QList<QCheckBox *>;
    const QString longTitle = QString("아주 긴 독 이름 ").repeated(30) + QString(300, 'W');
    const QList<Choice> choices{
        {"a", "Audio & <b>Video</b>", "", true},
        {"b", "B", "", false},
        {"c", "C", "", true},
        {"d", "D", "<i>이유</i> & 설명", true},
        {"a", "Duplicate", "", true},
        {"e", longTitle, "", false},
    };

    // Defaults, hit area, keyboard and disabled rows.
    auto ids = choose(choices, {}, [&](QDialog *dialog, const Rows &rows) {
        CHECK(rows[0]->isChecked() && !rows[1]->isChecked() && rows[2]->isChecked());
        CHECK(!rows[3]->isChecked() && !rows[4]->isChecked() && !rows[5]->isChecked());
        checkCount(dialog, 2);
        CHECK(rows[0]->text() == "Audio && <b>Video</b>" && rows[0]->shortcut().isEmpty());
        CHECK(rows[3]->text().contains("<i>이유</i> && 설명"));

        auto *scroll = dialog->findChild<QScrollArea *>();
        CHECK(scroll && scroll->widget()->width() <= scroll->viewport()->width());
        for (int i = 0; i < rows.size(); ++i) {
            CHECK(rows[i]->width() >= scroll->viewport()->width() - 20);
            CHECK(!i || rows[i]->y() >= rows[i-1]->geometry().bottom());
        }
        CHECK(rows[5]->height() > 3 * rows[1]->height());

        auto *row = rows[1];
        QStyleOptionButton option;
        option.initFrom(row);
        option.text = row->text();
        const auto part = [&](QStyle::SubElement element) {
            return row->style()->subElementRect(element, &option, row);
        };
        const int middle = row->height() / 2;
        bool checked = row->isChecked();
        for (const QPoint pos : {part(QStyle::SE_CheckBoxIndicator).center(),
                                 QPoint(part(QStyle::SE_CheckBoxContents).left() + 3, middle),
                                 QPoint(row->width() - 1, middle), QPoint(row->width() - 1, 0),
                                 QPoint(0, row->height() - 1)}) {
            CHECK(dialog->childAt(row->mapTo(dialog, pos)) == row);
            clickAt(row, pos);
            checked = !checked;
            CHECK(row->isChecked() == checked);
            checkCount(dialog, checked ? 3 : 2);
        }
        CHECK(checked);
        CHECK(row->focusPolicy() == Qt::StrongFocus);
        pressSpace(row);
        CHECK(!row->isChecked());
        pressSpace(row);
        CHECK(row->isChecked());

        for (auto *disabled : {rows[3], rows[4]}) {
            CHECK(!disabled->isEnabled());
            clickAt(disabled, disabled->rect().center());
            pressSpace(disabled);
            CHECK(!disabled->isChecked());
        }
        checkCount(dialog, 3);
        button(dialog, "열기")->click();
    });
    CHECK(ids == QStringList({"a", "b", "c"}));

    // Bulk buttons skip disabled rows; an empty selection cannot be opened.
    ids = choose(choices, {}, [](QDialog *dialog, const Rows &rows) {
        button(dialog, "모두 해제")->click();
        checkCount(dialog, 0);
        button(dialog, "열기")->click();
        CHECK(dialog->isVisible());
        button(dialog, "모두 선택")->click();
        checkCount(dialog, 4);
        CHECK(!rows[3]->isChecked() && !rows[4]->isChecked());
        button(dialog, "열기")->click();
    });
    CHECK(ids == QStringList({"a", "b", "c", "e"}));

    // The previous selection wins over the defaults; results keep the row order.
    ids = choose(choices, {"c", "gone", "d", "b"}, [](QDialog *dialog, const Rows &rows) {
        CHECK(!rows[0]->isChecked() && rows[1]->isChecked() && rows[2]->isChecked());
        checkCount(dialog, 2);
        dialog->accept();
    });
    CHECK(ids == QStringList({"b", "c"}));
    ids = choose(choices, {"gone", "d"}, [](QDialog *dialog, const Rows &) { dialog->accept(); });
    CHECK(ids == QStringList({"a", "c"}));

    ids = choose(choices, {}, [](QDialog *dialog, const Rows &) {
        checkCount(dialog, 2);
        button(dialog, "취소")->click();
    });
    CHECK(ids.isEmpty());
    ids = choose({{"x", "X", "사용 불가", true}}, {"x"}, [](QDialog *dialog, const Rows &) {
        checkCount(dialog, 0);
        dialog->accept();
    });
    CHECK(ids.isEmpty());
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString path = tmp.filePath("config/layout.json");
    testLayout(path);
    testSelector();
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
            auto *bar = host->findChild<QTabBar *>(Qt::FindDirectChildrenOnly);
            CHECK(bar && bar->count() == 2 && !bar->isMovable());
            const int other = 1 - bar->currentIndex();
            clickAt(bar, bar->tabRect(other).center());
            CHECK(bar->currentIndex() == other);
            CHECK(trigger.isEnabled());
            lock.setChecked(false);
            CHECK(docks[0]->features() == QDockWidget::DockWidgetMovable);
            CHECK(bar->isMovable());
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
    // Growing the editable preview must not discard the original tabs or splits.
    for (bool quit : {false, true}) {
        main.resizeDocks({docks[0]}, {227}, Qt::Horizontal);
        main.resizeDocks({docks[2]}, {191}, Qt::Vertical);
        auto *active = docks[quit ? 3 : 2].data();
        active->raise();
        flush();
        const auto width = docks[0]->width(), height = active->height();
        CHECK(!active->visibleRegion().isEmpty());
        CHECK(c.open(ids));
        flush();
        main.resize(1480, 960);
        flush();
        if (quit)
            c.prepareShutdown();
        else
            c.restore();
        flush();
        CHECK(main.size() == QSize(1480, 960));
        CHECK(main.tabifiedDockWidgets(docks[2]).contains(docks[3]));
        CHECK(!active->visibleRegion().isEmpty());
        CHECK(qAbs(docks[0]->width() - width) <= 1 && qAbs(active->height() - height) <= 1);
        main.resize(1200, 800);
        flush();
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
        CHECK(dialog->findChildren<QCheckBox *>().size() == 8);
        dialog->accept();
    });
    trigger.trigger();
    CHECK(c.window());
    c.restore();
    flush();
    // Match the monitor's public Qt structure without a FrameRelay dependency.
    const QString monitor = "framerelay-monitor";
    const auto populate = [](QWidget *content) {
        auto *source = new QComboBox(content);
        source->setAccessibleName("FrameRelay source");
        new QPushButton(content);
        new QScrollArea(content);
        (new QTimer(content))->setInterval(1000);
        return source;
    };
    auto *source = populate(external->widget());
    source->setAccessibleName("Other source");
    CHECK(!c.open({monitor}));
    source->setAccessibleName("FrameRelay source");
    auto *youtube = add("youtubeLiveControlPanel");
    const auto choices = c.choices();
    CHECK(choices[6].id == monitor && choices[6].reason.isEmpty());
    CHECK(std::any_of(choices.begin(), choices.end(), [&](const auto &choice) {
        return choice.id == youtube->objectName() && choice.reason.contains("브라우저");
    }));
    CHECK(!c.open({youtube->objectName()}));
    auto *duplicate = add(monitor);
    CHECK(!c.open({monitor}));
    delete duplicate;
    const auto seven = ids + QStringList{monitor};
    CHECK(c.open(seven));
    CHECK(external->parentWidget() == c.window() && youtube->parentWidget() == &main);
    c.restore();
    flush();
    CHECK(!external->isHidden() && external->parentWidget() == &main && loadLayout(path).ids == seven);

    // Re-registration during a modal selection must not borrow a new object.
    bool warned = false;
    QTimer::singleShot(0, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        CHECK(dialog);
        checkCount(dialog, 7);
        delete external;
        external = add(monitor);
        populate(external->widget());
        QTimer::singleShot(0, [&] {
            auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            CHECK(warning);
            warned = true;
            warning->accept();
        });
        button(dialog, "열기")->click();
    });
    trigger.trigger();
    CHECK(warned && !c.window() && external->parentWidget() == &main);
    CHECK(c.open(seven));
    delete external;
    flush();
    CHECK(!c.window() && reset.isEnabled() && !c.open({monitor}));
    // A non-directory path must not lose docks or silently claim a successful save.
    {
        QAction group, clear;
        Docks bad(&main, &lock, &reset, &group, path + "/invalid", &clear);
        CHECK(bad.open({"scenesDock"}));
        flush();
        auto *warning = main.findChild<QMessageBox *>();
        CHECK(warning && warning->isVisible() && !warning->isModal());
        bad.ungroup();
        CHECK(!bad.window() && docks[0]->parentWidget() == &main);
    }
    qInfo("PASS: layout validation, screen fallback, 100 round trips, tab layout, identity,"
          " actions, lock, shutdown, cancellation, removal/replacement, selection");
}
#include "test.moc"
