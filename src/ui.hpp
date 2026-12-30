#pragma once
#include <QByteArray>
#include <QList>
#include <QRect>
#include <QStringList>
class QWidget;
namespace odw {
struct Choice { QString id, title, reason; bool shown; };
struct Layout { QStringList ids; QByteArray state; QRect rect; };
QStringList selectDocks(QWidget *parent, const QList<Choice>& choices, const QStringList& previous);
Layout loadLayout(const QString& file);
bool saveLayout(const QString& file, const Layout& layout);
QRect fitWindow(QRect requested, const QList<QRect>& screens, QRect fallback);
}
