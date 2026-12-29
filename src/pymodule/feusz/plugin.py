# SPDX-License-Identifier: GPL-3.0-or-later
"""What a Feusz plugin is written with::

    import feusz.plugin as fp

    @fp.reader("Foo spectrometer", extensions=[".foo"])
    def read_foo(file: fp.File, channel: fp.Integer("Channel", min=1) = 1):
        with file.open() as f:
            ...
        return {"wavelength": x, "counts": fp.Dataset(y, serr=e)}

The file begins with a comment block that gives the plugin's id, name and
version; see "Writing a plugin" in the manual.
"""

import datetime
import inspect
import math
import operator
import threading

__all__ = ["API", "Choice", "Data", "Data2D", "Data2DOut", "DatasetND", "Dataset", "Dataset2D",
           "DateDataset", "DateOut", "Error", "File", "Integer", "Number", "Switch", "Text",
           "TextData", "TextDataset", "TextList", "TextOut", "Value", "VariableOut", "operation",
           "reader", "warn"]

# The number of this interface: a plugin names the one it is written for
API = 1

# (dates are counted from here, as in Veusz)
_DATE_ZERO = datetime.datetime(2009, 1, 1)

# ImportFilePlugin()'s own arguments, which settings cannot be named as
_RESERVED = frozenset(("plugin", "filename", "linked", "encoding", "prefix", "suffix", "renames",
                       "tags", "saved"))

# What is being loaded or run in this thread: .readers, .operations and
# .warnings, lists
_now = threading.local()


class Error(Exception):
    """A problem to tell the user in your words: raise fp.Error("...")."""


def warn(message):
    """Tell the user something about what was read, without stopping."""
    messages = getattr(_now, "warnings", None)
    if messages is None:
        import warnings
        warnings.warn(str(message), stacklevel=2)
    else:
        messages.append(str(message))


class File:
    """The file to read: `path` is its full name, `encoding` that of its text
    as the user chose it. It can be given to what takes a file name, such as
    numpy.load(file)."""

    def __init__(self, path, encoding="utf_8"):
        self.path = path
        self.encoding = encoding

    def __fspath__(self):
        return self.path

    def __repr__(self):
        return "File(%r, %r)" % (self.path, self.encoding)

    def open(self, mode="r"):
        """The file as text in its encoding, or with mode "rb" as bytes."""
        if mode == "rb":
            return open(self.path, "rb")
        if mode not in ("r", "rt"):
            raise ValueError("a file is opened for reading only: mode 'r' or 'rb', not %r" %
                             (mode,))
        encoding = self.encoding or "utf_8"
        # (without a byte order mark, if there is one)
        if encoding.lower().replace("-", "_") in ("utf_8", "utf8", "u8"):
            encoding = "utf_8_sig"
        return open(self.path, "r", encoding=encoding)


# --------------------------------------------------------------------------
# Settings: annotations of a reader's parameters

class Setting:
    """One setting of a reader. `label` is shown beside it."""

    kind = ""

    def __init__(self, label):
        if not isinstance(label, str) or not label:
            raise TypeError("a setting needs a label, such as fp.%s(\"Channel\")" %
                            type(self).__name__)
        self.label = label

    def initial(self):
        """Its value if the parameter has no default."""
        raise NotImplementedError

    def check(self, value):
        """`value` as the reader gets it; raises ValueError."""
        raise NotImplementedError

    def options(self):
        """What a control for it needs to know."""
        return {}


class _Limited(Setting):
    def __init__(self, label, *, min=None, max=None):
        super().__init__(label)
        self.min = None if min is None else self._number(min)
        self.max = None if max is None else self._number(max)
        if self.min is not None and self.max is not None and self.min > self.max:
            raise ValueError("min is larger than max")

    def initial(self):
        v = self._number(0)
        if self.min is not None and v < self.min:
            v = self.min
        if self.max is not None and v > self.max:
            v = self.max
        return v

    def check(self, value):
        v = self._number(value)
        if self.min is not None and v < self.min:
            raise ValueError("%r is smaller than %r" % (v, self.min))
        if self.max is not None and v > self.max:
            raise ValueError("%r is larger than %r" % (v, self.max))
        return v

    def options(self):
        return {"min": self.min, "max": self.max}


