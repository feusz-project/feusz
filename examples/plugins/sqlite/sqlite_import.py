# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.sqlite"
# name = "SQLite import"
# version = "1.0.0"
# api = 1
# ///
"""Reads tables of SQLite databases (.sqlite, .sqlite3, .db), or what a query gives.

After the SQLite plugins for Veusz by Dave Hughes and Albert Gidon. The database is
opened for reading only.
"""

import contextlib
import datetime
import keyword
import math
import re
import sqlite3
import urllib.parse
import zlib

import feusz.plugin as fp

_DATE = re.compile(r"\d{4}-\d\d-\d\d(?:[ T]\d\d:\d\d(?::\d\d(?:\.\d+)?)?)?")
_NUMBER = re.compile(r"\s*[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?\s*")


def plain_name(text, variable=False):
    """`text` as a name for expressions. Those of folders and variables can only
    have the letters A to Z."""
    text = str(text).strip()
    name = re.sub(r"\W+", "_", text).strip("_")
    if not name.isascii() and (variable or not name.isidentifier()):
        # (two names in Japanese must not become the same one)
        name = re.sub(r"\W+", "_", text, flags=re.ASCII).strip("_")
        name += ("_" if name else "") + f"{zlib.crc32(text.encode()):08x}"
        fp.warn(f"'{text}' is named with {name}, as names of folders and variables can only "
                "have the letters A to Z")
    if not name.isidentifier() or keyword.iskeyword(name):
        name = "item_" + name if name else "item"
    if name.endswith(("_data", "_serr", "_perr", "_nerr")):
        name += "_"  # (these end the names of a dataset's columns)
    return name


def add(out, name, value):
    """Adds `value`, under another name if this one is there."""
    first, n = name, 2
    while name in out:
        name, n = f"{first}_{n}", n + 1
    out[name] = value


@contextlib.contextmanager
def opened(file):
    path = file.path.replace("\\", "/")
    # (//server/share needs an empty name of a computer before it)
    uri = "file:" + ("//" if path.startswith("//") else "") + urllib.parse.quote(path) + "?mode=ro"
    connection = None
    try:
        connection = sqlite3.connect(uri, uri=True)
        yield connection
    except sqlite3.Error as e:
        raise fp.Error(f"SQLite: {e}") from None
    finally:
        if connection:
            connection.close()


def table_names(connection):
    return [name for name, in connection.execute(
        "SELECT name FROM sqlite_master WHERE type IN ('table', 'view') "
        "AND name NOT LIKE 'sqlite\\_%' ESCAPE '\\' ORDER BY name")]


def rows_of(connection, table="", query=""):
    """(names of the columns, rows) of a table or a query."""
    if query:
        if not re.match(r"(?:SELECT|WITH|VALUES)\b", query, re.IGNORECASE):
            raise fp.Error("The query has to begin with SELECT or WITH")
    else:
        names = table_names(connection)
        if table not in names:
            raise fp.Error(f"There is no table '{table}'. There are: {', '.join(names)}")
        query = 'SELECT * FROM "%s"' % table.replace('"', '""')
    cursor = connection.execute(query)
    return [d[0] for d in cursor.description or ()], cursor.fetchall()


def date(value):
    if isinstance(value, str) and _DATE.fullmatch(value.strip()):
        try:
            return datetime.datetime.fromisoformat(value.strip())
        except ValueError:
            pass
    return None


def split(title, units):
    """(name, quantity, unit) in "Time (s)"."""
    if units and (m := re.fullmatch(r"(.*\S)\s*[(\[]([^()\[\]]+)[)\]]", title.strip())):
        return m[1], m[1], m[2]
    return title, None, None


def dataset(values, dates, quantity=None, unit=None):
    """The dataset of a column; None if it has bytes."""
    there = [v for v in values if v is not None]
    if any(isinstance(v, bytes) for v in there):
        return None
    # (numbers may be kept as texts, but "007" is a name)
    if all(not isinstance(v, str) or (_NUMBER.fullmatch(v) and
                                      not re.match(r"\s*[+-]?0\d", v)) for v in there):
        return fp.Dataset([math.nan if v is None else float(v) for v in values],
                          quantity=quantity, unit=unit)
    if dates:
        parsed = [date(v) for v in values]
        if parsed.count(None) == values.count(None):
            return fp.DateDataset(parsed, quantity=quantity)
    return fp.TextDataset(["" if v is None else v for v in values], quantity=quantity)


