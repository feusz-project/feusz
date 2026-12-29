# SPDX-License-Identifier: GPL-3.0-or-later
"""The data and the figure of a document as nested dicts::

    from feusz import Column, Expression, Value

    doc.data["run1"] = {
        "T": Value(298.15, error=0.5, unit="K"),
        "time": Column([0, 1, 2], quantity="Time", unit="s"),
        "rate": Column(Expression("1 / (time + 1)")),
    }
    doc.data["run1"]["T"].unit            # 'K'
    doc.data["run1/T"].value = 300
    doc.data["run2"] = doc.data["run1"]   # a copy
    doc.figure["page1/graph1/xy1"]["MarkerFill/color"] = "red"

They behave as dicts, but are views: what is read and changed is the document,
and what refers to it follows. `Value`, `Column` and the others alone describe
something to put there, by the names a saved document (.fsz) has for them."""

import datetime
import math
from collections.abc import Mapping, MutableMapping

_DATE_ZERO = datetime.datetime(2009, 1, 1)


class _Description:
    """Something to put in a document."""
    _shown = ()

    def __repr__(self):
        given = ["%s=%r" % (n, getattr(self, n)) for n in self._shown
                 if getattr(self, n) not in (None, "", {}, [])]
        return "%s(%s)" % (type(self).__name__, ", ".join(given))


class Expression(_Description):
    """A formula, where a value would be: Expression('T - 273.15')."""
    _shown = ("text",)

    def __init__(self, text):
        if not isinstance(text, str):
            raise TypeError("an expression is a text, not %r" % (text,))
        self.text = text


class Reference(_Description):
    """A setting that follows another: Reference('/page1/graph1/x/Line/color')."""
    _shown = ("path",)

    def __init__(self, path):
        self.path = path


class Value(_Description):
    """One value: a number with an error, a text, a date (a datetime, or a text
    with type='date'), or an Expression. `format` is how labels show it."""
    _shown = ("value", "error", "unit", "format", "type")

    def __init__(self, value, error=None, unit="", format="", type=None):
        if type is None:
            type = ("text" if isinstance(value, str) else
                    "date" if isinstance(value, datetime.date) else "number")
        if type not in ("number", "text", "date"):
            raise ValueError("the type of a value is 'number', 'text' or 'date', not %r" % (type,))
        if isinstance(value, datetime.date):
            value = value.isoformat()
        self.value, self.error, self.unit, self.format, self.type = value, error, unit, format, type

    def _put(self, doc, path):
        value = self.value
        if type(value) is str and self.type == "number":
            raise TypeError("a number is needed for '%s', not a text. For a formula use "
                            "Expression(%r)" % (path, value))
        doc.SetVariable(path, _plain(value), _plain(self.error), kind=self.type,
                        format=self.format)
        doc.SetDataAttributes(path, unit=self.unit)


