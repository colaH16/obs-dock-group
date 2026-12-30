#include "ui.hpp"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTextLayout>
#include <QTextOption>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace odw {
namespace {

constexpr int kVersion = 1;
constexpr qsizetype kMaxIds = 256;
constexpr qsizetype kMaxIdLength = 256;
constexpr qsizetype kMaxStateBytes = 512 * 1024;
constexpr qint64 kMaxFileBytes = 1024 * 1024;

constexpr qint64 kMaxCoordinate = 1'000'000;
constexpr qint64 kMaxExtent = 100'000;
constexpr qint64 kTitlebarMargin = 28;
constexpr qint64 kMinWidth = 320;
constexpr qint64 kMinHeight = 240;
constexpr qint64 kDefaultWidth = 900;
constexpr qint64 kDefaultHeight = 600;

// 64-bit rectangle: QRect's own arithmetic can overflow on corrupt input.
struct Box {
    qint64 x, y, w, h;
};

Box toBox(const QRect& r)
{
    return {r.left(), r.top(), qint64(r.right()) - r.left() + 1, qint64(r.bottom()) - r.top() + 1};
}

bool validPosition(const Box& b)
{
    return std::abs(b.x) <= kMaxCoordinate && std::abs(b.y) <= kMaxCoordinate;
}

bool validBox(const Box& b)
{
    return validPosition(b) && b.w > 0 && b.w <= kMaxExtent && b.h > 0 && b.h <= kMaxExtent;
}

// A zero-sized rectangle means "no saved position"; fitWindow() centers it.
bool storableBox(const Box& b)
{
    return validBox(b) || (validPosition(b) && b.w == 0 && b.h == 0);
}

qint64 overlapArea(const Box& a, const Box& b)
{
    const qint64 w = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
    const qint64 h = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
    return w > 0 && h > 0 ? w * h : 0;
}

bool validId(const QString& id)
{
    return !id.isEmpty() && id.size() <= kMaxIdLength && id.isValidUtf16()
        && std::none_of(id.cbegin(), id.cend(),
                        [](QChar c) { return c.category() == QChar::Other_Control; });
}

bool validIds(const QStringList& ids)
{
    return ids.size() <= kMaxIds && std::all_of(ids.cbegin(), ids.cend(), validId)
        && QSet<QString>(ids.cbegin(), ids.cend()).size() == ids.size();
}

std::optional<qint64> toInteger(const QJsonValue& value)
{
    if (!value.isDouble())
        return std::nullopt;
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::abs(number) > double(kMaxCoordinate)
        || std::trunc(number) != number)
        return std::nullopt;
    return qint64(number);
}

// A check box whose whole row is clickable and whose label wraps. The style draws the
// indicator; the label is laid out here because QCheckBox cannot wrap text.
class DockRow final : public QCheckBox {
public:
    DockRow(const QString& id, const QString& label, QWidget* parent)
        : QCheckBox(parent), id(id), label(label)
    {
        // Escaped so that '&' is neither a shortcut nor lost to accessibility clients.
        setText(QString(label).replace(u'&', u"&&"_s));
        this->label.replace(u'\n', QChar(QChar::LineSeparator));
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        // Reachable by Tab even when macOS full keyboard access is off.
        setFocusPolicy(Qt::StrongFocus);
    }

    bool hasHeightForWidth() const override { return true; }

    int heightForWidth(int width) const override
    {
        QStyleOptionButton option;
        initStyleOption(&option);
        const int base = QCheckBox::sizeHint().height();
        option.rect = QRect(0, 0, width, base);
        QTextLayout text(label, font(), this);
        const qreal height = layOut(text, contents(option).width());
        return std::max(base, int(std::ceil(height))) + 2 * kPadding;
    }

    QSize sizeHint() const override
    {
        const int width = std::min(QCheckBox::sizeHint().width(), kHintWidth);
        return {width, heightForWidth(width)};
    }

    QSize minimumSizeHint() const override
    {
        return {kMinRowWidth, QCheckBox::sizeHint().height() + 2 * kPadding};
    }

    const QString id;

protected:
    bool hitButton(const QPoint& position) const override { return rect().contains(position); }

    void paintEvent(QPaintEvent*) override
    {
        QStylePainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        const QRect area = contents(option);
        option.text.clear();
        painter.drawControl(QStyle::CE_CheckBox, option);

        QTextLayout text(label, font(), this);
        const qreal height = layOut(text, area.width());
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                       foregroundRole()));
        text.draw(&painter, QPointF(area.left(), area.top() + (area.height() - height) / 2));
    }

