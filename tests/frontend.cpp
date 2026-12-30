// The real module entry points, with a minimal test double for the OBS C API.
// No OBS process, settings, plug-ins or capture devices are involved.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QDockWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstdlib>
#include <cstring>
#include <future>
#include "status.hpp"

#define CHECK(x) do { if (!(x)) qFatal("line %d: %s", __LINE__, #x); } while (0)
class OBSDock final : public QDockWidget {
    Q_OBJECT
public:
    using QDockWidget::QDockWidget;
};
static QMainWindow *window;
static QPointer<QAction> tools, disband;
static obs_frontend_event_cb callback;
static obs_frontend_save_cb saving;
static QByteArray directory;
static const char *version = "33.1.0";

const char *obs_get_version_string() { return version; }
void blog(int, const char *, ...) {}
void bfree(void *ptr) { std::free(ptr); }
char *obs_module_get_config_path(obs_module_t *, const char *name)
{
    return strdup((directory + "/" + name).constData());
}
void obs_frontend_add_event_callback(obs_frontend_event_cb cb, void *) { callback = cb; }
void obs_frontend_remove_event_callback(obs_frontend_event_cb cb, void *)
{
    CHECK(cb == callback);
    callback = nullptr;
}
void obs_frontend_add_save_callback(obs_frontend_save_cb cb, void *) { saving = cb; }
void obs_frontend_remove_save_callback(obs_frontend_save_cb cb, void *)
{
    CHECK(cb == saving);
    saving = nullptr;
}
void *obs_frontend_get_main_window() { return window; }
void *obs_frontend_add_tools_menu_qaction(const char *name)
{
    // Registration order is part of the contract: group first, then release.
    CHECK(!disband);
    auto *added = new QAction(QString::fromUtf8(name), window);
    if (!tools) {
        tools = added;
    } else {
        CHECK(added->text() == QString::fromUtf8("독 모으기 해제"));
        disband = added;
    }
    return added;
}

static bool flags[5]{};
bool obs_frontend_streaming_active() { return flags[0]; }
bool obs_frontend_recording_active() { return flags[1]; }
bool obs_frontend_recording_paused() { return flags[2]; }
bool obs_frontend_replay_buffer_active() { return flags[3]; }
bool obs_frontend_virtualcam_active() { return flags[4]; }

static odg::State status()
{
    using namespace std::chrono_literals;
    auto result = std::async(std::launch::async, [] { return odg::query(getpid()); });
    while (result.wait_for(1ms) != std::future_status::ready)
        QCoreApplication::processEvents();
    return result.get();
}

// Cross-process restart tests. Each session is this executable run again with
// a shared temporary config directory, so nothing survives except layout.json.
static const QStringList grouped{"scenesDock", "sourcesDock", "mixerDock"};
static const QRect groupRect(60, 90, 640, 480);

static QByteArray readLayout()
{
    QFile file(directory + "/layout.json");
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
static void writeLayout(const QByteArray &bytes)
{
    QFile file(directory + "/layout.json");
    CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
}
static QJsonObject layoutJson() { return QJsonDocument::fromJson(readLayout()).object(); }
static bool reopenSaved() { return layoutJson().value("reopen").toBool(false); }

static void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(1);
    } while (timer.elapsed() < ms);
}
// The only visible group window. A second one is always a failure.
static QMainWindow *group()
{
    QMainWindow *found = nullptr;
    for (auto *widget : QApplication::topLevelWidgets()) {
        auto *host = qobject_cast<QMainWindow *>(widget);
        if (host && host != window && host->isVisible()) {
            CHECK(!found);
            found = host;
        }
    }
    return found;
}