class Column(_Description):
    """Values in a row: numbers, texts or datetimes, or an Expression of other
    columns. `error` is for both sides, `error_plus` and `error_minus` for one
    each. Columns with the same `rows` in a folder are about the same points."""
    _shown = ("values", "error", "error_plus", "error_minus", "quantity", "unit", "rows")

    def __init__(self, values, error=None, error_plus=None, error_minus=None, quantity="",
                 unit="", rows=""):
        self.values = values if isinstance(values, Expression) else _listed(values)
        self.error, self.error_plus, self.error_minus = (
            e if e is None or isinstance(e, Expression) else _listed(e)
            for e in (error, error_plus, error_minus))
        self.quantity, self.unit, self.rows = quantity, unit, rows
        errors = (self.error, self.error_minus, self.error_plus)
        if isinstance(self.values, Expression):
            if any(isinstance(e, list) for e in errors):
                raise TypeError("the errors of an Expression must be Expressions")
        elif any(isinstance(e, Expression) for e in errors):
            raise TypeError("the errors of values cannot be Expressions")
        elif self.kind() != "number" and any(e is not None for e in errors):
            raise TypeError("texts and dates have no errors")

    def kind(self):
        if isinstance(self.values, Expression) or not self.values:
            return "number"
        kinds = {"text" if isinstance(v, str) else
                 "date" if isinstance(v, datetime.date) else "number"
                 for v in self.values if v is not None}
        if len(kinds) > 1:
            raise TypeError("a column has numbers, texts or dates, not several of them")
        return kinds.pop() if kinds else "number"

    def _put(self, doc, path):
        errors = (self.error, self.error_minus, self.error_plus)
        kind = self.kind()
        if isinstance(self.values, Expression):
            doc.SetDataExpression(path, *(_plain(v) for v in (self.values, *errors)), linked=True)
        elif kind == "text":
            doc.SetDataText(path, ["" if v is None else v for v in self.values])
        elif kind == "date":
            doc._doc.call("SetDataDateTime", (path, [
                math.nan if v is None else
                (_datetime(v) - _DATE_ZERO).total_seconds() for v in self.values]), {})
        else:
            doc.SetData(path, [math.nan if v is None else v for v in self.values], *errors)
        doc.SetDataAttributes(path, quantity=self.quantity, unit=self.unit, rows=self.rows)


class Grid(_Description):
    """Values on a plane, a list of rows, or an Expression of other grids.
    `xrange` and `yrange` are the limits; `xedge`, `yedge`, `xcent` and `ycent`
    the edges or centres of its cells."""
    _shown = ("values", "xrange", "yrange", "xedge", "yedge", "xcent", "ycent", "quantity", "unit")

    def __init__(self, values, xrange=None, yrange=None, xedge=None, yedge=None, xcent=None,
                 ycent=None, quantity="", unit=""):
        self.values = values if isinstance(values, Expression) else _listed(values)
        self.xrange, self.yrange = xrange, yrange
        self.xedge, self.yedge, self.xcent, self.ycent = (
            None if v is None else _listed(v) for v in (xedge, yedge, xcent, ycent))
        self.quantity, self.unit = quantity, unit

    def _put(self, doc, path):
        if isinstance(self.values, Expression):
            doc.SetData2DExpression(path, self.values.text, linked=True)
        else:
            doc.SetData2D(path, self.values, xrange=self.xrange, yrange=self.yrange,
                          xedge=self.xedge, yedge=self.yedge, xcent=self.xcent, ycent=self.ycent)
        doc.SetDataAttributes(path, quantity=self.quantity, unit=self.unit)


class Array(_Description):
    """Values in more than two dimensions: lists in lists, or an array."""
    _shown = ("values", "quantity", "unit")

    def __init__(self, values, quantity="", unit=""):
        self.values, self.quantity, self.unit = _listed(values), quantity, unit

    def _put(self, doc, path):
        doc.SetDataND(path, self.values)
        doc.SetDataAttributes(path, quantity=self.quantity, unit=self.unit)


class Function(_Description):
    """A function: Function('A*exp(-k*t)', over=['t'], params={'A': 1, 'k': 0.1}).
    The arguments are those of the command SetFunction."""
    _shown = ("expr", "over", "params", "domain", "implicit", "format")

    def __init__(self, expr, over=None, params=None, domain=None, implicit=False, format=""):
        self.expr, self.over, self.params, self.domain = expr, over, params, domain
        self.implicit, self.format = implicit, format

    def _put(self, doc, path):
        doc.SetFunction(path, self.expr, over=self.over,
                        params={k: _plain(v) for k, v in (self.params or {}).items()},
                        domain=self.domain, implicit=self.implicit, format=self.format)


class Widget(_Description):
    """A part of the figure: Widget('xy', {'xData': 'time'}, items={}). Settings
    are in dicts by their groups, or have paths as names; `items` are the
    widgets in it."""
    _shown = ("type", "settings", "items")

    def __init__(self, type, settings=None, items=None):
        self.type, self.settings, self.items = type, dict(settings or {}), dict(items or {})


