#include "docks.hpp"
#include <QApplication>
#include <QMenu>
#include <QMessageBox>
#include <QScopedValueRollback>
#include <QScreen>
#include <algorithm>
#include <utility>
#include <QThread>
#include <QTimer>

namespace odw {
namespace {
const QStringList builtin{"scenesDock", "sourcesDock", "mixerDock", "transitionsDock",
                          "statsDock", "controlsDock"};
constexpr int layoutVersion = 1;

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

Docks::Docks(QMainWindow *m, QAction *l, QAction *r, QAction *t, QString path)
    : main(m), lock(l), reset(r), trigger(t), file(std::move(path))
{
    connect(trigger, &QAction::triggered, this, &Docks::choose);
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
    // Deferred destruction is safe during a close event, but must not
    // outlive the module that supplies Host's vtable.
    for (const auto &window : std::as_const(retired))
        delete window.data();
}

void Docks::updateAction()
{
    if (!trigger)
        return;
    trigger->setText(host ? "본창으로 돌려놓기" : "독 모으기…");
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
        if (!builtin.contains(id))
            reason = id == "framerelay-monitor" ? "호환성 시험 대기 중" : "지원하지 않는 외부 독";
        else if (main->findChildren<QDockWidget *>(id).size() != 1)
            reason = "중복된 독 식별자";
        else if (!d->inherits("OBSDock") || !d->widget() || !menu ||
                 !menu->actions().contains(d->toggleViewAction()) ||
                 main->dockWidgetArea(d) == Qt::NoDockWidgetArea)
            reason = "OBS 기본 독 구조를 확인할 수 없음";
        list << Choice{id, d->windowTitle(), reason, !d->isHidden()};
    }
    std::stable_sort(list.begin(), list.end(), [](const Choice &a, const Choice &b) {
        if (a.reason.isEmpty() != b.reason.isEmpty())
            return a.reason.isEmpty();
        return builtin.indexOf(a.id) < builtin.indexOf(b.id);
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
    const auto ids = selectDocks(main, choices(), loadLayout(file).ids);
    if (!alive)
        return;
    qApp->removeEventFilter(this);
    selecting = false;
    updateAction();
    if (!cancel && main && !ids.isEmpty() && !open(ids) && main && !cancel)
        QMessageBox::warning(main, "독 모으기", "독 상태가 변경되어 이동을 취소했습니다.");
}

void Docks::applyLock()
{
    if (!host || !lock)
        return;
    for (const auto &item : std::as_const(loans)) {
        if (item.dock)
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
    auto *first = loans.first().dock.data();
    host->addDockWidget(Qt::LeftDockWidgetArea, first);
    const int columns = loans.size() <= 3 ? int(loans.size()) : (int(loans.size()) + 1) / 2;
    if (loans.size() > columns)
        host->splitDockWidget(first, loans[columns].dock, Qt::Vertical);
    for (int i = 1; i < loans.size(); ++i)
        if (i != columns)
            host->splitDockWidget(loans[i-1].dock, loans[i].dock, Qt::Horizontal);
}

bool Docks::open(const QStringList &ids)
{
    if (!qApp || QThread::currentThread() != qApp->thread() || !main || !lock || !reset ||
        lock->isChecked() || busy || selecting || host || ids.isEmpty() || ids.size() > builtin.size())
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
                         d->isFloating(), d->geometry()};
    }

    QScopedValueRollback guard(busy, true);
    cancel = false;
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
        return main && lock && !lock->isChecked() && !cancel &&
            std::all_of(loans.cbegin(), loans.cend(), [](const Loan &x) { return !x.dock.isNull(); });
    };
    if (!valid())
        return abort();
    others = remaining();
    remainder = main->saveState();
    arrange();
    if (!valid())
        return abort();
    if (layout.ids == ids && !layout.state.isEmpty()) {
        const auto fallback = host->saveState(layoutVersion);
        if (!host->restoreState(layout.state, layoutVersion))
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
    updateAction();
    return true;
}

bool Docks::eventFilter(QObject *receiver, QEvent *event)
{
    const auto type = event->type();
    if ((receiver == qApp && type == QEvent::Quit) ||
        ((receiver == main || receiver == host) &&
         (type == QEvent::Close || type == QEvent::DeferredDelete))) {
        cancel = true;
        restore();
    }
    return false;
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
    release(true);
}

void Docks::release(bool persist)
{
    qApp->removeEventFilter(this);
    bool exact = main && !before.isEmpty() &&
        (persist ? (others == remaining() && remainder == main->saveState()) : true);
    QStringList ids;
    for (const auto &item : std::as_const(loans)) {
        if (item.dock)
            ids << item.id;
        else
            exact = false;
    }
    if (persist && main && ids.size() == loans.size()) {
        const auto bounds = host->isMaximized() || host->isFullScreen() || host->isMinimized()
            ? host->normalGeometry() : host->geometry();
        if (!saveLayout(file, {ids, host->saveState(layoutVersion), bounds}))
            qWarning("OBS Dock Group: could not save window layout");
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
        if (!main->restoreDockWidget(d)) {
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
    if (exact && main && !main->restoreState(before))
        qWarning("OBS Dock Group: could not replay original layout");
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
    auto *old = host.data();
    host.clear();
    old->hide();
    retired.removeAll(nullptr);
    retired << old;
    old->deleteLater();
    updateAction();
}
} // namespace odw
