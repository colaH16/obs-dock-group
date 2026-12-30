// The real module entry points, with a minimal test double for the OBS C API.
// No OBS process, settings, plug-ins or capture devices are involved.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPointer>
#include <QTemporaryDir>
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
static QPointer<QAction> tools;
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
    CHECK(!tools);
    tools = new QAction(QString::fromUtf8(name), window);
    return tools.data();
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

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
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
        CHECK(obs_module_load() && callback && !tools);
        callback(OBS_FRONTEND_EVENT_FINISHED_LOADING, nullptr);
        CHECK(tools && tools->isEnabled());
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
        QTimer::singleShot(0, [] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            CHECK(dialog);
            dialog->accept();
        });
        tools->trigger();
        QPointer<QWidget> firstHost;
        if (mode == 0) {
            firstHost = dock.parentWidget();
            tools->trigger(); // close without draining the deferred delete queue
            CHECK(firstHost && dock.parentWidget() == &main);
        }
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
        CHECK(!tools && !callback && reset.isEnabled() && dock.parentWidget() == &main);
        CHECK(QFile::exists(temp.filePath("layout.json")));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    qInfo("PASS: module gating, tools action, selection, unload and frontend shutdown");
}
#include "frontend.moc"
