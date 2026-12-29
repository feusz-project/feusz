# SPDX-License-Identifier: GPL-3.0-or-later
"""Pages of the manual for each type of widget and its settings, written
from spec/ into docs/widgets (not in git) before Sphinx reads them.

merged() is Spec::addExtensions() (src/core/spec.cpp) in Python;
tests/python/test_pymodule.py compares its settings with Feusz' own."""

import copy
import json
from pathlib import Path

TOP = Path(__file__).resolve().parents[2]


def _value(v):
    """A value of the spec, which writes {"tuple": [...]} and
    {"float": "0.5"} for what JSON does not have."""
    if isinstance(v, list):
        return [_value(i) for i in v]
    if isinstance(v, dict):
        if set(v) == {"tuple"}:
            return tuple(_value(i) for i in v["tuple"])
        if set(v) == {"float"}:
            return float(v["float"])
        return {k: _value(i) for k, i in v.items()}
    return v


def _place(items, path):
    """The list that holds `path` ("Group/setting") and its index."""
    *groups, name = path.split("/")
    for g in groups:
        items = next(i for i in items if i["kind"] != "setting" and i["name"] == g)["items"]
    if not name:
        return items, -1
    return items, next(n for n, i in enumerate(items) if i["name"] == name)


def _insert(items, rule):
    within, at = _place(items, rule["after"])
    added = copy.deepcopy(rule["items"])
    for i in added:
        i["feusz"] = True
    within[at + 1:at + 1] = added


def merged():
    """The types of widgets, Veusz' with Feusz' own settings."""
    spec, own = (json.loads((TOP / "spec" / name).read_text(encoding="utf-8"))
                 for name in ("veusz-4.2.1.json", "feusz-extensions.json"))
    widgets = spec["widgets"]
    for name, w in own["newWidgets"].items():
        widgets[name] = dict(w, feusz=True)
        if w["isplotter"]:  # (its default style)
            sheet = next(i for i in spec["root_settings"]["items"] if i["name"] == "StyleSheet")
            items = [dict(i, feusz=True) for i in copy.deepcopy(w["settings"]["items"])
                     if i["name"] not in ("dataScope", "Color")]
            sheet["items"].append({"kind": "settings", "name": name, "usertext": name,
                                   "class": w["settings"]["class"], "items": items})
    for name, rules in own["widgets"].items():
        items = widgets[name]["settings"]["items"]
        for rule in rules:
            if "items" in rule:
                _insert(items, rule)
                continue
            within, at = _place(items, rule["setting"])
            setting = within[at]
            if rule.get("hide"):
                setting["hidden"] = True
            if "usertext" in rule:
                setting["usertext"] = rule["usertext"]
            if "addChoices" in rule:
                setting["vallist"] = [*_value(setting["vallist"]), *rule["addChoices"]]

    def visit(items):
        for i in items:
            if i["kind"] == "setting":
                continue
            visit(i["items"])
            for rule in own["groups"].get(i["class"], ()):
                _insert(i["items"], rule)
    for w in widgets.values():
        visit(w["settings"]["items"])
    # (what the document itself has)
    for rule in own["root"]:
        _insert(spec["root_settings"]["items"], rule)
    widgets["document"]["settings"] = spec["root_settings"]
    return widgets


def _cell(text):
    for c in "\\|*_<>[]`$":
        text = text.replace(c, "\\" + c)
    return " ".join(text.split())


def _code(text):
    text = " ".join(str(text).split()).replace("|", "\\|")
    return f"`` {text} ``" if "`" in text else f"`{text}`"


def _default(setting):
    value = _value(setting.get("default"))
    if isinstance(value, dict) and "ref" in value:
        shown = setting.get("uitext")
        return "as the style sheet" + (f": {_code(shown)}" if shown else "")
    if value in ("", None, [], {}):
        return ""
    return _code(repr(value))


# types whose values are the same everywhere: listed once, in the index
SHARED = ("line-style", "marker", "arrow", "fill-style", "fill-style-ext", "errorbar-style")