class Integer(_Limited):
    """A whole number, within `min` and `max` if given."""

    kind = "integer"

    @staticmethod
    def _number(value):
        if isinstance(value, bool):
            raise ValueError("%r is not a whole number" % (value,))
        try:
            v = operator.index(value)
        except TypeError:
            raise ValueError("%r is not a whole number" % (value,)) from None
        if not -2**63 <= v < 2**63:
            raise ValueError("%r is too large" % (v,))
        return v


class Number(_Limited):
    """A number, within `min` and `max` if given."""

    kind = "number"

    @staticmethod
    def _number(value):
        if isinstance(value, (bool, str)):
            raise ValueError("%r is not a number" % (value,))
        try:
            v = float(value)
        except (TypeError, ValueError, OverflowError):
            raise ValueError("%r is not a number" % (value,)) from None
        if not math.isfinite(v):
            raise ValueError("%r is not a finite number" % (value,))
        return v


class Switch(Setting):
    """On or off."""

    kind = "switch"

    def initial(self):
        return False

    def check(self, value):
        # (numpy's too)
        if type(value).__name__ in ("bool", "bool_") or value in (0, 1):
            return bool(value)
        raise ValueError("%r is not True or False" % (value,))


class Choice(Setting):
    """One of `items`, texts."""

    kind = "choice"

    def __init__(self, label, items):
        super().__init__(label)
        self.items = list(items) if not isinstance(items, str) else []
        if not self.items or not all(isinstance(i, str) for i in self.items):
            raise TypeError("a Choice needs a list of texts to choose from")

    def initial(self):
        return self.items[0]

    def check(self, value):
        if value not in self.items:
            raise ValueError("%r is not one of %s" % (value, ", ".join(map(repr, self.items))))
        return value

    def options(self):
        return {"items": self.items}


class Text(Setting):
    """A text."""

    kind = "text"

    def initial(self):
        return ""

    def check(self, value):
        if not isinstance(value, str):
            raise ValueError("%r is not a text" % (value,))
        return value


class TextList(Setting):
    """Several texts, a tuple for the reader."""

    kind = "textlist"

    def initial(self):
        return ()

    def check(self, value):
        if isinstance(value, str) or not hasattr(value, "__iter__"):
            raise ValueError("%r is not a list of texts" % (value,))
        v = tuple(value)
        if not all(isinstance(i, str) for i in v):
            raise ValueError("%r is not a list of texts" % (value,))
        return v


class _Input(Setting):
    """A setting that names data of the document. The function gets the data."""

    result = ""

    def __init__(self, label, *, optional=False):
        super().__init__(label)
        self.optional = bool(optional)

    def initial(self):
        return ""

    def check(self, value):
        if value is None:
            return ""
        if not isinstance(value, str):
            raise ValueError("%r is not the name of a dataset" % (value,))
        return value

    def options(self):
        return {"optional": self.optional}


class Data(_Input):
    """A dataset of numbers, or an expression of datasets. The function gets a
    Dataset: `data` and, if there are any, `serr`, `perr` and `nerr` (the last
    are negative), as arrays that cannot be changed. With `optional` it is None
    if nothing was chosen."""

    kind, result = "data", "1d"


class Data2D(_Input):
    """A 2D dataset. The function gets a Dataset2D."""

    kind, result = "data2d", "2d"


class TextData(_Input):
    """A dataset of texts. The function gets a TextDataset."""

    kind, result = "textdata", "text"


# --------------------------------------------------------------------------
# Results. Each is given to Feusz as (kind, values): see runtime.cpp's
# pluginValues()