def _plain(value):
    return value.text if isinstance(value, Expression) else value


def _listed(values):
    if hasattr(values, "dtype") and values.dtype.kind == "M":
        values = values.astype("datetime64[us]")
    if hasattr(values, "tolist"):
        values = values.tolist()
    if isinstance(values, (str, bytes, Mapping)) or not hasattr(values, "__iter__"):
        raise TypeError("a list of values is needed, not %r" % (values,))
    return list(values)


def _datetime(value):
    if isinstance(value, datetime.datetime):
        return value
    return datetime.datetime(value.year, value.month, value.day)


def _described(value):
    """What `value` puts in the data: a description, a view or a dict of them."""
    if isinstance(value, Folder):
        return value
    if isinstance(value, Mapping):
        out = {}
        for name, item in value.items():
            if not isinstance(name, str) or not name.strip("/"):
                raise TypeError("a name in the data is a text, not %r" % (name,))
            out[name] = _described(item)
        return out
    if hasattr(value, "_put") or isinstance(value, Item):
        return value
    if isinstance(value, _Description):
        if isinstance(value, Expression):
            return Value(value)
        raise TypeError("%s() cannot be put in the data" % type(value).__name__)
    if isinstance(value, datetime.date) or not hasattr(value, "__iter__") or isinstance(value, str):
        return Value(value)
    values = _listed(value)
    deep, inner = 0, values
    while isinstance(inner, (list, tuple)) and inner:
        deep, inner = deep + 1, inner[0]
    return Column(values) if deep <= 1 else Grid(values) if deep == 2 else Array(values)


class Item:
    """One thing in the data, as it is in the document now."""

    def __init__(self, doc, path):
        self._document, self.path = doc, path

    def _entry(self):
        entry = self._document._doc.entry(self.path)
        if entry is None:
            raise KeyError(self.path)
        return entry

    @property
    def name(self):
        return self.path.rpartition("/")[2]

    @property
    def kind(self):
        """'value', 'column', 'grid', 'array' or 'function'"""
        return self._entry()["kind"]

    def _set(self, what, value):
        self._document.SetDataAttributes(self.path, **{what: value})

    unit = property(lambda self: self._entry()["unit"],
                    lambda self, v: self._set("unit", v), doc="The unit")
    quantity = property(lambda self: self._entry()["quantity"],
                        lambda self, v: self._set("quantity", v), doc="What it measures")
    rows = property(lambda self: self._entry()["rows"],
                    lambda self, v: self._set("rows", v),
                    doc="The name columns share that are about the same points")

    @property
    def value(self):
        """The value there is now, also that of an expression."""
        if self.kind != "value":
            raise AttributeError("'%s' is a %s: it has no 'value'" % (self.path, self.kind))
        return self._document.GetVariable(self.path)

    @value.setter
    def value(self, value):
        entry = self._entry()
        if entry["kind"] != "value":
            raise AttributeError("'%s' is a %s: it has no 'value'" % (self.path, entry["kind"]))
        new = Value(value)
        new.unit, new.format = entry["unit"], entry["format"]
        new.error = entry["error"] or None
        if new.type != "number":
            new.error = None
        new._put(self._document, self.path)

    @property
    def text(self):
        """A value as labels show it, or the expression of a function."""
        entry = self._entry()
        if entry["kind"] == "function":
            return entry["expr"]
        return self._document.GetVariable(self.path, "text")

    @property
    def expression(self):
        """What a value is calculated from, or None."""
        entry = self._entry()
        return entry.get("expression")

    @property
    def values(self):
        """The values of a column, grid or array, in lists."""
        if self.kind in ("value", "function"):
            raise AttributeError("'%s' is a %s: it has no 'values'" % (self.path, self.kind))
        return self._parts()[0]

    @values.setter
    def values(self, values):
        entry = self._entry()
        make = {"column": Column, "grid": Grid, "array": Array}.get(entry["kind"])
        if make is None:
            raise AttributeError("'%s' is a %s: it has no 'values'" % (self.path, entry["kind"]))
        new = make(values)
        for what in ("quantity", "unit", "rows"):
            if hasattr(new, what):
                setattr(new, what, entry[what])
        new._put(self._document, self.path)

    def _parts(self):
        data = self._document.GetData(self.path)
        return data if isinstance(data, tuple) else (data, None, None, None)

    @property
    def error(self):
        """The error of a value or column, or None."""
        kind = self.kind
        if kind == "value":
            return self._document.GetVariable(self.path, "error")
        return self._parts()[1] if kind == "column" else None

    @property
    def error_minus(self):
        return self._parts()[2] if self.kind == "column" else None

    @property
    def error_plus(self):
        return self._parts()[3] if self.kind == "column" else None

    def describe(self):
        """It as something to put elsewhere, with the values it has now."""
        entry = self._entry()
        kind = entry["kind"]
        if kind == "value":
            return Value(self.value, self.error, entry["unit"], entry["format"], entry["type"])
        if kind == "function":
            return Function(entry["expr"], entry["over"],
                            {k: Expression(v) for k, v in entry["params"].items()},
                            entry["domain"], entry["implicit"], entry["format"])
        common = {"quantity": entry["quantity"], "unit": entry["unit"]}
        data = self._parts()
        if kind == "column":
            return Column(data[0], data[1], data[3], data[2], rows=entry["rows"], **common)
        if kind == "grid":
            return Grid(data[0], **entry["coordinates"], **common)
        return Array(data[0], **common)

    def __eq__(self, other):
        return (isinstance(other, Item) and other._document is self._document and
                other.path == self.path)

    def __hash__(self):
        return hash((id(self._document), self.path))

    def __repr__(self):
        return "<%s '/%s'>" % (self.kind, self.path)


