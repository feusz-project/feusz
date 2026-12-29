// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/axistitle.h"

#include "core/datapath.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/expression.h"
#include "core/pyrepr.h"
#include "core/setting.h"
#include "core/widget.h"
#include "render/colorbar.h"
#include "render/plotters.h"
#include "render/style.h"
#include "render/text.h"

#include <QRegularExpression>

#include <functional>

namespace feusz::render {

namespace {

// The settings of `plot` that name the data it has on its axis `dim`
// ("xAxis", "yAxis" or "zAxis")
QStringList dataSettings(const Widget& plot, const QString& dim) {
    const QString type = plot.typeName();
    const QString data = dim.left(1) + QStringLiteral("Data");
    if (type == QLatin1String("xy") || type == QLatin1String("fit") ||
        type == QLatin1String("covariance") || type == QLatin1String("point3d") ||
        type == QLatin1String("volume3d"))
        return {data};
    const bool vertical = settingString(plot.settings(), QStringLiteral("direction"),
                                        QStringLiteral("vertical")) == QLatin1String("vertical");
    const bool values = (dim == QLatin1String("yAxis")) == vertical;
    if (type == QLatin1String("bar")) {
        // (parts of a whole have not the unit of the data)
        if (values && settingString(plot.settings(), QStringLiteral("mode")) ==
                          QLatin1String("stacked-relative"))
            return {};
        return {values ? QStringLiteral("lengths") : QStringLiteral("posn")};
    }
    if (type == QLatin1String("boxplot"))
        return values ? QStringList{QStringLiteral("values"), QStringLiteral("median")}
                      : QStringList{QStringLiteral("posn")};
    if (type == QLatin1String("histo") && !values)
        return {QStringLiteral("data")};
    return {};
}

void addData(const Document& doc, const Widget& plot, const QString& setting, QStringList& out) {
    const Setting* s = plot.settings().setting(setting);
    if (!s)
        return;
    const ExpressionWidgetScope scope(plot);
    const QVariant value = s->value();
    QStringList names;
    QVariantList list;
    if (value.typeId() == QMetaType::QString)
        names << value.toString();
    else if (pySequence(value, &list))
        for (const QVariant& v : list)
            if (v.typeId() == QMetaType::QString) // (else a number)
                names << v.toString();
    for (const QString& name : names) {
        if (name.trimmed().isEmpty())
            continue;
        if (const QString key = doc.scopedKey(name.trimmed()); !key.isEmpty() && !out.contains(key))
            out << key;
    }
}

} // namespace

bool canHaveAxisTitle(const Widget& w) {
    return isAxisWidget(w) || w.typeName() == QLatin1String("axis3d") ||
           w.typeName() == QLatin1String("colorbar");
}

bool isAxisTitleCall(const QString& expr) {
    static const QRegularExpression re(QStringLiteral("^\\s*AXISTITLE\\s*\\(\\s*\\)\\s*$"));
    return re.match(expr).hasMatch();
}

QStringList dataOnAxis(const Document& doc, const Widget& axis) {
    QStringList out;
    if (axis.typeName() == QLatin1String("colorbar")) {
        const Widget* target = colorbarTarget(axis);
        if (target)
            addData(doc, *target,
                    target->typeName() == QLatin1String("image") ? QStringLiteral("data")
                                                                 : QStringLiteral("Color/points"),
                    out);
        return out;
    }
    if (!axis.parent() || !canHaveAxisTitle(axis))
        return out;
    const bool is3d = axis.typeName() == QLatin1String("axis3d");
    // (the axis a plot means is the nearest of the name around it)
    const std::function<void(const Widget&, bool)> look = [&](const Widget& in, bool own) {
        for (const auto& c : in.children()) {
            if (settingBool(c->settings(), QStringLiteral("hide")))
                continue;
            const bool shadowed =
                own && std::any_of(c->children().begin(), c->children().end(), [&](const auto& w) {
                    return w->name() == axis.name() && canHaveAxisTitle(*w);
                });
            if (!shadowed)
                look(*c, own);
            for (const char* dim : {"xAxis", "yAxis", "zAxis"}) {
                const QString name = QLatin1String(dim);
                if (!c->settings().setting(name) ||
                    settingString(c->settings(), name) != axis.name() ||
                    (is3d ? c->parent() != axis.parent()
                          : lookupAxis(*c, axis.name()) != &axis))
                    continue;
                for (const QString& s : dataSettings(*c, name))
                    addData(doc, *c, s, out);
            }
        }
    };
    look(*axis.parent(), true);
    return out;
}

QString withUnit(const Document& doc, const QString& quantity, const QString& unit) {
    if (unit.isEmpty())
        return quantity;
    const QString style = settingString(doc.root()->settings(), QStringLiteral("unitStyle"),
                                        QStringLiteral("parentheses"));
    if (style == QLatin1String("slash"))
        return quantity + QStringLiteral(" / ") +
               (unit.contains(QLatin1Char('/')) ? QLatin1Char('(') + unit + QLatin1Char(')')
                                                : unit);
    if (style == QLatin1String("brackets")) // (as text: "[" begins markup)
        return quantity + QStringLiteral(" \\[") + unit + QStringLiteral("\\]");
    return quantity + QStringLiteral(" (") + unit + QLatin1Char(')');
}

QString axisTitle(const Document& doc, const Widget& axis) {
    struct Item {
        QString quantity, unit;
        bool operator==(const Item&) const = default;
    };
    std::vector<Item> described, named;
    const auto add = [](std::vector<Item>& list, const Item& item) {
        if (std::find(list.begin(), list.end(), item) == list.end())
            list.push_back(item);
    };
    for (const QString& path : dataOnAxis(doc, axis)) {
        const DataAttributes a = doc.dataAttributes(path);
        const QString name = latexEscape(datapath::leafOf(path));
        if (a.quantity.isEmpty() && a.unit.isEmpty())
            add(named, {name, {}});
        else
            add(described, {a.quantity.isEmpty() ? name : a.quantity, a.unit});
    }
    const std::vector<Item>& items = described.empty() ? named : described;
    if (items.empty())
        return {};
    const bool same = std::all_of(items.begin(), items.end(),
                                  [&](const Item& i) { return i.unit == items.front().unit; });
    // (after "/" a unit would be taken as that of the last alone)
    const bool once = same && (items.front().unit.isEmpty() ||
                               settingString(doc.root()->settings(), QStringLiteral("unitStyle")) !=
                                   QLatin1String("slash"));
    QStringList out;
    for (const Item& i : items)
        out << (once ? i.quantity : withUnit(doc, i.quantity, i.unit));
    const QString all = out.join(QStringLiteral(", "));
    return once ? withUnit(doc, all, items.front().unit) : all;
}

} // namespace feusz::render