class RestartMain final : public QMainWindow {
public:
    bool saved = false, cancelClose = false;
    explicit RestartMain(bool missing)
    {
        resize(700, 600);
        setCentralWidget(new QWidget);
        add("scenesDock", "Scenes", Qt::LeftDockWidgetArea);
        if (!missing)
            add("sourcesDock", "Sources", Qt::LeftDockWidgetArea);
        add("mixerDock", "Mixer", Qt::BottomDockWidgetArea);
        add("controlsDock", "Controls", Qt::BottomDockWidgetArea);
        tabifyDockWidget(dock("mixerDock"), dock("controlsDock"));
    }
    OBSDock *dock(const QString &id) const
    {
        for (auto *item : docks)
            if (item->objectName() == id)
                return item;
        qFatal("missing test dock: %s", qPrintable(id));
    }
    bool home() const
    {
        for (auto *item : docks) {
            const bool left = item->objectName() == "scenesDock" || item->objectName() == "sourcesDock";
            if (item->parentWidget() != this || item->isFloating() ||
                dockWidgetArea(item) != (left ? Qt::LeftDockWidgetArea : Qt::BottomDockWidgetArea))
                return false;
        }
        return tabifiedDockWidgets(dock("mixerDock")).contains(dock("controlsDock"));
    }
    QList<OBSDock *> docks;

protected:
    void closeEvent(QCloseEvent *event) override
    {
        CHECK(home() && !group()); // OBS saves its own dock state here
        if (cancelClose) { event->ignore(); return; }
        saved = true;
        event->accept();
    }

private:
    void add(const QString &id, const QString &title, Qt::DockWidgetArea area)
    {
        auto *item = new OBSDock(title, this);
        item->setObjectName(id);
        item->setWidget(new QWidget);
        addDockWidget(area, item);
        docks << item;
    }
};

// Records whether a dock was ever moved out of the main window.
class MoveWatch final : public QObject {
public:
    bool moved = false;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ParentAboutToChange || event->type() == QEvent::ParentChange)
            moved = true;
        return false;
    }
};

static void checkGroup(const RestartMain &main, const QString &variant)
{
    auto *host = group();
    CHECK(host && host->geometry() == groupRect);
    QStringList ids = grouped;
    if (variant == "missing")
        ids.removeAll("sourcesDock");
    CHECK(host->findChildren<QDockWidget *>().size() == ids.size());
    for (const auto &id : ids) {
        const auto *dock = main.dock(id);
        CHECK(dock->parentWidget() == host);
        CHECK(dock->isHidden() == (variant == "hidden" && id == "mixerDock"));
        if (variant == "locked")
            CHECK(dock->features() == QDockWidget::NoDockWidgetFeatures);
    }
    CHECK(main.dock("controlsDock")->parentWidget() == &main);
    const auto tabs = host->tabifiedDockWidgets(main.dock("scenesDock"));
    if (variant == "missing") {
        CHECK(tabs.isEmpty());
        return;
    }
    CHECK(tabs.size() == 1 && tabs.first() == main.dock("sourcesDock"));
    CHECK(host->dockWidgetArea(main.dock("scenesDock")) == Qt::LeftDockWidgetArea);
    CHECK(host->dockWidgetArea(main.dock("mixerDock")) == Qt::RightDockWidgetArea);
}

// Longer than any reasonable autosave delay, for checks that nothing changes.
static constexpr int settle = 600;

static void waitForAutosave(QMainWindow *host)
{
    const auto current = [host] {
        const QJsonObject json = layoutJson();
        const QRect rect = host->geometry();
        return json.value("rect").toArray() ==
                   QJsonArray{rect.x(), rect.y(), rect.width(), rect.height()} &&
               QByteArray::fromBase64(json.value("state").toString().toLatin1()) == host->saveState(1);
    };
    QElapsedTimer timer;
    timer.start();
    while (!current() && timer.elapsed() < 3000)
        pump(5);
    CHECK(current() && reopenSaved());
}

// The first Tools action, through the dock dialog. With reuse, the dialog must
// already offer the previous selection.
static void openManually(bool reuse)
{
    CHECK(tools && tools->isEnabled() && !group());
    QTimer::singleShot(0, [reuse] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        CHECK(dialog);
        for (auto *row : dialog->findChildren<QCheckBox *>()) {
            const bool wanted = row->text() != "Controls";
            if (reuse)
                CHECK(row->isChecked() == wanted);
            row->setChecked(wanted);
        }
        dialog->accept();
    });
    tools->trigger();
    CHECK(group() && reopenSaved()); // persisted before control returns to OBS
    CHECK(disband && disband->isEnabled());
}