def variable(value, dates, unit=None):
    """The variable of a single value; None if it is empty."""
    if value is None or isinstance(value, bytes) or \
            (isinstance(value, float) and not math.isfinite(value)):
        return None
    if isinstance(value, str):
        if _NUMBER.fullmatch(value) and not re.match(r"\s*[+-]?0\d", value):
            return fp.Value(float(value), unit=unit)
        return fp.Value((date(value) if dates else None) or value)
    return fp.Value(value, unit=unit)


def add_columns(out, names, rows, dates, units, folder=""):
    for i, title in enumerate(names):
        name, quantity, unit = split(title, units)
        found = dataset([row[i] for row in rows], dates, quantity, unit)
        if found is None:
            fp.warn(f"The column '{title}' was left out: it has bytes, not numbers or texts")
        else:
            add(out, folder + plain_name(name), found)


def add_conditions(out, table, names, rows, dates, units):
    """Variables of a table with one row, or with a name and a value in each."""
    if len(rows) == 1:
        found = [(*split(n, units), v) for n, v in zip(names, rows[0])]
    elif len(names) in (2, 3):
        found = [(row[0], None, row[2] if len(names) == 3 else None, row[1]) for row in rows]
    else:
        raise fp.Error(f"The table '{table}' has {len(rows)} rows and {len(names)} columns. One of "
                       "conditions has one row, or the columns name, value and, if wanted, unit")
    for name, _, unit, value in found:
        made = variable(value, dates, None if unit is None else str(unit))
        if made is not None:
            add(out, plain_name(name, True), made)


@fp.reader("SQLite database", extensions=[".sqlite", ".sqlite3", ".db"])
def read_sqlite(
    file: fp.File,
    table: fp.Text("Table or view (empty: the first)") = "",
    query: fp.Text("Query, instead of a table") = "",
    all_tables: fp.Switch("All tables, a folder for each") = False,
    conditions: fp.Text("Table with conditions, for variables") = "",
    parse_dates: fp.Switch("Texts such as 2026-01-15 as dates") = True,
    split_units: fp.Switch("Take units from names such as \"Time (s)\"") = False,
):
    """Read the columns of a table, or of what a query gives (SELECT ...), as datasets.
    A table with conditions becomes variables: it has one row, or the columns name,
    value and, if wanted, unit."""
    query, table, conditions = query.strip(), table.strip(), conditions.strip()
    out = {}
    with opened(file) as connection:
        tables = table_names(connection)
        if not tables and not query:
            raise fp.Error("The database has no tables")
        if conditions:
            add_conditions(out, conditions, *rows_of(connection, conditions), parse_dates,
                           split_units)
        if query:
            add_columns(out, *rows_of(connection, query=query), parse_dates, split_units)
        elif all_tables:
            folders = {}
            for name in tables:
                if name != conditions:
                    # (no folder has the name of a variable)
                    add(folders, plain_name(name, True), name)
            for folder, name in folders.items():
                while folder in out:
                    folder += "_"
                add_columns(out, *rows_of(connection, name), parse_dates, split_units,
                            folder + "/")
        else:
            others = [t for t in tables if t != conditions]
            if not table and not others:
                return out
            if not table and len(others) > 1:
                fp.warn(f"This is the table '{others[0]}'. There are also: "
                        f"{', '.join(others[1:])}")
            add_columns(out, *rows_of(connection, table or others[0]), parse_dates, split_units)
    return out


@fp.reader("SQLite, a dataset in each row", extensions=[".sqlite", ".sqlite3", ".db"])
def read_sqlite_rowwise(
    file: fp.File,
    table: fp.Text("Table (empty: the first with two columns)") = "",
    query: fp.Text("Query, instead of a table") = "",
    delimiter: fp.Text("Between the values") = ",",
):
    """Read datasets that are kept in a row each: the name in the first column, and all
    values as one text ("1, 2, 3") in the second."""
    query, table = query.strip(), table.strip()
    with opened(file) as connection:
        if not query and not table:
            for name in table_names(connection):
                if len(rows_of(connection, name)[0]) == 2:
                    table = name
                    break
            else:
                raise fp.Error("The database has no table with two columns: a name, and values")
        names, rows = rows_of(connection, table, query)
    if len(names) < 2:
        raise fp.Error("Two columns are needed: a name, and values")
    out = {}
    for name, values, *_ in rows:
        cells = [v.strip() or None for v in str(values or "").split(delimiter or ",")]
        if any(cells):
            add(out, plain_name(name), dataset(cells, True))
    return out
