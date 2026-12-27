// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QTreeView>

#include <optional>

namespace feusz::app {

// The widget tree. (Feusz) An eye at the left of each row shows or hides
// its widget, in place of the model's check box: the check state stays the
// model's, for the keyboard and for screen readers. The eyes keep to the
// left edge of the view, also when the rows are wider and it scrolls.
class WidgetTreeView final : public QTreeView {
    Q_OBJECT

public:
    explicit WidgetTreeView(QWidget* parent = nullptr);

    // Scrolling to a row is up and down only. Qt also scrolls sideways to
    // the row's indent, which a click does after the double-click interval,
    // sliding the tree's top levels out of sight.
    void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override;
    // the eyes' column first, the names after it (once the model is set)
    void arrangeColumns();
    // where the eye of the row of `index` is clicked; empty if it has none
    QRect eyeRect(const QModelIndex& index) const;
    // how wide the eyes' column is
    static constexpr int kEyeColumn = 24;

signals:
    // the eye of this row clicked, or Space pressed on it
    void visibilityToggled(const QModelIndex& index);

protected:
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override;
    bool viewportEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // the row (its first column) whose eye is at `pos`; invalid if none
    QModelIndex eyeAt(const QPoint& pos) const;
    std::optional<QPoint> m_mouse;   // over the eyes
    QPersistentModelIndex m_pressed; // the eye pressed, until released
};

} // namespace feusz::app