def _values(setting):
    return ", ".join(_code(repr(v)) for v in _value(setting["vallist"]))


def _all_settings(items):
    for i in items:
        if i["kind"] == "setting":
            yield i
        else:
            yield from _all_settings(i["items"])


def _table(items):
    lines = ["| Setting | In the window | Type | Default | |", "|---|---|---|---|---|"]
    for i in items:
        if i["kind"] != "setting" or i.get("hidden"):
            continue
        about = _cell(i.get("descr") or "")
        if i.get("feusz") and "(Feusz)" not in about:
            about += " (Feusz)"
        kind = i["typename"]
        if i.get("vallist") and kind not in SHARED:
            about = (about.rstrip(".") + ". " if about else "") + (
                f"{'One of' if kind == 'choice' else 'Such as'} {_values(i)}.")
        if kind in SHARED:
            kind = f"[{kind}](index.md#{kind})"
        lines.append(f"| `{i['name']}` | {_cell(i.get('usertext') or '')} | {kind} | "
                     f"{_default(i)} | {about.strip()} |")
    return lines if len(lines) > 2 else []


def _groups(items, path=""):
    for i in items:
        if i["kind"] == "setting":
            continue
        name = path + i["name"]
        table = _table(i["items"])
        if table:
            title = i.get("usertext") or i["name"]
            yield from ["", f"## {_cell(title)}: `{name}/`", "", *table]
        yield from _groups(i["items"], name + "/")


def _links(names):
    return ", ".join(f"[{n}]({n}.md)" for n in sorted(names))


def pages():
    """{file name: text}."""
    widgets = {n: w for n, w in merged().items() if n != "generic"}
    out = {}
    for name, w in widgets.items():
        holds = [n for n, o in widgets.items() if name in o["allowedparents"]]
        lines = [f"# {name}", ""]
        if w.get("description"):
            lines += [_cell(w["description"].rstrip(".")) + ".", ""]
        if w["allowedparents"]:
            lines += [f"Goes in: {_links(w['allowedparents'])}.", ""]
        if holds:
            lines += [f"Can hold: {_links(holds)}.", ""]
        lines += [*_table(w["settings"]["items"]), *_groups(w["settings"]["items"]), ""]
        out[name + ".md"] = "\n".join(lines)
    listed = sorted(widgets)
    shared = {i["typename"]: _values(i) for w in widgets.values()
              for i in _all_settings(w["settings"]["items"]) if i["typename"] in SHARED}
    out["index.md"] = "\n".join([
        "# Widgets and their settings", "",
        "Everything in a figure is a widget, and what it looks like is in its settings. The",
        "window shows them as properties and formatting; commands name them by their paths:", "",
        "```python", "Set('/page1/graph1/x/label', 'Time (s)')",
        "Set('/page1/graph1/xy1/PlotLine/color', 'red')", "```", "",
        "This list is made from the one Feusz itself uses. Settings marked (Feusz) are not in",
        "Veusz.", "", "| Widget | |", "|---|---|",
        *(f"| [{n}]({n}.md) | {_cell(widgets[n].get('description') or 'The document itself')} |"
          for n in listed), "",
        "## Values of some types", "",
        *(line for t in SHARED for line in (f"### {t}", "", shared[t] + ".", "")),
        "```{toctree}", ":hidden:", "", *listed, "```", ""])
    return out


def write(app):
    folder = Path(app.srcdir) / "widgets"
    folder.mkdir(exist_ok=True)
    texts = pages()
    for old in folder.glob("*.md"):
        if old.name not in texts:
            old.unlink()
    for name, text in texts.items():
        file = folder / name
        # (not touched if the same: Sphinx reads only what changed)
        if not file.exists() or file.read_text(encoding="utf-8") != text:
            file.write_text(text, encoding="utf-8", newline="\n")


def setup(app):
    app.connect("builder-inited", write)
    return {"parallel_read_safe": True}