class Folder(MutableMapping):
    """A folder of the data, or an operation with its results: a dict of what
    is in it, in its order. Names can be paths: data['run1/time']."""

    def __init__(self, doc, path=""):
        self._document, self.path = doc, path

    def _path(self, name):
        if not isinstance(name, str) or not name.strip("/"):
            raise KeyError(name)
        name = name.strip("/")
        return self.path + "/" + name if self.path else name

    @property
    def kind(self):
        """'folder', 'operation' or 'rule' (which makes operations in folders)"""
        return self._document._doc.entry(self.path)["kind"] if self.path else "folder"

    def __getitem__(self, name):
        path = self._path(name)
        entry = self._document._doc.entry(path)
        if entry is None:
            raise KeyError(name)
        return (Folder if entry["kind"] in ("folder", "operation", "rule") else Item)(self._document, path)

    def __contains__(self, name):
        try:
            return self._document._doc.entry(self._path(name)) is not None
        except KeyError:
            return False

    def __iter__(self):
        return iter(self._document._doc.children(self.path))

    def __len__(self):
        return len(self._document._doc.children(self.path))

    def __setitem__(self, name, value):
        try:
            path = self._path(name)
        except KeyError:
            raise TypeError("a name in the data is a text, not %r" % (name,)) from None
        value = _described(value)
        if isinstance(value, (Folder, Item)):
            if value._document is self._document:
                self._copy(value.path, path)
                return
            value = value.describe()
        doc, there = self._document, self._document._doc.entry(path)
        # (a thing of the same kind is replaced where it is)
        kinds = {Value: "value", Column: "column", Grid: "grid", Array: "array",
                 Function: "function"}
        if there and there["kind"] != kinds.get(type(value)):
            doc.RemoveData(path)
        if isinstance(value, dict):
            doc.AddFolder(path)
            for key, item in value.items():
                Folder(doc, path)[key] = item
        else:
            value._put(doc, path)

    def _copy(self, source, path):
        if source == path:
            return
        if not source or path.startswith(source + "/") or source.startswith(path + "/"):
            raise ValueError("a folder cannot be copied into itself")
        if self._document._doc.entry(path) is not None:
            self._document.RemoveData(path)
        self._document.CopyData(source, path)

    def __delitem__(self, name):
        path = self._path(name)
        if self._document._doc.entry(path) is None:
            raise KeyError(name)
        self._document.RemoveData(path)

    def describe(self):
        """What is in it as a dict to put elsewhere, with the values it has now."""
        return {name: self[name].describe() for name in self}

    def copy(self):
        """A dict of what is in it now, not changed with the document.
        `data['b'] = data['a']` copies all of it, with its formulas."""
        return self.describe()

    def __eq__(self, other):
        return (isinstance(other, Folder) and other._document is self._document and
                other.path == self.path)

    def __hash__(self):
        return hash((id(self._document), self.path))

    def __repr__(self):
        return "<%s '/%s': %s>" % (self.kind, self.path, ", ".join(self) or "empty")


