// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgettreeview.h"

#include "icons.h"
#include "uicolors.h"
#include "widgettreemodel.h"

#include <QHeaderView>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolTip>

namespace feusz::app {

namespace {

constexpr int kEyeSize = 16;

// The rows without the model's check box, the types ending before the eyes
class RowDelegate final : public QStyledItemDelegate {
public:
    explicit RowDelegate(QTreeView* view) : QStyledItemDelegate(view), m_view(view) {}

    bool editorEvent(QEvent*, QAbstractItemModel*, const QStyleOptionViewItem&,
                     const QModelIndex&) override {
        return false; // (WidgetTreeView's)
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        option->features &= ~QStyleOptionViewItem::HasCheckIndicator;
        if (index.column() != 1)
            return;
        const int margin = m_view->style()->pixelMetric(QStyle::PM_FocusFrameHMargin) + 1;
        const int end = std::min(option->rect.right() + 1,
                                 m_view->viewport()->width() - WidgetTreeView::kEyeColumn);
        option->text = option->fontMetrics.elidedText(
            option->text, Qt::ElideRight, std::max(0, end - option->rect.left() - 2 * margin));
    }

private:
    QTreeView* m_view;
};

} // namespace

WidgetTreeView::WidgetTreeView(QWidget* parent) : QTreeView(parent) {
    setItemDelegate(new RowDelegate(this));
    viewport()->setMouseTracking(true);
    // (the eyes stay while the rows move under them)
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, viewport(),
            qOverload<>(&QWidget::update));
}

void WidgetTreeView::scrollTo(const QModelIndex& index, ScrollHint hint) {
    const int x = horizontalScrollBar()->value();
    QTreeView::scrollTo(index, hint);
    horizontalScrollBar()->setValue(x);
}

bool WidgetTreeView::overflows() const {
    return header()->length() > viewport()->width();
}

QRect WidgetTreeView::eyeRect(const QModelIndex& index) const {
    const QModelIndex first = index.siblingAtColumn(0);
    if (!(first.flags() & Qt::ItemIsUserCheckable))
        return {};
    const QRect row = visualRect(first);
    // (one inside a closed row has none)
    if (row.height() <= 0)
        return {};
    return {viewport()->width() - kEyeColumn, row.top(), kEyeColumn, row.height()};
}

QModelIndex WidgetTreeView::eyeAt(const QPoint& pos) const {
    if (pos.x() < viewport()->width() - kEyeColumn || pos.x() >= viewport()->width())
        return {};
    const QModelIndex i = indexAt({header()->sectionViewportPosition(0), pos.y()});
    return eyeRect(i).contains(pos) ? i.siblingAtColumn(0) : QModelIndex();
}

void WidgetTreeView::drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                             const QModelIndex& index) const {
    QTreeView::drawRow(painter, option, index);
    const bool selected = selectionModel()->isRowSelected(index.row(), index.parent());
    // (a row drawn in the highlight's colour, not Windows' pale grey)
    const bool onHighlight = selected && iconColor(QIcon::Selected) != iconColor(QIcon::Normal);
    const QRect column(viewport()->width() - kEyeColumn, option.rect.top(), kEyeColumn,
                       option.rect.height());
    if (overflows())
        painter->fillRect(column, palette().brush(onHighlight ? QPalette::Highlight : QPalette::Base));
    if (!(index.siblingAtColumn(0).flags() & Qt::ItemIsUserCheckable))
        return;
    const bool shown =
        index.siblingAtColumn(0).data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
    const bool inHidden = index.data(WidgetTreeModel::InHiddenRole).toBool();
    // What is hidden is what to notice; an eye that is open is the usual,
    // and one in a hidden widget tells only what showing that would do
    QColor color;
    if (m_mouse && column.contains(*m_mouse))
        color = onHighlight ? iconColor(QIcon::Selected) : accentColor();
    else if (onHighlight)
        color = textAtContrast(palette().color(QPalette::Highlight), iconColor(QIcon::Selected),
                               shown ? (inHidden ? 1.9 : 2.6) : (inHidden ? 3.2 : 21));
    else
        color = textAtContrast(palette().color(QPalette::Base), iconColor(QIcon::Normal),
                               shown ? (inHidden ? 1.9 : 3.0) : (inHidden ? 3.5 : 21));
    const QRect at(column.center().x() - kEyeSize / 2 + 1,
                   column.top() + (column.height() - kEyeSize) / 2, kEyeSize, kEyeSize);
    icon(shown ? QStringLiteral("feusz-eye") : QStringLiteral("feusz-eye-off"), color)
        .paint(painter, at);
}

bool WidgetTreeView::viewportEvent(QEvent* event) {
    const auto over = [this](std::optional<QPoint> pos) {
        if (!pos && !m_mouse)
            return;
        m_mouse = pos;
        viewport()->update(viewport()->width() - kEyeColumn, 0, kEyeColumn, viewport()->height());
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        const auto* e = static_cast<QMouseEvent*>(event);
        m_pressed = QPersistentModelIndex();
        if (e->button() != Qt::LeftButton)
            break;
        if (const QModelIndex i = eyeAt(e->position().toPoint()); i.isValid()) {
            // (the rows chosen stay so, and nothing is dragged)
            m_pressed = i;
            return true;
        }
        break;
    }
    case QEvent::MouseMove: {
        const auto* e = static_cast<QMouseEvent*>(event);
        const QPoint pos = e->position().toPoint();
        over(eyeAt(pos).isValid() ? std::optional(pos) : std::nullopt);
        if (m_pressed.isValid())
            return true;
        break;
    }
    case QEvent::MouseButtonRelease: {
        const auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() != Qt::LeftButton || !m_pressed.isValid())
            break;
        const QModelIndex pressed = m_pressed;
        m_pressed = QPersistentModelIndex();
        if (eyeAt(e->position().toPoint()) == pressed)
            emit visibilityToggled(pressed);
        return true;
    }
    case QEvent::Leave:
        over(std::nullopt);
        break;
    case QEvent::ToolTip: {
        const auto* e = static_cast<QHelpEvent*>(event);
        if (const QModelIndex i = eyeAt(e->pos()); i.isValid()) {
            QToolTip::showText(e->globalPos(), i.data(WidgetTreeModel::EyeTipRole).toString(),
                               viewport(), eyeRect(i));
            return true;
        }
        break;
    }
    default:
        break;
    }
    return QTreeView::viewportEvent(event);
}

void WidgetTreeView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
        const QModelIndex i = currentIndex().siblingAtColumn(0);
        if (i.flags() & Qt::ItemIsUserCheckable)
            emit visibilityToggled(i);
        return;
    }
    QTreeView::keyPressEvent(event);
}

} // namespace feusz::app