def _floats(values, what):
    import numpy as np
    if isinstance(values, np.ma.MaskedArray):
        values = values.astype(np.float64).filled(np.nan)
    a = np.asarray(values)
    if a.dtype.kind in "USMmc":
        raise ValueError("%s are not numbers but %s" % (what, a.dtype))
    try:
        return np.array(a, dtype=np.float64, order="C")
    except (TypeError, ValueError):
        raise ValueError("%s are not numbers" % what) from None


def _packed(a):
    return None if a is None else (a.tobytes(), list(a.shape))


def _column(values, what):
    a = _floats(values, what)
    if a.ndim != 1:
        raise ValueError("%s have %d dimensions, not 1" % (what, a.ndim))
    return a


def _label(text, what):
    if text is None:
        return ""
    if not isinstance(text, str):
        raise ValueError("the %s %r is not a text" % (what, text))
    return " ".join(text.split())


class _Described:
    """What has a quantity and a unit, for titles of axes and keys: text as in
    labels, such as "s^{-1}"."""

    def _describe(self, quantity, unit):
        self.quantity, self.unit = _label(quantity, "quantity"), _label(unit, "unit")


class Dataset(_Described):
    """Numbers in one dimension, with the sizes of their errors: `serr` for
    both sides, or `perr` and `nerr` for those above and below. `quantity`
    and `unit` tell what they are ("Temperature", "K")."""

    def __init__(self, data, serr=None, perr=None, nerr=None, *, quantity=None, unit=None):
        self._describe(quantity, unit)
        self.data = _column(data, "the values")

        def error(values, what):
            if values is None:
                return None
            a = _column(values, what)
            if len(a) != len(self.data):
                raise ValueError("there are %d values but %d of %s" %
                                 (len(self.data), len(a), what))
            return a

        import numpy as np
        self.serr = error(serr, "serr")
        self.perr = error(perr, "perr")
        self.nerr = error(nerr, "nerr")
        # (Feusz has those below as negative numbers)
        if self.nerr is not None:
            self.nerr = -np.abs(self.nerr)

    def _packed(self):
        return "1d", tuple(map(_packed, (self.data, self.serr, self.perr, self.nerr)))


class Dataset2D(_Described):
    """An image: `data[row][column]`, whose first row is the lowest. Where it
    is: `xrange` and `yrange` as (from, to), or the edges of the pixels
    (`xedge`, `yedge`) or their middles (`xcent`, `ycent`)."""

    def __init__(self, data, xrange=None, yrange=None, xedge=None, yedge=None, xcent=None,
                 ycent=None, *, quantity=None, unit=None):
        self._describe(quantity, unit)
        self.data = _floats(data, "the values")
        if self.data.ndim != 2 or not self.data.size:
            raise ValueError("the values have the shape %r, not rows and columns" %
                             (self.data.shape,))
        rows, columns = self.data.shape

        def ends(values, what):
            if values is None:
                return None
            a = _column(values, what)
            if len(a) != 2:
                raise ValueError("%s needs two numbers, from and to" % what)
            return float(a[0]), float(a[1])

        def places(values, what, count):
            if values is None:
                return None
            a = _column(values, what)
            if len(a) != count:
                raise ValueError("%s needs %d numbers, not %d" % (what, count, len(a)))
            return a

        self.xrange, self.yrange = ends(xrange, "xrange"), ends(yrange, "yrange")
        self.xedge = places(xedge, "xedge", columns + 1)
        self.yedge = places(yedge, "yedge", rows + 1)
        self.xcent = places(xcent, "xcent", columns)
        self.ycent = places(ycent, "ycent", rows)

    def _packed(self):
        return "2d", (_packed(self.data), self.xrange, self.yrange, _packed(self.xedge),
                      _packed(self.yedge), _packed(self.xcent), _packed(self.ycent))


class DatasetND(_Described):
    """Numbers in any number of dimensions."""

    def __init__(self, data, *, quantity=None, unit=None):
        self._describe(quantity, unit)
        self.data = _floats(data, "the values")
        if not self.data.ndim:
            raise ValueError("a single number is a fp.Value, not a dataset")

    def _packed(self):
        return "nd", _packed(self.data)