static void checkSameLayout(const QJsonObject &expected)
{
    const QJsonObject json = layoutJson();
    for (const char *key : {"version", "ids", "checksum", "state", "rect"})
        CHECK(json.value(QLatin1String(key)) == expected.value(QLatin1String(key)));
}

// start:   choose (pick docks in the dialog), again (manual, reusing the saved
//          layout), open (automatic at startup), closed
// variant: plain, hidden (Mixer hidden in the group), locked,
//          missing (no Sources dock), invalid (unusable file)
// finish:  steps joined by '+'. The last one ends the session: close, quit,
//          exit (frontend events only), unload or crash. Before it: menu (first
//          Tools action), window (red button), clear (second Tools action),
//          cancel (cancelled quit), again (manual reopening)
static int runSession(const QString &start, const QString &variant, const QString &sequence)
{
    QStringList steps = sequence.split('+');
    const QString finish = steps.takeLast();
    CHECK(QStringList({"close", "quit", "exit", "unload", "crash"}).contains(finish));
    const QJsonObject initial = layoutJson();
    bool expected = reopenSaved();
    version = "33.1.0-beta1";
    QApplication::setQuitOnLastWindowClosed(false);
    RestartMain main(variant == "missing");
    window = &main;
    QMenu menu(&main);
    menu.setObjectName("menuDocks");
    for (auto *item : main.docks)
        menu.addAction(item->toggleViewAction());
    QAction lock(&main), reset(&main);
    lock.setObjectName("lockDocks");
    lock.setCheckable(true);
    lock.setChecked(variant == "locked");
    reset.setObjectName("resetDocks");
    main.show();
    pump(20);
    CHECK(main.home());
    MoveWatch watch;
    main.dock("scenesDock")->installEventFilter(&watch);

    CHECK(obs_module_load() && callback && saving);
    pump(20);
    CHECK(!group() && !watch.moved); // nothing moves before FINISHED_LOADING
    callback(OBS_FRONTEND_EVENT_FINISHED_LOADING, nullptr);
    if (start == "open") {
        QElapsedTimer timer;
        timer.start();
        while (!group() && timer.elapsed() < 3000)
            pump(1);
        CHECK(group() && watch.moved && !QApplication::activeModalWidget());
    } else {
        pump(200);
        CHECK(!group() && !watch.moved && main.home() && !QApplication::activeModalWidget());
    }
    // A lock blocks manual grouping, but never the way back to the main window.
    CHECK(tools && disband && tools->isEnabled() == (group() || variant != "locked"));

    if (start == "choose") {
        openManually(false);
        expected = true;
        auto *host = group();
        const QByteArray opened = readLayout();
        host->tabifyDockWidget(main.dock("scenesDock"), main.dock("sourcesDock"));
        host->addDockWidget(Qt::RightDockWidgetArea, main.dock("mixerDock"));
        if (variant == "hidden")
            main.dock("mixerDock")->hide();
        for (int i = 10; i >= 0; --i)
            host->setGeometry(groupRect.translated(i, i));
        CHECK(readLayout() == opened); // a burst of changes is not written one by one
        waitForAutosave(host);
    } else if (start == "again") {
        openManually(true);
        expected = true;
    }

    // Repeated loading events and ordinary project saves change nothing.
    const QPointer<QMainWindow> host = group();
    callback(OBS_FRONTEND_EVENT_FINISHED_LOADING, nullptr);
    saving(nullptr, true, nullptr);
    pump(30);
    CHECK(host == group());
    if (start == "closed") {
        CHECK(!host && main.home());
    } else {
        checkGroup(main, variant);
        CHECK(reopenSaved() && disband->isEnabled());
    }
    if (variant == "missing" && start != "closed") {
        const auto *message = main.findChild<QMessageBox *>();
        CHECK(message && message->isVisible() && message->text().contains("소스"));
        pump(settle); // no autosave may replace the full layout with the subset
        checkGroup(main, variant);
        checkSameLayout(initial);
    }

    for (const auto &step : std::as_const(steps)) {
        if (step == "menu" || step == "window") {
            const QPointer<QMainWindow> open = group();
            CHECK(open);
            if (step == "menu")
                tools->trigger();
            else
                CHECK(open->close());
            CHECK(!group() && main.home() && reopenSaved());
            // Startup grouping happens once, even though the flag is still set.
            callback(OBS_FRONTEND_EVENT_FINISHED_LOADING, nullptr);
            pump(settle);
            CHECK(!group() && main.home());
        } else if (step == "clear") {
            // Leave an autosave pending: it must not set the flag again.
            if (auto *open = group(); open && variant != "missing") {
                open->setGeometry(groupRect.translated(5, 5));
                open->setGeometry(groupRect);
            }
            CHECK(disband->isEnabled());
            disband->trigger();
            expected = false;
            CHECK(!group() && main.home() && !reopenSaved());
            pump(settle);
            CHECK(!group() && main.home());
        } else if (step == "cancel") {
            QCloseEvent cancelled;
            main.cancelClose = true;
            QCoreApplication::sendEvent(&main, &cancelled);
            CHECK(!cancelled.isAccepted() && main.home() && !group() && reopenSaved());
            main.cancelClose = false;
            QKeyEvent input(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier);
            QCoreApplication::sendEvent(&main, &input);
            pump(30);
        } else if (step == "again") {
            openManually(true);
            expected = true;
            pump(30);
            checkGroup(main, variant);
        } else {
            qFatal("unknown test step: %s", qPrintable(step));
        }
        CHECK(reopenSaved() == expected);
        CHECK(layoutJson().value("ids").toArray() == QJsonArray::fromStringList(grouped));
        CHECK(lock.isChecked() == (variant == "locked"));
    }

    if (finish == "crash")
        std::_Exit(0);
    if (finish == "quit") {
        QEvent quit(QEvent::Quit);
        QCoreApplication::sendEvent(qApp, &quit);
        CHECK(main.saved);
    } else if (finish != "exit" && finish != "unload") {
        CHECK(main.close() && main.saved);
    }
    if (finish != "unload") {
        callback(OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN, nullptr);
        CHECK(!group() && main.home());
        callback(OBS_FRONTEND_EVENT_EXIT, nullptr);
        saving = nullptr;
        callback = nullptr;
    }
    obs_module_unload();
    CHECK(!group() && main.home() && !tools && !disband && !callback && !saving && reset.isEnabled());
    CHECK(lock.isChecked() == (variant == "locked"));
    if (variant != "invalid") {
        CHECK(reopenSaved() == expected);
        CHECK(layoutJson().value("ids").toArray() == QJsonArray::fromStringList(grouped));
    }
    if (variant == "missing")
        checkSameLayout(initial);
    return 0;
}