class Settings(MutableMapping):
    """A group of settings of a widget: a dict of its settings and groups."""

    def __init__(self, doc, path):
        self._document, self.path = doc, path

    def _path(self, name):
        if not isinstance(name, str) or not name.strip("/"):
            raise KeyError(name)
        return self.path.rstrip("/") + "/" + name.strip("/")

    def _type(self, path):
        try:
            return self._document.NodeType(path)
        except RuntimeError:
            return None

    def __getitem__(self, name):
        path = self._path(name)
        kind = self._type(path)
        if kind is None:
            raise KeyError(name)
        if kind == "setting":
            return self._document.Get(path)
        return (WidgetView if kind == "widget" else Settings)(self._document, path)

    def __setitem__(self, name, value):
        path = self._path(name)
        if isinstance(value, Widget):
            self._add(path, value)
        elif isinstance(value, Mapping):
            for key, item in value.items():
                Settings(self._document, path)[key] = item
        elif isinstance(value, Expression):
            self._document.SetToExpression(path, value.text)
        elif isinstance(value, Reference):
            self._document.SetToReference(path, value.path)
        elif self._type(path) != "setting":
            raise KeyError(name)
        else:
            self._document.Set(path, value)

    def _add(self, path, widget):
        doc = self._document
        parent, _, own = path.rpartition("/")
        if self._type(path) == "widget":
            raise ValueError("there is a widget '%s' already" % path)
        doc.Add(widget.type, name=own, autoadd=False, widget=parent or "/")
        try:
            for key, item in widget.items.items():
                if not isinstance(item, Widget):
                    raise TypeError("the items of a widget are Widgets, not %r" % (item,))
                self._add(path + "/" + key, item)
            for key, item in widget.settings.items():
                Settings(doc, path)[key] = item
        except Exception:
            doc.Remove(path)
            raise

    def __delitem__(self, name):
        """A setting gets its default value, a widget is removed."""
        path = self._path(name)
        kind = self._type(path)
        if kind is None:
            raise KeyError(name)
        if kind == "widget":
            self._document.Remove(path)
        elif kind == "setting":
            self._document.SetToDefault(path)
        else:
            for key in list(Settings(self._document, path)):
                del Settings(self._document, path)[key]

    def _names(self):
        return [n for kind in ("setting", "settinggroup")
                for n in self._document.NodeChildren(self.path, types=kind)]

    def __iter__(self):
        return iter(self._names())

    def __len__(self):
        return len(self._names())

    def __repr__(self):
        return "<settings of '%s'>" % self.path


class WidgetView(Settings):
    """A widget of the figure: a dict of the widgets in it. Its settings are
    there by their names too, as widget['MarkerFill/color']."""

    @property
    def type(self):
        return self._document.WidgetType(self.path)

    @property
    def settings(self):
        """Its settings and groups, as a dict."""
        return Settings(self._document, self.path)

    def _names(self):
        return list(self._document.GetChildren(self.path))

    def __repr__(self):
        return "<%s '%s': %s>" % (self.type, self.path, ", ".join(self) or "empty")