class TextDataset(_Described):
    """A list of texts."""

    def __init__(self, data, *, quantity=None):
        self._describe(quantity, None)
        if isinstance(data, str):
            raise ValueError("a single text is a fp.Value, not a dataset")
        self.data = [str(v) for v in data]

    def _packed(self):
        return "text", self.data


def _seconds(value):
    if value is None:
        return math.nan
    if isinstance(value, datetime.datetime):
        if value.tzinfo is not None:
            raise ValueError("%s has a time zone, which Feusz' dates have not: use "
                             ".replace(tzinfo=None)" % value)
        return (value - _DATE_ZERO).total_seconds()
    if isinstance(value, datetime.date):
        return _seconds(datetime.datetime(value.year, value.month, value.day))
    raise ValueError("%r is not a date" % (value,))


class DateDataset(_Described):
    """A list of dates and times: datetime objects (None for a missing one)
    or an array of numpy's datetime64."""

    def __init__(self, data, *, quantity=None):
        self._describe(quantity, None)
        import numpy as np
        if isinstance(data, str):
            raise ValueError("%r is not a list of dates" % (data,))
        if getattr(getattr(data, "dtype", None), "kind", "") == "M":
            data = np.asarray(data).astype("datetime64[us]").tolist()
        self.data = _column([_seconds(v) for v in data], "the dates")

    def _packed(self):
        return "date", _packed(self.data)


class Value(_Described):
    """A single value of the file, such as a temperature: a number, with the
    size of its error and its `unit`, a text or a datetime."""

    def __init__(self, value, error=None, *, unit=None):
        self._describe(None, unit)
        if getattr(getattr(value, "dtype", None), "kind", "") == "M":
            value = value.astype("datetime64[us]").item()
        if isinstance(value, datetime.date):
            _seconds(value)
        elif not isinstance(value, str):
            value = Number._number(value)
        self.value = value
        self.error = None if error is None else abs(Number._number(error))
        if self.error is not None and not isinstance(value, float):
            raise ValueError("only a number has an error")

    def _packed(self):
        # (kind, value and error, as SetVariable() has them)
        if isinstance(self.value, datetime.date):
            v = self.value
            if not isinstance(v, datetime.datetime):
                v = datetime.datetime(v.year, v.month, v.day)
            return "value", ("date", v.isoformat(), "")
        if isinstance(self.value, str):
            return "value", ("text", str(self.value), "")
        return "value", ("number", repr(self.value), "" if self.error is None else repr(self.error))


def _result(value):
    """(kind, values) of one result of a reader."""
    if isinstance(value, (Dataset, Dataset2D, DatasetND, TextDataset, DateDataset, Value)):
        return value._packed()
    import numpy as np
    a = value if isinstance(value, np.ndarray) else np.asarray(value)
    if a.ndim == 0:
        raise ValueError("it is a single value: return fp.Value(...)")
    if a.dtype.kind in "US":
        raise ValueError("it has texts: return fp.TextDataset(...)")
    if a.dtype.kind == "M" or (a.dtype.kind == "O" and a.size and
                               isinstance(a.flat[0], datetime.date)):
        raise ValueError("it has dates: return fp.DateDataset(...)")
    if a.ndim > 1:
        raise ValueError("it has %d dimensions: return fp.Dataset2D(...) or fp.DatasetND(...)" %
                         a.ndim)
    return Dataset(a if not isinstance(value, np.ma.MaskedArray) else value)._packed()


# --------------------------------------------------------------------------
# What an operation makes, told before it is calculated

class Output:
    kind = "1d"

    def __init__(self, name):
        if not isinstance(name, str) or not name.strip():
            raise TypeError("an output needs a name, not %r" % (name,))
        self.name = name


class Data2DOut(Output):
    """An output that is a Dataset2D."""

    kind = "2d"


class TextOut(Output):
    """An output that is a TextDataset."""

    kind = "text"


class DateOut(Output):
    """An output that is a DateDataset."""

    kind = "date"


