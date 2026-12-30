// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/documentfont.h"

#include "core/binding.h"
#include "core/document.h"
#include "core/operations.h"
#include "core/setting.h"
#include "core/widget.h"

#include <functional>
#include <set>

namespace feusz {

DocumentFonts documentFonts(const Document& doc) {
    DocumentFonts out;
    std::set<const Setting*> bound;
    for (const Widget* b : binding::bindings(doc))
        for (const Setting* s : binding::targets(doc, *b))
            bound.insert(s);
    const std::function<void(const Widget&)> look = [&](const Widget& w) {
        w.settings().forEachSetting([&](const Setting* s) {
            const QString path = s->path();
            if (path == kDocumentFont) {
                out.font = s->value().toString();
            } else if (s->spec().cls == QLatin1String("FontFamily")) {
                // (one as the default is now would not follow it either)
                if (s->hasExplicitState())
                    (bound.count(s) ? out.bound : out.own) << path;
            } else if (s->state().value &&
                       s->state().value->toString().contains(QLatin1String("\\font{"))) {
                out.labels << path;
            }
        });
        for (const auto& child : w.children())
            look(*child);
    };
    look(*doc.root());
    return out;
}

std::unique_ptr<Operation> documentFontOperation(const Document& doc, const QString& font) {
    const DocumentFonts now = documentFonts(doc);
    if (now.font == font && now.own.isEmpty())
        return nullptr;
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("change font of document"));
    if (now.font != font)
        op->add(OperationSettingSet::value(kDocumentFont, font));
    for (const QString& path : now.own)
        op->add(OperationSettingSet::reset(path));
    return op;
}

} // namespace feusz
