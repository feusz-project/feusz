// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/covariance.h"

#include "render/axis.h"
#include "render/clip.h"
#include "render/plotters.h"
#include "render/style.h"

#include "core/document.h"
#include "core/setting.h"
#include "core/widget.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <vector>

namespace feusz::render {

namespace {

using Vec = std::vector<double>;

struct Ellipse {
    Vec x, y;
};

// Veusz Covariance._computeCovFromData(): the mean of the data and their
// covariance matrix {xx, xy, yy}
std::array<Vec, 5> covarianceOfData(const Vec& xs, const Vec& ys) {
    Vec x, y;
    for (size_t i = 0; i < std::min(xs.size(), ys.size()); ++i)
        if (std::isfinite(xs[i]) && std::isfinite(ys[i])) {
            x.push_back(xs[i]);
            y.push_back(ys[i]);
        }
    if (x.empty())
        return {};
    const double n = double(x.size());
    double mx = 0, my = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        mx += x[i] / n;
        my += y[i] / n;
    }
    double xx = 0, xy = 0, yy = 0;
    if (x.size() > 1)
        for (size_t i = 0; i < x.size(); ++i) {
            xx += (x[i] - mx) * (x[i] - mx) / (n - 1);
            xy += (x[i] - mx) * (y[i] - my) / (n - 1);
            yy += (y[i] - my) * (y[i] - my) / (n - 1);
        }
    return {Vec{mx}, Vec{my}, Vec{xx}, Vec{xy}, Vec{yy}};
}

// Veusz Covariance._computeEllipses(): empty if a setting has no data
std::vector<Ellipse> ellipses(const Document& doc, const Widget& w, bool& unknown) {
    const SettingsGroup& s = w.settings();
    std::array<std::optional<PlotData>, 6> data;
    static constexpr std::array names{"xData", "yData", "covxx", "covxy", "covyx", "covyy"};
    bool blank = true;
    for (size_t i = 0; i < names.size(); ++i) {
        const Setting* st = s.setting(QLatin1String(names[i]));
        data[i] = plotData(doc, st, unknown);
        if (i >= 2)
            blank = blank && (!st || st->value().toString().trimmed().isEmpty()) &&
                    (!st || st->value().typeId() == QMetaType::QString);
    }
    if (unknown || !data[0] || !data[1])
        return {};
    std::array<Vec, 5> v; // x, y, xx, xy, yy
    if (blank) {
        v = covarianceOfData(data[0]->data, data[1]->data);
    } else {
        for (const auto& d : data)
            if (!d)
                return {};
        // (a covariance matrix is symmetric: of two that differ, the mean)
        Vec xy = data[3]->data;
        xy.resize(std::min(xy.size(), data[4]->data.size()));
        for (size_t i = 0; i < xy.size(); ++i)
            xy[i] = 0.5 * (xy[i] + data[4]->data[i]);
        v = {data[0]->data, data[1]->data, data[2]->data, xy, data[5]->data};
    }
    size_t n = v[0].size();
    for (const Vec& d : v)
        n = std::min(n, d.size());

    const SettingsGroup* line = s.group(QStringLiteral("Line"));
    const int steps =
        line ? std::max(4, int(settingNumber(*line, QStringLiteral("steps"), 25))) : 25;
    std::vector<Ellipse> out;
    for (size_t i = 0; i < n; ++i) {
        const double xx = v[2][i], xy = v[3][i], yy = v[4][i];
        // the variances along the axes of the ellipse, and its angle
        const double mean = 0.5 * (xx + yy), half = std::hypot(0.5 * (xx - yy), xy);
        // (of a matrix without extent across, rounding may be below 0)
        const double low = mean - half;
        const double minor = low < 0 && low > -1e-12 * std::abs(mean) ? 0 : low;
        // (not a covariance matrix, or a missing value)
        if (!(minor >= 0) || !std::isfinite(mean + half) || !std::isfinite(v[0][i]) ||
            !std::isfinite(v[1][i]))
            continue;
        const double a = std::sqrt(mean + half), b = std::sqrt(minor);
        const double angle = 0.5 * std::atan2(2 * xy, xx - yy);
        Ellipse e;
        for (int k = 0; k < steps; ++k) {
            const double t = 2 * std::numbers::pi * k / steps;
            const double p = a * std::cos(t), q = b * std::sin(t);
            e.x.push_back(v[0][i] + p * std::cos(angle) - q * std::sin(angle));
            e.y.push_back(v[1][i] + p * std::sin(angle) + q * std::cos(angle));
        }
        out.push_back(std::move(e));
    }
    return out;
}

// (on a log axis Veusz keeps the ellipses above 0)
void clipLog(Vec& values) {
    for (double& v : values)
        v = std::clamp(v, 1e-99, 1e99);
}

} // namespace

bool covarianceRange(const Document& doc, const Widget& plotter, const QString& dep, bool logAxis,
                     std::array<double, 2>& range) {
    bool unknown = false;
    for (Ellipse& e : ellipses(doc, plotter, unknown)) {
        Vec& values = dep == QLatin1String("sx") ? e.x : e.y;
        if (logAxis)
            clipLog(values);
        const auto [lo, hi] = std::minmax_element(values.begin(), values.end());
        range[0] = std::min(range[0], *lo);
        range[1] = std::max(range[1], *hi);
    }
    return !unknown;
}

QString drawCovariance(const Context& ctx, DisplayList& out, const Widget& plotter, Axis& xa,
                       Axis& ya, const QRectF& posn) {
    bool unknown = false;
    std::vector<Ellipse> all = ellipses(ctx.document(), plotter, unknown);
    if (unknown)
        return QStringLiteral("covariance (data needs Python)");
    if (all.empty())
        return {};
    xa.updateLocation(posn);
    ya.updateLocation(posn);
    const SettingsGroup* line = plotter.settings().group(QStringLiteral("Line"));
    const SettingsGroup* fill = plotter.settings().group(QStringLiteral("Fill"));
    if (!line || !fill)
        return {};
    const std::optional<Stroke> pen = ctx.stroke(*line);
    const double pw = pen ? pen->width * 2 : 0;
    const QRectF lineclip = posn.adjusted(-pw, -pw, pw, pw);

    QPainterPath clip;
    clip.addRect(posn);
    out.beginClip(clip);
    for (Ellipse& e : all) {
        if (xa.log())
            clipLog(e.x);
        if (ya.log())
            clipLog(e.y);
        const Vec xp = xa.dataToPlotter(e.x), yp = ya.dataToPlotter(e.y);
        QPolygonF poly;
        for (size_t k = 0; k < xp.size(); ++k)
            if (std::isfinite(xp[k]) && std::isfinite(yp[k]))
                poly << QPointF(xp[k], yp[k]);
        if (poly.isEmpty())
            continue;
        QPainterPath path;
        path.addPolygon(clipPolygon(poly, lineclip));
        path.closeSubpath();
        ctx.fillPath(out, *fill, path, pen);
    }
    out.endClip();
    return {};
}

} // namespace feusz::render