private:
    static constexpr int kPadding = 4;
    static constexpr int kHintWidth = 400;
    static constexpr int kMinRowWidth = 120;

    QRect contents(const QStyleOptionButton& option) const
    {
        return style()->subElementRect(QStyle::SE_CheckBoxContents, &option, this)
            .intersected(option.rect);
    }

    qreal layOut(QTextLayout& text, int width) const
    {
        QTextOption wrap;
        wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        wrap.setTextDirection(layoutDirection());
        text.setTextOption(wrap);
        qreal height = 0;
        text.beginLayout();
        for (QTextLine line = text.createLine(); line.isValid(); line = text.createLine()) {
            line.setLineWidth(std::max(1, width));
            line.setPosition({0, height});
            height += line.height();
        }
        text.endLayout();
        return height;
    }

    QString label;
};

QStringList checkedIds(const QList<DockRow*>& rows)
{
    QStringList ids;
    for (const DockRow* row : rows) {
        if (row->isEnabled() && row->isChecked())
            ids.append(row->id);
    }
    return ids;
}

void setAllChecked(const QList<DockRow*>& rows, bool checked)
{
    for (DockRow* row : rows) {
        if (row->isEnabled())
            row->setChecked(checked);
    }
}

} // namespace

QStringList selectDocks(QWidget* parent, const QList<Choice>& choices, const QStringList& previous)
{
    // The parent may be destroyed while exec() runs, taking the dialog with it.
    const QPointer<QDialog> dialog = new QDialog(parent);
    dialog->setWindowTitle(u"독 선택"_s);
    dialog->resize(460, 480);

    auto* layout = new QVBoxLayout(dialog);
    auto* intro = new QLabel(u"별도 창에 표시할 독을 선택하세요."_s, dialog);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* scroll = new QScrollArea(dialog);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(scroll, 1);
    auto* list = new QWidget;
    auto* listLayout = new QVBoxLayout(list);
    listLayout->setContentsMargins(6, 6, 6, 6);
    listLayout->setSpacing(0);

    QList<DockRow*> rows;
    QSet<QString> seen;
    QSet<QString> defaults;
    QSet<QString> restored;
    bool anyDisabled = false;
    for (const Choice& choice : choices) {
        QString reason = choice.reason.simplified();
        if (reason.isEmpty() && !validId(choice.id))
            reason = u"독 식별자가 올바르지 않습니다."_s;
        else if (reason.isEmpty() && seen.contains(choice.id))
            reason = u"다른 독과 식별자가 중복됩니다."_s;
        seen.insert(choice.id);

        QString text = choice.title.simplified();
        if (text.isEmpty())
            text = choice.id.isEmpty() ? u"(이름 없음)"_s : choice.id;

        const bool enabled = reason.isEmpty();
        if (enabled) {
            if (choice.shown)
                defaults.insert(choice.id);
            if (previous.contains(choice.id))
                restored.insert(choice.id);
        } else {
            text += u"\n사용할 수 없음: "_s + reason;
            anyDisabled = true;
        }
        auto* row = new DockRow(choice.id, text, list);
        row->setEnabled(enabled);
        listLayout->addWidget(row);
        rows.append(row);
    }
    listLayout->addStretch();
    scroll->setWidget(list);

    const QSet<QString>& initial = restored.isEmpty() ? defaults : restored;
    for (DockRow* row : std::as_const(rows))
        row->setChecked(row->isEnabled() && initial.contains(row->id));

    if (anyDisabled) {
        auto* note = new QLabel(u"흐리게 표시된 독은 원래 위치에 남습니다."_s,
                                dialog);
        note->setWordWrap(true);
        layout->addWidget(note);
    }

    auto* selectAll = new QPushButton(u"모두 선택"_s, dialog);
    auto* selectNone = new QPushButton(u"모두 해제"_s, dialog);
    selectAll->setAutoDefault(false);
    selectNone->setAutoDefault(false);
    auto* bulkRow = new QHBoxLayout;
    bulkRow->addWidget(selectAll);
    bulkRow->addWidget(selectNone);
    bulkRow->addStretch();
    layout->addLayout(bulkRow);

    auto* buttons = new QDialogButtonBox(dialog);
    QPushButton* open = buttons->addButton(u"열기"_s, QDialogButtonBox::AcceptRole);
    buttons->addButton(u"취소"_s, QDialogButtonBox::RejectRole);
    open->setDefault(true);
    layout->addWidget(buttons);

    const auto updateOpen = [rows, open] {
        const qsizetype count = checkedIds(rows).size();
        open->setText(u"열기 (%1개)"_s.arg(count));
        open->setEnabled(count > 0);
    };
    for (DockRow* row : std::as_const(rows))
        QObject::connect(row, &QCheckBox::toggled, dialog, updateOpen);
    QObject::connect(selectAll, &QPushButton::clicked, dialog, [rows] { setAllChecked(rows, true); });
    QObject::connect(selectNone, &QPushButton::clicked, dialog, [rows] { setAllChecked(rows, false); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    updateOpen();
    const auto first = std::find_if(rows.cbegin(), rows.cend(),
                                    [](const DockRow* row) { return row->isEnabled(); });
    if (first != rows.cend())
        (*first)->setFocus();

    const int result = dialog->exec();
    if (!dialog)
        return {};
    const QStringList selected = result == QDialog::Accepted ? checkedIds(rows) : QStringList();
    delete dialog.data();
    return selected;
}

Layout loadLayout(const QString& file)
{
    if (file.isEmpty() || !QFileInfo(file).isFile())
        return {};
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = input.read(kMaxFileBytes + 1);
    if (input.error() != QFileDevice::NoError || bytes.size() > kMaxFileBytes)
        return {};

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return {};
    const QJsonObject root = document.object();
    const QJsonValue ids = root.value("ids"_L1);
    const QJsonValue state = root.value("state"_L1);
    const QJsonValue rect = root.value("rect"_L1);
    if (toInteger(root.value("version"_L1)) != qint64(kVersion) || !ids.isArray()
        || !state.isString() || !rect.isArray())
        return {};

    Layout layout;
    const QJsonArray idArray = ids.toArray();
    if (idArray.size() > kMaxIds)
        return {};
    for (const QJsonValue id : idArray) {
        if (!id.isString())
            return {};
        layout.ids.append(id.toString());
    }
    if (!validIds(layout.ids))
        return {};

    const auto decoded = QByteArray::fromBase64Encoding(
        state.toString().toLatin1(), QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
    if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok
        || decoded.decoded.size() > kMaxStateBytes)
        return {};
    layout.state = decoded.decoded;
    const auto checksum = QCryptographicHash::hash(layout.state, QCryptographicHash::Sha256).toHex();
    if (root.value("checksum"_L1).toString() != QString::fromLatin1(checksum))
        return {};

    const QJsonArray rectArray = rect.toArray();
    if (rectArray.size() != 4)
        return {};
    const auto x = toInteger(rectArray.at(0));
    const auto y = toInteger(rectArray.at(1));
    const auto w = toInteger(rectArray.at(2));
    const auto h = toInteger(rectArray.at(3));
    if (!x || !y || !w || !h || !storableBox({*x, *y, *w, *h}))
        return {};
    layout.rect = QRect(int(*x), int(*y), int(*w), int(*h));
    // Optional in version 1: files from earlier builds do not have it.
    layout.reopen = root.value("reopen"_L1).toBool(false);
    layout.restoring = root.value("restoring"_L1).toBool(false);
    return layout;
}

bool saveLayout(const QString& file, const Layout& layout)
{
    const Box box = toBox(layout.rect);
    if (file.isEmpty() || !validIds(layout.ids) || layout.state.size() > kMaxStateBytes
        || !storableBox(box))
        return false;

    const QJsonObject root{
        {u"version"_s, kVersion},
        {u"ids"_s, QJsonArray::fromStringList(layout.ids)},
        {u"checksum"_s, QString::fromLatin1(
            QCryptographicHash::hash(layout.state, QCryptographicHash::Sha256).toHex())},
        {u"state"_s, QString::fromLatin1(layout.state.toBase64())},
        {u"rect"_s, QJsonArray{box.x, box.y, box.w, box.h}},
        {u"reopen"_s, layout.reopen},
        {u"restoring"_s, layout.restoring},
    };
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > kMaxFileBytes || !QDir().mkpath(QFileInfo(file).absolutePath()))
        return false;

    // An uncommitted QSaveFile leaves any existing file untouched.
    QSaveFile output(file);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size()
        && output.commit();
}

// All rectangles are in Qt logical coordinates, so mixed-DPI screens need no scaling here.
// The result is client geometry with room for the title bar reserved above it.
QRect fitWindow(QRect requested, const QList<QRect>& screens, QRect fallback)
{
    Box window = toBox(requested);
    const bool usable = validBox(window);
    if (!usable)
        window = {0, 0, kDefaultWidth, kDefaultHeight};

    std::optional<Box> firstScreen;
    std::optional<Box> bestScreen;
    qint64 bestArea = 0;
    for (const QRect& rect : screens) {
        const Box screen = toBox(rect);
        if (!validBox(screen))
            continue;
        if (!firstScreen)
            firstScreen = screen;
        const qint64 area = usable ? overlapArea(window, screen) : 0;
        if (area > bestArea) {
            bestArea = area;
            bestScreen = screen;
        }
    }

    Box target = toBox(fallback);
    if (bestScreen)
        target = *bestScreen;
    else if (!validBox(target))
        target = firstScreen.value_or(Box{0, 0, 1280, 800});

    const qint64 margin = std::min(kTitlebarMargin, target.h - 1);
    target.y += margin;
    target.h -= margin;

    const qint64 w = std::clamp(window.w, std::min(kMinWidth, target.w), target.w);
    const qint64 h = std::clamp(window.h, std::min(kMinHeight, target.h), target.h);
    const qint64 x = bestScreen ? std::clamp(window.x, target.x, target.x + target.w - w)
                                : target.x + (target.w - w) / 2;
    const qint64 y = bestScreen ? std::clamp(window.y, target.y, target.y + target.h - h)
                                : target.y + (target.h - h) / 2;
    return QRect(int(x), int(y), int(w), int(h));
}

} // namespace odw