class VariableOut(Output):
    """An output that is a Value, which becomes a variable. `kind` is that of its
    value: "number", "text" or "date"."""

    def __init__(self, name, kind="number"):
        super().__init__(name)
        if kind not in ("number", "text", "date"):
            raise TypeError("a variable is a \"number\", a \"text\" or a \"date\", not %r" %
                            (kind,))
        self.kind = "value:" + kind


def _outputs(given):
    """[(name, kind)] of outputs as they are declared."""
    if isinstance(given, (str, Output)):
        given = [given]
    out = [o if isinstance(o, Output) else Output(o) for o in given]
    names = [o.name for o in out]
    if not out:
        raise TypeError("an operation needs outputs, such as [\"y\"]")
    for n in names:
        if names.count(n) > 1:
            raise TypeError("there are two outputs named '%s'" % n)
    return [(o.name, o.kind) for o in out]


# --------------------------------------------------------------------------
# Readers and operations

class _Function:
    """A function of a plugin as Feusz has it, with its settings."""

    def __init__(self, function, title):
        self.function = function
        self.name = function.__name__
        self.title = title
        self.description = inspect.getdoc(function) or ""
        self.settings = {}  # name: (setting, default)

    def _take(self, parameters, reserved):
        for p in parameters:
            if p.kind not in (p.POSITIONAL_OR_KEYWORD, p.KEYWORD_ONLY):
                raise TypeError("%s(): each setting needs a parameter of its own, not %s" %
                                (self.name, p))
            setting = p.annotation
            if isinstance(setting, type) and issubclass(setting, Setting):
                raise TypeError("%s(): %s needs a label: fp.%s(\"...\")" %
                                (self.name, p.name, setting.__name__))
            if not isinstance(setting, Setting):
                raise TypeError("%s(): %s needs its kind, such as %s: fp.Number(\"...\")" %
                                (self.name, p.name, p.name))
            if p.name in reserved:
                raise TypeError("%s(): a setting cannot be named %s, as an argument of "
                                "ImportFilePlugin()" % (self.name, p.name))
            try:
                default = setting.initial() if p.default is p.empty else setting.check(p.default)
            except ValueError as e:
                raise TypeError("%s(): the default of %s is wrong: %s" %
                                (self.name, p.name, e)) from None
            self.settings[p.name] = (setting, default)

    def values(self, given):
        """All settings' values, those `given` checked."""
        for name in given:
            if name not in self.settings:
                raise Error("%s has no setting '%s'" % (self.title, name))
        out = {}
        for name, (setting, default) in self.settings.items():
            try:
                out[name] = setting.check(given[name]) if name in given else default
            except ValueError as e:
                raise Error("%s: %s" % (setting.label, e)) from None
        return out

    def results(self, found):
        """[(name, kind, values, quantity, unit)] of what the function returned."""
        if not isinstance(found, dict):
            raise Error("%s() returned %s, not a dict of names and values" %
                        (self.name, "nothing" if found is None else type(found).__name__))
        out = []
        for name, value in found.items():
            if not isinstance(name, str) or not name.strip():
                raise Error("%s() returned the name %r, which is not a text" % (self.name, name))
            try:
                kind, values = _result(value)
            except (TypeError, ValueError) as e:
                raise Error("'%s' cannot be used: %s" % (name, e)) from None
            out.append((name, kind, values, getattr(value, "quantity", ""),
                        getattr(value, "unit", "")))
        return out


class Reader(_Function):
    def __init__(self, function, title, extensions):
        super().__init__(function, title)
        self.extensions = extensions
        parameters = list(inspect.signature(function, eval_str=True).parameters.values())
        if not parameters:
            raise TypeError("%s() needs a parameter for the file" % self.name)
        self._take(parameters[1:], _RESERVED)
        for name, (setting, _) in self.settings.items():
            if isinstance(setting, _Input):
                raise TypeError("%s(): %s cannot be data of the document, which only operations "
                                "get" % (self.name, name))

    def read(self, path, encoding, settings):
        """[(name, kind, values, quantity, unit)] of what the function returns."""
        out = self.results(self.function(File(path, encoding), **settings))
        if not out:
            raise Error("There are no data in the file")
        return out