static void spawn(const char *start, const char *variant, const char *finish)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(QCoreApplication::applicationFilePath(),
                  {"--odg-child", QString::fromUtf8(directory), start, variant, finish,
                   "-platform", "offscreen"});
    const bool finished = process.waitForFinished(15000);
    if (!finished) {
        process.kill();
        process.waitForFinished(1000);
    }
    if (!finished || process.exitStatus() != QProcess::NormalExit || process.exitCode())
        qFatal("restart session failed: %s/%s/%s", start, variant, finish);
}

static void testRestart()
{
    QTemporaryDir temp;
    CHECK(temp.isValid());
    directory = temp.path().toUtf8();

    // Every clean way out keeps the group for the next startup.
    spawn("choose", "plain", "close");
    spawn("open", "plain", "quit");
    spawn("open", "plain", "exit");
    const QByteArray armed = readLayout();
    // The copied configuration alone must suffice on a different machine.
    QTemporaryDir copied;
    CHECK(copied.isValid());
    const QString destination = copied.filePath("obs-studio/plugin_config/OBSDockWindow");
    CHECK(QDir().mkpath(destination));
    CHECK(QFile::copy(QString::fromUtf8(directory) + "/layout.json", destination + "/layout.json"));
    directory = destination.toUtf8();
    spawn("open", "plain", "close");
    const QJsonObject json = layoutJson();
    CHECK(json.value("reopen").isBool() && json.value("reopen").toBool());

    // So do a crash, an unload, a temporary return and a cancelled quit.
    for (const char *finish : {"crash", "unload", "menu+close", "window+quit", "cancel+close",
                               "menu+crash", "window+unload", "menu+again+exit"}) {
        writeLayout(armed);
        spawn("open", "plain", finish);
        spawn("open", "plain", "close");
    }

    // Only the second Tools action stops it, with the window open or closed.
    // The layout stays, and grouping manually once more turns it back on.
    for (const char *finish : {"clear+close", "clear+crash", "menu+clear+quit",
                               "window+clear+unload", "cancel+clear+exit"}) {
        writeLayout(armed);
        spawn("open", "plain", finish);
        spawn("closed", "plain", "close");
        spawn("again", "plain", "crash");
        spawn("open", "plain", "close");
    }
    writeLayout(armed);
    spawn("open", "plain", "clear+again+close");
    spawn("open", "plain", "close");

    // The startup grouping respects a lock without removing it.
    writeLayout(armed);
    spawn("open", "locked", "close");
    spawn("open", "locked", "menu+close");
    for (const char *finish : {"clear+close", "menu+clear+close"}) {
        writeLayout(armed);
        spawn("open", "locked", finish);
        spawn("closed", "locked", "close");
        spawn("again", "plain", "close");
    }

    // A missing dock is skipped, but returns to its place once it is back.
    for (const char *finish : {"close", "crash", "unload", "menu+close", "window+close"}) {
        writeLayout(armed);
        spawn("open", "missing", finish);
        spawn("open", "plain", "close");
    }
    writeLayout(armed);
    spawn("open", "missing", "clear+close");
    spawn("closed", "missing", "close");
    spawn("again", "plain", "close");

    // First use, saved by autosave alone. Hidden docks stay hidden, whether
    // the window comes back automatically or manually.
    for (const char *variant : {"plain", "hidden"}) {
        CHECK(QFile::remove(QString::fromUtf8(directory) + "/layout.json"));
        spawn("choose", variant, "crash");
        spawn("open", variant, "clear+close");
        spawn("closed", variant, "close");
        spawn("again", variant, "menu+again+close");
        spawn("open", variant, "close");
    }

    QJsonObject changed = json;
    changed["restoring"] = true; // interrupted inside startup, before the first event loop
    writeLayout(QJsonDocument(changed).toJson());
    spawn("closed", "plain", "close");
    CHECK(reopenSaved() && !layoutJson().value("restoring").toBool());
    spawn("open", "plain", "close");
    changed = json;
    changed.remove("reopen"); // written by an earlier build
    writeLayout(QJsonDocument(changed).toJson());
    spawn("closed", "plain", "close");
    changed = json;
    changed["reopen"] = "true";
    writeLayout(QJsonDocument(changed).toJson());
    spawn("closed", "invalid", "close");
    changed = json;
    changed["checksum"] = "bad";
    writeLayout(QJsonDocument(changed).toJson());
    spawn("closed", "invalid", "close");
    writeLayout("broken");
    spawn("closed", "invalid", "close");

    qInfo("PASS: restart persistence, autosave, release, crash, lock, missing dock, invalid data");
}

