#include "docks.hpp"
#include <QApplication>
#include <QComboBox>
#include <QMenu>
#include <QLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QTabBar>
#include <algorithm>
#include <utility>
#include <QThread>
#include <QTimer>

namespace odw {
namespace {
const QString frameRelay = "framerelay-monitor";
const QStringList supported{"scenesDock", "sourcesDock", "mixerDock", "transitionsDock",
                            "statsDock", "controlsDock", frameRelay};
constexpr int layoutVersion = 1;
constexpr int autosaveDelay = 300; // ms without further changes

// A missing dock has no title to show.
QString dockName(const QString &id)
{
    static const QStringList names{"장면", "소스", "오디오 믹서", "장면 전환",
                                   "통계", "제어", "FrameRelay Monitor"};
    return names.value(supported.indexOf(id), id);
}
bool sameIds(const QStringList &a, const QStringList &b)
{
    return QSet<QString>(a.begin(), a.end()) == QSet<QString>(b.begin(), b.end());
}

// The dock ID alone is not proof of compatibility. Accept only the verified
// FrameRelay monitor: a plain QWidget tree without native views.
bool isFrameRelayMonitor(const QWidget *content)
{
    // The monitor class has no Q_OBJECT, so it reports QWidget's meta-object.
    if (!content || content->metaObject() != &QWidget::staticMetaObject)
        return false;
    const auto direct = Qt::FindDirectChildrenOnly;
    const auto sources = content->findChildren<QComboBox *>(direct);
    const auto timers = content->findChildren<QTimer *>(direct);
    if (sources.size() != 1 || sources.first()->accessibleName() != "FrameRelay source" ||
        content->findChildren<QPushButton *>(direct).size() != 1 ||
        content->findChildren<QScrollArea *>(direct).size() != 1 ||
        timers.size() != 1 || timers.first()->interval() != 1000)
        return false;
    const auto native = [](const QWidget *w) {
        return w->testAttribute(Qt::WA_NativeWindow) || w->testAttribute(Qt::WA_PaintOnScreen) ||
               w->inherits("QWindowContainer");
    };
    const auto widgets = content->findChildren<QWidget *>();
    return !native(content) && std::none_of(widgets.begin(), widgets.end(), [&](const QWidget *w) {
        // Popups such as the combo box list are separate windows, not embedded views.
        return w->window() == content->window() && native(w);
    });
}

// Qt deletes QWidget children during teardown. Give borrowed docks back
// before QMainWindow starts tearing down its layout, even on a direct delete.
class Host final : public QMainWindow {
public:
    QPointer<Docks> owner;
    ~Host() override
    {
        if (owner && owner->window() == this)
            owner->restore();
    }
};
QRect onScreen(QRect client, QMainWindow *main)
{
    QList<QRect> screens;
    for (auto *screen : qApp->screens())
        screens << screen->availableGeometry();
    auto *current = main ? main->screen() : qApp->primaryScreen();
    return fitWindow(client, screens, current ? current->availableGeometry() : QRect{});
}
}

Docks::Docks(QMainWindow *m, QAction *l, QAction *r, QAction *t, QString path, QAction *u)
    : main(m), lock(l), reset(r), trigger(t), ungrouper(u), file(std::move(path)),
      reopen(loadLayout(file).reopen)
{
    connect(trigger, &QAction::triggered, this, &Docks::choose);
    if (ungrouper)
        connect(ungrouper, &QAction::triggered, this, &Docks::ungroup);
    autosave.setSingleShot(true);
    autosave.setInterval(autosaveDelay);
    connect(&autosave, &QTimer::timeout, this, [this] {
        if (!busy)
            saveWindow();
    });
    connect(lock, &QAction::toggled, this, [this] {
        applyLock();
        updateAction();
    });
    connect(main, &QObject::destroyed, this, [this] {
        main.clear();
        cancel = true;
        restore();
    });
    updateAction();
}

Docks::~Docks()
{
    restore();
    if (qApp)
        qApp->removeEventFilter(this);
    delete notice.data();
    // Deferred destruction is safe during a close event, but must not
    // outlive the module that supplies Host's vtable.
    for (const auto &window : std::as_const(retired))
        delete window.data();
}

void Docks::updateAction()
{
    // Works while docks are locked or the window is closed: it only undoes.
    if (ungrouper)
        ungrouper->setEnabled(main && !selecting && (host || reopen));
    if (!trigger)
        return;
    trigger->setText(host ? "이번만 본창으로 돌려놓기" : "독 모으기…");
    trigger->setEnabled(main && !selecting && (host || (lock && !lock->isChecked())));
}

QList<QPointer<QDockWidget>> Docks::remaining() const
{
    QList<QPointer<QDockWidget>> result;
    if (main)
        for (auto *dock : main->findChildren<QDockWidget *>(Qt::FindDirectChildrenOnly))
            result << dock;
    return result;
}

QList<Choice> Docks::choices() const
{
    QList<Choice> list;
    if (!main)
        return list;
    const auto all = remaining();
    const auto *menu = main->findChild<QMenu *>("menuDocks");
    for (auto d : all) {
        const auto id = d->objectName();
        QString reason;
        if (id == "youtubeLiveControlPanel")
            reason = "OBS 내장 YouTube 브라우저 독은 지원하지 않음";
        else if (!supported.contains(id))
            reason = "지원하지 않는 외부 독";
        else if (main->findChildren<QDockWidget *>(id).size() != 1)
            reason = "중복된 독 식별자";
        else if (!d->inherits("OBSDock") || !d->widget() || !menu ||
                 !menu->actions().contains(d->toggleViewAction()) ||
                 main->dockWidgetArea(d) == Qt::NoDockWidgetArea)
            reason = "OBS 독 구조를 확인할 수 없음";
        else if (id == frameRelay && !isFrameRelayMonitor(d->widget()))
            reason = "FrameRelay Monitor 구조를 확인할 수 없음";
        list << Choice{id, d->windowTitle(), reason, !d->isHidden()};
    }
    std::stable_sort(list.begin(), list.end(), [](const Choice &a, const Choice &b) {
        if (a.reason.isEmpty() != b.reason.isEmpty())
            return a.reason.isEmpty();
        return supported.indexOf(a.id) < supported.indexOf(b.id);
    });
    return list;
}

void Docks::choose()
{
    if (busy || selecting || !main)
        return;
    if (host) {
        restore();
        return;
    }
    selecting = true;
    cancel = false;
    updateAction();
    qApp->installEventFilter(this);
    QPointer<Docks> alive(this);
    const auto offered = remaining();
    const auto ids = selectDocks(main, choices(), loadLayout(file).ids);
    if (!alive)
        return;
    qApp->removeEventFilter(this);
    selecting = false;
    updateAction();
    // A dock re-registered under the same ID while the dialog was open is not
    // the one the user chose. Deleted docks leave null pointers in the snapshot.
    const auto unchanged = [&] {
        return std::all_of(ids.begin(), ids.end(), [&](const QString &id) {
            const QPointer<QDockWidget> d =
                main->findChild<QDockWidget *>(id, Qt::FindDirectChildrenOnly);
            return d && offered.contains(d);
        });
    };
    if (!cancel && main && !ids.isEmpty() && !(unchanged() && open(ids, true)) && main && !cancel)
        QMessageBox::warning(main, "독 모으기", "독 상태가 변경되어 이동을 취소했습니다.");
}

void Docks::applyLock()
{
    if (!host || !lock)
        return;
    // Qt keeps dock tab bars movable independently of QDockWidget features.
    // Limit this to the host's own bars, not tabs inside a borrowed widget.
    for (auto *bar : host->findChildren<QTabBar *>(Qt::FindDirectChildrenOnly))
        bar->setMovable(!lock->isChecked());
    for (auto &item : loans) {
        if (!item.dock)
            continue;
        if (item.locked && !lock->isChecked()) {
            // Borrowed while locked, so the usual features were unknown. OBS has
            // just set them, unless it does not manage this dock.
            item.locked = false;
            item.features = item.dock->features();
            if (item.features == QDockWidget::NoDockWidgetFeatures)
                item.features = QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable;
        }
        item.dock->setFeatures(lock->isChecked() ? QDockWidget::NoDockWidgetFeatures
            : item.features & ~QDockWidget::DockWidgetFloatable);
    }
}

void Docks::constrain()
{
    if (host && !host->isMaximized() && !host->isFullScreen() && !host->isMinimized()) {
        const auto bounds = onScreen(host->geometry(), main);
        if (bounds != host->geometry())
            host->setGeometry(bounds);
    }
}

void Docks::arrange()
{
    // Build two rows without a central widget. Split each row independently.
    // A dock can be deleted synchronously by its owner; open() then aborts.
    const auto split = [this](int after, int dock, Qt::Orientation orientation) {
        if (loans[after].dock && loans[dock].dock)
            host->splitDockWidget(loans[after].dock, loans[dock].dock, orientation);
    };
    host->addDockWidget(Qt::LeftDockWidgetArea, loans.first().dock);
    const int columns = loans.size() <= 3 ? int(loans.size()) : (int(loans.size()) + 1) / 2;
    if (loans.size() > columns)
        split(0, columns, Qt::Vertical);
    for (int i = 1; i < loans.size(); ++i)
        if (i != columns)
            split(i - 1, i, Qt::Horizontal);
}

bool Docks::open(const QStringList &ids, bool keepHidden)
{
    if (!qApp || QThread::currentThread() != qApp->thread() || !main || !lock || !reset ||
        (lock->isChecked() && !resuming) || busy || selecting || host || ids.isEmpty() || ids.size() > supported.size())
        return false;
    const auto candidates = choices();
    QList<Loan> selected;
    for (const auto &id : ids) {
        if (ids.count(id) != 1 || std::none_of(candidates.begin(), candidates.end(),
            [&](const Choice &c) { return c.id == id && c.reason.isEmpty(); }))
            return false;
        auto *d = main->findChild<QDockWidget *>(id, Qt::FindDirectChildrenOnly);
        if (!d)
            return false;
        selected << Loan{d, id, main->dockWidgetArea(d), d->features(), d->isHidden(),
                         d->isFloating(), d->geometry(), lock->isChecked()};
    }

    QScopedValueRollback guard(busy, true);
    cancel = false;
    // A main-window resize can change saveState() while the docks are away.
    // Track the front tab only for stacks borrowed in their entirety.
    activeTabs.clear();
    for (const auto &item : std::as_const(selected)) {
        const auto tabs = main->tabifiedDockWidgets(item.dock);
        if (!tabs.isEmpty() && !item.hidden && item.geometry.intersects(main->rect()) &&
            std::all_of(tabs.cbegin(), tabs.cend(), [&](QDockWidget *d) {
                return std::any_of(selected.cbegin(), selected.cend(),
                                   [d](const Loan &x) { return x.dock == d; });
            }))
            activeTabs << item.dock;
    }
    before = main->saveState();
    const auto layout = loadLayout(file);
    session = std::make_unique<QObject>();
    auto *window = new Host;
    window->owner = this;
    host = window;
    host->setWindowTitle("OBS Dock Group");
    host->setAttribute(Qt::WA_QuitOnClose, false);
    host->setDockOptions(QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks);
    host->setGeometry(onScreen(layout.rect, main));
    resetEnabled = reset->isEnabled();
    reset->setEnabled(false);
    qApp->installEventFilter(this);
    auto abort = [&] {
        qApp->removeEventFilter(this);
        release(false);
        return false;
    };
    for (const auto &item : selected) {
        auto d = item.dock;
        if (cancel || !main || !d || d->parentWidget() != main)
            return abort();
        loans << item;
        main->removeDockWidget(d);
        if (!d || cancel)
            return abort();
        d->setParent(host);
        if (!d || cancel)
            return abort();
        connect(d, &QObject::destroyed, session.get(), [this] {
            // Do not touch Qt layouts in the middle of QWidget destruction.
            if (host)
                QTimer::singleShot(0, session.get(), [this, previous = host] {
                    if (previous && previous == host)
                        restore();
                });
        });
    }
    const auto valid = [&] {
        return main && lock && (resuming || !lock->isChecked()) && !cancel &&
            std::all_of(loans.cbegin(), loans.cend(), [](const Loan &x) { return !x.dock.isNull(); });
    };
    if (!valid())
        return abort();
    // Removing a dock can collapse a tab bar. Snapshot the resulting geometry,
    // not the geometry still waiting for the next Qt layout pass.
    main->layout()->activate();
    if (!valid())
        return abort();
    others = remaining();
    remainder = main->saveState();
    arrange();
    if (!valid())
        return abort();
    bool replayed = false;
    // At launch some saved docks may be missing. Qt keeps placeholders for them.
    if ((resuming || sameIds(layout.ids, ids)) && !layout.state.isEmpty()) {
        const auto fallback = host->saveState(layoutVersion);
        replayed = host->restoreState(layout.state, layoutVersion);
        if (!replayed)
            host->restoreState(fallback, layoutVersion);
    }
    applyLock();
    for (const auto &item : std::as_const(loans)) {
        auto d = item.dock;
        if (!valid() || d->parentWidget() != host || host->dockWidgetArea(d) == Qt::NoDockWidgetArea)
            return abort();
        if (d->isFloating())
            d->setFloating(false);
        if (!d || cancel)
            return abort();
        if (!keepHidden || !replayed)
            d->show();
    }
    connect(qApp, &QGuiApplication::screenRemoved, session.get(), [this] { constrain(); });
    const auto watchScreen = [this](QScreen *s) {
        connect(s, &QScreen::availableGeometryChanged, session.get(), [this] { constrain(); });
        connect(s, &QScreen::logicalDotsPerInchChanged, session.get(), [this] { constrain(); });
    };
    for (auto *s : qApp->screens())
        watchScreen(s);
    connect(qApp, &QGuiApplication::screenAdded, session.get(), watchScreen);
    host->show();
    if (!valid())
        return abort();
    if (!resuming)
        saveWindow(); // a crash from here on must not lose the group
    updateAction();
    return true;
}

bool Docks::changesLayout(const QObject *receiver, QEvent::Type type) const
{
    const auto borrowed = [&] {
        return std::any_of(loans.cbegin(), loans.cend(),
                           [&](const Loan &x) { return x.dock.data() == receiver; });
    };
    switch (type) {
    case QEvent::Move:
    case QEvent::Resize:
        return receiver == host.data() || borrowed();
    case QEvent::WindowStateChange:
        return receiver == host.data();
    case QEvent::ShowToParent:
    case QEvent::HideToParent:
        return borrowed();
    case QEvent::MouseButtonRelease: // e.g. reordered tabs, which move no dock
        return receiver->isWidgetType() &&
               static_cast<const QWidget *>(receiver)->window() == host.data();
    default:
        return false;
    }
}

bool Docks::eventFilter(QObject *receiver, QEvent *event)
{
    const auto type = event->type();
    // Toggling a dock can create a new tab bar while the group is locked.
    if (host && type == QEvent::Show && receiver->parent() == host && lock && lock->isChecked()) {
        if (auto *bar = qobject_cast<QTabBar *>(receiver))
            bar->setMovable(false);
    }
    if ((receiver == qApp && type == QEvent::Quit) || (receiver == main && type == QEvent::Close)) {
        cancel = true;
        prepareShutdown();
    } else if ((receiver == main || receiver == host) &&
               (type == QEvent::Close || type == QEvent::DeferredDelete)) {
        cancel = true;
        restore();
    } else if (host && !busy && changesLayout(receiver, type)) {
        autosave.start(); // restarts, so a drag is written once at its end
    }
    return false;
}

void Docks::notify(const QString &text)
{
    if (!main)
        return;
    if (notice && notice->isVisible()) {
        notice->setText(notice->text() + "\n\n" + text);
        return;
    }
    // Not modal: this must block neither OBS startup nor a quit.
    notice = new QMessageBox(QMessageBox::Warning, "OBS Dock Group", text, QMessageBox::Ok, main);
    notice->setOption(QMessageBox::Option::DontUseNativeDialog);
    notice->setTextFormat(Qt::PlainText);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    notice->setWindowModality(Qt::NonModal);
    notice->show();
}

bool Docks::store(const Layout &layout)
{
    if (loadLayout(file) == layout || saveLayout(file, layout)) {
        reopen = layout.reopen;
        saveFailed = false;
        updateAction();
        return true;
    }
    qWarning("OBS Dock Group: could not save window layout");
    // Autosave may fail repeatedly. Report it once until a save succeeds.
    if (!std::exchange(saveFailed, true))
        notify("묶음 창 배치를 저장하지 못했습니다. 설정 폴더의 쓰기 권한과 디스크 여유 공간을 확인하세요.");
    return false;
}

bool Docks::saveWindow()
{
    autosave.stop();
    if (!host || !main || std::any_of(loans.cbegin(), loans.cend(),
                                      [](const Loan &x) { return x.dock.isNull(); }))
        return false;
    Layout layout;
    if (partial) {
        layout = *partial;
    } else {
        for (const auto &item : std::as_const(loans))
            layout.ids << item.id;
        layout.state = host->saveState(layoutVersion);
        layout.rect = host->isMaximized() || host->isFullScreen() || host->isMinimized()
            ? host->normalGeometry() : host->geometry();
    }
    layout.reopen = true;
    layout.restoring = false;
    return store(layout);
}

void Docks::prepareShutdown()
{
    // One quit can arrive here several times: session save, Quit, then Close.
    // Only the first finds a window. The saved layout reopens it at the next
    // launch, even if this quit is cancelled.
    restore();
}

void Docks::ungroup()
{
    if (busy || selecting)
        return;
    restore(); // saves the current arrangement first
    auto layout = loadLayout(file);
    layout.reopen = layout.restoring = false;
    if (reopen && !store(layout))
        notify("독 모으기 해제를 저장하지 못했습니다. 다음 실행 때 묶음 창이 다시 열릴 수 있습니다.");
}

bool Docks::resume()
{
    if (std::exchange(resumed, true) || !main || host || busy || selecting)
        return false;
    auto layout = loadLayout(file);
    if (!layout.reopen)
        return false;
    if (layout.restoring) {
        // The previous launch did not survive reopening. Do not loop.
        layout.restoring = false;
        store(layout);
        notify("지난 실행에서 묶음 창을 자동으로 여는 중에 OBS가 종료되어 이번에는 열지 않았습니다. "
               "저장된 배치는 그대로 있으며 도구 → 독 모으기…로 다시 열 수 있습니다.");
        return false;
    }

    QStringList ids, missing;
    const auto offered = choices();
    for (const auto &id : std::as_const(layout.ids)) {
        const auto found = std::find_if(offered.begin(), offered.end(),
                                        [&](const Choice &c) { return c.id == id; });
        if (found == offered.end())
            missing << "• " + dockName(id) + ": 찾을 수 없음";
        else if (!found->reason.isEmpty())
            missing << "• " + dockName(id) + ": " + found->reason;
        else
            ids << id;
    }
    bool opened = false;
    if (!ids.isEmpty()) {
        const auto full = layout;
        layout.restoring = true;
        if (!store(layout)) {
            notify("묶음 창을 자동으로 열지 않았습니다.");
            return false;
        }
        if (!missing.isEmpty())
            partial = full;
        {
            QScopedValueRollback guard(resuming, true);
            opened = open(ids, true);
        }
        if (opened) {
            // Clear the crash guard only after the first events were handled.
            QTimer::singleShot(0, session.get(), [this] {
                if (!busy)
                    saveWindow();
            });
        } else {
            partial.reset();
            store(full);
        }
    }
    if (!missing.isEmpty())
        notify(QString(opened ? "저장된 독 중 일부를 묶음 창에 열지 못했습니다."
                              : "저장된 독을 찾을 수 없어 묶음 창을 열지 못했습니다.") +
               "\n\n" + missing.join('\n') +
               "\n\n저장된 전체 배치는 유지하고 다음 실행 때 다시 시도합니다. 지금 바꾼 배치는 "
               "저장되지 않습니다. 새로 저장하려면 독을 돌려놓고 다시 모으세요.");
    else if (!opened)
        notify("묶음 창을 자동으로 열지 못했습니다. 저장된 배치는 유지하고 다음 실행 때 다시 시도합니다.");
    return opened;
}

void Docks::restore()
{
    if (busy) {
        cancel = true;
        return;
    }
    if (!host)
        return;
    QScopedValueRollback guard(busy, true);
    qApp->removeEventFilter(this);
    release(true);
}

void Docks::release(bool persist)
{
    autosave.stop();
    bool exact = main && !before.isEmpty() &&
        (persist ? (others == remaining() && remainder == main->saveState()) : true);
    if (persist && !saveWindow()) {
        // A dock is gone: keep the last saved layout, but this is not a crash.
        auto layout = loadLayout(file);
        if (std::exchange(layout.restoring, false))
            store(layout);
    }

    // Restore per-dock placeholders first. Only replay a global snapshot if
    // OBS has no intervening layout changes or new/replaced dock identities.
    for (const auto &item : std::as_const(loans)) {
        auto d = item.dock;
        if (!d || !main)
            continue;
        host->removeDockWidget(d);
        if (!d || !main)
            continue;
        d->setParent(main);
        if (!d || !main)
            continue;
        d->setFeatures(lock && lock->isChecked() ? QDockWidget::NoDockWidgetFeatures : item.features);
        if (!d || !main)
            continue;
        if (!main->restoreDockWidget(d) && d && main) {
            main->addDockWidget(item.area, d);
            qWarning("OBS Dock Group: restored dock to its original area without a placeholder");
        }
        if (d && d->isFloating() != item.floating)
            d->setFloating(item.floating);
        if (d && item.floating)
            d->setGeometry(item.geometry);
        if (d)
            d->setVisible(!item.hidden);
    }
    // A dock may have been removed while the loop above was returning it.
    exact = exact && std::all_of(loans.cbegin(), loans.cend(),
                                 [](const Loan &x) { return !x.dock.isNull(); });
    if (exact && main && !main->restoreState(before))
        qWarning("OBS Dock Group: could not replay original layout");
    // Placeholders retain the split sizes but can select the first tab.
    // Leave partially borrowed stacks alone to respect later OBS edits.
    if (!exact && main)
        for (const auto &d : std::as_const(activeTabs))
            if (d && d->parentWidget() == main && !d->isHidden() && !d->isFloating())
                d->raise();
    activeTabs.clear();
    // A different display arrangement may make the old floating location unreachable.
    for (const auto &item : std::as_const(loans)) {
        if (main && item.dock && item.floating && !item.hidden) {
            const auto rect = item.dock->geometry();
            const auto title = QRect(rect.left(), rect.top() - 24, rect.width(), 24);
            bool reachable = false;
            for (auto *s : qApp->screens())
                reachable |= s->availableGeometry().intersected(title).width() >= 60;
            if (!reachable)
                item.dock->setGeometry(onScreen(rect, main));
        }
    }
    if (reset)
        reset->setEnabled(resetEnabled);
    loans.clear();
    others.clear();
    before.clear();
    remainder.clear();
    session.reset();
    partial.reset();
    auto *old = host.data();
    host.clear();
    old->hide();
    retired.removeAll(nullptr);
    retired << old;
    old->deleteLater();
    updateAction();
}
} // namespace odw