def _given(kind, values):
    """Data of the document (as pluginArray() has them), for a function."""
    import numpy as np

    def array(a):
        if a is None:
            return None
        # (made of bytes, so it cannot be changed)
        return np.frombuffer(a[0], dtype=np.float64).reshape(a[1])

    if kind == "text":
        return TextDataset(values)
    if kind == "2d":
        d = Dataset2D.__new__(Dataset2D)
        (d.data, d.xrange, d.yrange, d.xedge, d.yedge, d.xcent, d.ycent) = (
            array(values[0]), values[1], values[2], *map(array, values[3:]))
        return d
    d = Dataset.__new__(Dataset)
    d.data, d.serr, d.perr, d.nerr = map(array, values)
    return d


class Operation(_Function):
    def __init__(self, function, title, outputs):
        super().__init__(function, title)
        self._take(inspect.signature(function, eval_str=True).parameters.values(), ())
        self.declared = outputs if callable(outputs) else _outputs(outputs)

    def outputs(self, settings):
        """[(name, kind)] of what it makes."""
        if not callable(self.declared):
            return self.declared
        return _outputs(self.declared(settings))

    def run(self, settings, data):
        """[(name, kind, values, quantity, unit)] of what the function returns. `data`:
        (kind, values) by setting."""
        given = dict(settings)
        for name, (setting, _) in self.settings.items():
            if isinstance(setting, _Input):
                given[name] = _given(*data[name]) if name in data else None
                if given[name] is None and not setting.optional:
                    raise Error("choose data for \"%s\"" % setting.label)
        found = self.results(self.function(**given))
        want = dict(self.outputs(settings))
        for name, kind, values, *_ in found:
            if name not in want:
                raise Error("%s() returned '%s', which is not among its outputs" %
                            (self.name, name))
            is_ = "value:" + values[0] if kind == "value" else kind
            if want.pop(name) != is_:
                raise Error("%s() returned '%s' as another kind than its outputs say" %
                            (self.name, name))
        if want:
            raise Error("%s() did not return %s" % (self.name,
                                                    ", ".join("'%s'" % n for n in want)))
        return found


def _register(kind, f):
    known = getattr(_now, kind, None)
    if known is not None:
        both = known + (getattr(_now, "operations" if kind == "readers" else "readers", None) or [])
        if any(other.name == f.name for other in both):
            raise TypeError("there are two %s named %s" % (kind, f.name))
        known.append(f)


def operation(title, *, outputs):
    """Makes a function an operation, shown as `title`. Its parameters are its
    settings and data, each with its kind as the annotation. It returns a dict
    with each of its `outputs`: names of datasets, or Data2DOut, TextOut, DateOut
    and VariableOut; or a function that gives them for a dict of the settings.
    What it returns must follow from what it is given, and from nothing else."""
    if not isinstance(title, str) or not title:
        raise TypeError("an operation needs a title: @fp.operation(\"Baseline\", outputs=[...])")

    def made(function):
        _register("operations", Operation(function, title, outputs))
        return function

    return made


def reader(title, *, extensions=()):
    """Makes a function a reader of files, shown as `title`. Its first
    parameter is the file; the others are settings, each with its kind as the
    annotation. It returns a dict of names and values: arrays of one
    dimension, or Dataset, Dataset2D, DatasetND, TextDataset, DateDataset and
    Value. `extensions`: of the files it is for, such as [".foo"]."""
    if not isinstance(title, str) or not title:
        raise TypeError("a reader needs a title: @fp.reader(\"Foo spectrometer\")")
    if isinstance(extensions, str) or not all(
            isinstance(e, str) and e.startswith(".") and len(e) > 1 for e in extensions):
        raise TypeError("extensions is a list such as [\".foo\"], not %r" % (extensions,))
    kinds = [e.lower() for e in extensions]

    def made(function):
        _register("readers", Reader(function, title, kinds))
        return function

    return made
