#pragma once
#include <QByteArray>
#include <QList>
#include <QRect>
#include <QStringList>
class QWidget;
namespace odw {
struct Choice { QString id, title, reason; bool shown; };
// reopen stays set from grouping until the user ungroups. restoring is set only
// while the window is reopened at launch; finding it at a launch means a crash.
struct Layout {
    QStringList ids;
    QByteArray state;
    QRect rect;
    bool reopen = false, restoring = false;
    bool operator==(const Layout &) const = default;
};
QStringList selectDocks(QWidget *parent, const QList<Choice>& choices, const QStringList& previous);
Layout loadLayout(const QString& file);
bool saveLayout(const QString& file, const Layout& layout);
QRect fitWindow(QRect requested, const QList<QRect>& screens, QRect fallback);
}
