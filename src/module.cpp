#include <obs-module.h>
#include <obs-frontend-api.h>
#include "docks.hpp"
#include <QApplication>
#include <QThread>
#include <cstring>
#include <atomic>
#include "responder.hpp"


OBS_DECLARE_MODULE()

namespace {
odw::Docks *controller = nullptr;
bool listening = false;
QPointer<QAction> action, ungroupAction;

std::unique_ptr<odg::Responder> responder;
std::atomic_bool stream{false}, recording{false}, replay{false};

bool outputsBusy()
{
    return stream || recording || replay || obs_frontend_streaming_active() ||
           obs_frontend_recording_active() || obs_frontend_recording_paused() ||
           obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
}

void cleanup()
{
    responder.reset();
    stream = recording = replay = false;
    delete controller;
    controller = nullptr;
    if (action)
        delete action.data();
    if (ungroupAction)
        delete ungroupAction.data();
}

// On macOS Cocoa can initiate session commit before sending QEvent::Quit.
// OBS calls its project-save callbacks inside saveAll, before saveState.
// Ignore ordinary scene collection writes completely.
void projectSaving(obs_data_t *, bool saving, void *)
{
    if (saving && controller && qApp && QThread::currentThread() == qApp->thread() &&
        qApp->isSavingSession())
        controller->prepareShutdown();
}

void frontendEvent(enum obs_frontend_event event, void *)
{
    if (event == OBS_FRONTEND_EVENT_EXIT || event == OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN) {
        listening = false;
        cleanup(); // saves the layout and returns the docks
        return;
    }
    if (event == OBS_FRONTEND_EVENT_STREAMING_STARTING || event == OBS_FRONTEND_EVENT_STREAMING_STOPPING)
        stream = true;
    if (event == OBS_FRONTEND_EVENT_STREAMING_STARTED || event == OBS_FRONTEND_EVENT_STREAMING_STOPPED)
        stream = false;
    if (event == OBS_FRONTEND_EVENT_RECORDING_STARTING || event == OBS_FRONTEND_EVENT_RECORDING_STOPPING)
        recording = true;
    if (event == OBS_FRONTEND_EVENT_RECORDING_STARTED || event == OBS_FRONTEND_EVENT_RECORDING_STOPPED)
        recording = false;
    if (event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING || event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPING)
        replay = true;
    if (event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED || event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED)
        replay = false;
    if (event != OBS_FRONTEND_EVENT_FINISHED_LOADING || controller || !qApp ||
        QThread::currentThread() != qApp->thread())
        return;
    if (!responder) {
        responder = std::make_unique<odg::Responder>(outputsBusy);
        if (!responder->ready())
            blog(LOG_WARNING, "[OBS Dock Group] Update status unavailable. Close OBS manually to upgrade.");
    }
    auto *main = qobject_cast<QMainWindow *>(
        static_cast<QWidget *>(obs_frontend_get_main_window()));
    if (!main)
        return;
    auto *lock = main->findChild<QAction *>("lockDocks");
    auto *reset = main->findChild<QAction *>("resetDocks");
    if (!lock || !lock->isCheckable() || !reset) {
        blog(LOG_WARNING, "[OBS Dock Group] Unsupported OBS dock actions");
        return;
    }
    char *raw = obs_module_config_path("layout.json");
    if (!raw)
        return;
    const QString file = QString::fromUtf8(raw);
    bfree(raw);
    action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("독 모으기…"));
    if (action) {
        ungroupAction = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("독 모으기 해제"));
        controller = new odw::Docks(main, lock, reset, action, file, ungroupAction);
        controller->resume();
    }
}
}

bool obs_module_load()
{
    if (std::strcmp(obs_get_version_string(), "33.1.0-beta1") ||
        std::strcmp(qVersion(), "6.11.1")) {
        blog(LOG_WARNING, "[OBS Dock Group] Requires OBS 33.1.0-beta1 and Qt 6.11.1");
        return false;
    }
    obs_frontend_add_event_callback(frontendEvent, nullptr);
    obs_frontend_add_save_callback(projectSaving, nullptr);
    listening = true;
    return true;
}

void obs_module_unload()
{
    if (controller || action || responder)
        cleanup();
    if (listening) {
        obs_frontend_remove_save_callback(projectSaving, nullptr);
        obs_frontend_remove_event_callback(frontendEvent, nullptr);
        listening = false;
    }
}

const char *obs_module_name(void) { return "OBS Dock Group"; }
const char *obs_module_description(void) { return "Group OBS docks in a separate window."; }