int main(int argc, char **argv)
{
    // Qt consumes its own session arguments. A child must never run the parent suite.
    const bool child = argc > 1 && std::strcmp(argv[1], "--odg-child") == 0;
    QApplication app(argc, argv);
    const auto args = app.arguments(); // Qt has removed -platform
    if (child) {
        CHECK(args.size() == 6 && args[1] == "--odg-child");
        directory = args[2].toUtf8();
        return runSession(args[3], args[4], args[5]);
    }
    QTemporaryDir temp;
    CHECK(temp.isValid());
    directory = temp.path().toUtf8();
    QMainWindow main;
    window = &main;
    main.setCentralWidget(new QWidget);
    QMenu menu(&main);
    menu.setObjectName("menuDocks");
    QAction lock(&main), reset(&main);
    lock.setObjectName("lockDocks");
    lock.setCheckable(true);
    reset.setObjectName("resetDocks");
    OBSDock dock("Scenes", &main);
    dock.setObjectName("scenesDock");
    dock.setWidget(new QWidget);
    main.addDockWidget(Qt::LeftDockWidgetArea, &dock);
    menu.addAction(dock.toggleViewAction());
    main.show();
    CHECK(!obs_module_load() && !callback);
    version = "33.1.0-beta1";
    for (int mode = 0; mode < 3; ++mode) {
        const bool shutdown = mode == 2;
        CHECK(obs_module_load() && callback && !tools && !disband);
        callback(OBS_FRONTEND_EVENT_FINISHED_LOADING, nullptr);
        CHECK(tools && disband && tools->isEnabled());
        CHECK(status() == odg::State::idle);
        if (mode == 0) {
            for (bool &flag : flags) {
                flag = true;
                CHECK(status() == odg::State::busy);
                flag = false;
            }
            callback(OBS_FRONTEND_EVENT_RECORDING_STARTING, nullptr);
            callback(OBS_FRONTEND_EVENT_STREAMING_STOPPING, nullptr);
            callback(OBS_FRONTEND_EVENT_RECORDING_STOPPED, nullptr);
            CHECK(status() == odg::State::busy);
            callback(OBS_FRONTEND_EVENT_STREAMING_STOPPED, nullptr);
            callback(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING, nullptr);
            CHECK(status() == odg::State::busy);
            callback(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED, nullptr);
            CHECK(status() == odg::State::idle);
            CHECK(odg::query(getpid()) == odg::State::unknown); // GUI not pumping
            CHECK(status() == odg::State::idle);
        }
        QPointer<QWidget> firstHost;
        if (mode == 0) {
            CHECK(dock.parentWidget() == &main);
            QTimer::singleShot(0, [] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                CHECK(dialog);
                dialog->accept();
            });
            tools->trigger();
            firstHost = dock.parentWidget();
            CHECK(firstHost && firstHost != &main && reopenSaved());
            tools->trigger(); // close without draining the deferred delete queue
            CHECK(firstHost && dock.parentWidget() == &main);
        } else {
            // Mode 0 left the flag set, so later loads group without the dialog.
            QElapsedTimer timer;
            timer.start();
            while (dock.parentWidget() == &main && timer.elapsed() < 3000)
                pump(1);
        }
        CHECK(reopenSaved() && disband->isEnabled());
        if (mode) CHECK(dock.parentWidget() != &main && !reset.isEnabled());
        QPointer<QWidget> oldHost = mode ? dock.parentWidget() : nullptr;
        CHECK(saving);
        saving(nullptr, true, nullptr);
        if (mode) CHECK(oldHost == dock.parentWidget());
        if (shutdown) {
            callback(OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN, nullptr);
            callback(OBS_FRONTEND_EVENT_EXIT, nullptr);
            saving = nullptr;
            callback = nullptr; // OBS releases the frontend API after EXIT
        }
        obs_module_unload();
        CHECK(status() == odg::State::unknown);
        CHECK(!firstHost && !oldHost && !saving);
        CHECK(!tools && !disband && !callback && reset.isEnabled() && dock.parentWidget() == &main);
        CHECK(QFile::exists(temp.filePath("layout.json")) && reopenSaved());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    qInfo("PASS: module gating, tools action, selection, unload and frontend shutdown");
    testRestart();
}
#include "frontend.moc"
