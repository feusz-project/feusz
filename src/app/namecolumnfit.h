// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHeaderView>
#include <QObject>
#include <QTreeView>

#include <utility>

namespace feusz::app {

// (Feusz, Veusz #430) the first column of a tree, the names, dragged wider
// or narrower by the user; until they do, it fits the names shown. The
// columns after it are what is left over, the view scrolling sideways
// when the names need more.
class NameColumnFit final : public QObject {
public:
    explicit NameColumnFit(QTreeView* view) : QObject(view), m_view(view) {
        QHeaderView* h = view->header();
        h->setSectionResizeMode(0, QHeaderView::Interactive);
        connect(h, &QHeaderView::sectionResized, this, [this](int logical, int, int) {
            if (logical != 0)
                return;
            if (!m_fitting)
                m_userSized = true;
            keepMinimum();
        });
    }

    // the column fitted to the names shown, unless the user sized it
    void fit() {
        if (m_userSized)
            return;
        m_fitting = true;
        m_view->resizeColumnToContents(0);
        m_fitting = false;
    }

    bool userSized() const { return m_userSized; }

    // the least width of the names (that of a header is for all columns)
    void setMinimum(int width) {
        m_minimum = width;
        keepMinimum();
    }

private:
    void keepMinimum() {
        if (m_view->columnWidth(0) >= m_minimum)
            return;
        const bool was = std::exchange(m_fitting, true);
        m_view->header()->resizeSection(0, m_minimum);
        m_fitting = was;
    }

    QTreeView* m_view;
    int m_minimum = 0;
    bool m_fitting = false;
    bool m_userSized = false;
};

} // namespace feusz::app
