// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>

namespace feusz::app {

// For the destructor of a widget that its fields call: ~QWidget() hides a
// window, whose field then loses the focus and tells that it was edited,
// when what the widget has more than a QWidget is gone already. Nothing its
// children tell reaches `dying` after this.
inline void disconnectChildren(QObject* dying) {
    for (QObject* child : dying->findChildren<QObject*>())
        child->disconnect(dying);
}

} // namespace feusz::app
