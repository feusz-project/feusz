# SPDX-License-Identifier: GPL-3.0-or-later
"""Veusz' and Feusz' commands as methods, with their arguments and what
they do: for help(), completion and editors. What they do is in
src/core/vszreader.cpp; test_pymodule compares the arguments."""

import functools


def _command(method):
    name = method.__name__

    # (only the arguments given are passed: the defaults are the core's)
    @functools.wraps(method)
    def command(self, *args, **kwargs):
        return self._doc.call(name, args, kwargs)
    return command


class Commands:
    """The commands of a document. Paths of widgets and settings, such as
    '/page1/graph1/x/label', start at the document with '/', otherwise at
    the current widget (see To). Those marked (Feusz) Veusz does not have."""

    # ---- widgets and settings

    @_command
    def Add(self, widgettype, *, name=None, autoadd=True, index=-1, widget='.', **settings):
        """Add a widget, such as 'page', 'graph', 'axis' or 'xy', to the
        current one or to `widget`, and return its name. `autoadd`: with
        what belongs to it, as the axes of a graph. `index` is its place
        among the others (-1: last). Other keywords are its settings:
        Add('xy', xData='x', yData='y'); for one in a group, with '__' for
        '/': PlotLine__color='red'."""

    @_command
    def To(self, where):
        """Make the widget `where` the current one ('..': the one above)."""

    @_command
    def CurrentPath(self):
        """The path of the current widget."""

    @_command
    def Set(self, setting_path, val):
        """Set a setting to a value."""

    @_command
    def Get(self, var):
        """The value of a setting."""

    @_command
    def SetToReference(self, setting_path, val):
        """Make a setting follow another: `val` is the other's path."""

    @_command
    def ResolveReference(self, setn):
        """The path of the setting that `setn` follows, or None."""

    @_command
    def SetToExpression(self, setting_path, expression):
        """(Feusz) Make a setting follow an expression of the document's
        variables, such as 'limit*1.1'."""

    @_command
    def SetToDefault(self, setting_path):
        """(Feusz) Give a setting its default again."""

    @_command
    def SettingType(self, setting_path):
        """The type of a setting, such as 'color' or 'str'."""

    @_command
    def Remove(self, name):
        """Remove a widget and what it holds."""

    @_command
    def Rename(self, widget, newname):
        """Give a widget another name."""

    @_command
    def CloneWidget(self, widget, newparent, newname=None):
        """Copy a widget, with what it holds, into the widget `newparent`,
        and return the path of the copy."""

    @_command
    def MoveWidget(self, widget, newparent, newindex=-1, newname=None):
        """(Feusz, and newer versions of Veusz) Move a widget into
        `newparent`, to place `newindex` (-1: last). `newname`, only in
        Feusz, names it anew."""

    @_command
    def Action(self, action, widget='.'):
        """Do an action of a widget, such as 'fit' of a fit widget."""

    @_command
    def GetChildren(self, where='.'):
        """The names of the widgets in a widget."""

    @_command
    def WidgetType(self, path):
        """The type of a widget, such as 'graph'."""

    @_command
    def NodeType(self, path):
        """What a path names: 'widget', 'settinggroup' or 'setting'."""

    @_command
    def NodeChildren(self, path, types='all'):
        """The names of what a widget or group of settings holds. `types`:
        'all', 'widget', 'settinggroup' or 'setting'."""

    @_command
    def SetCompatLevel(self, level):
        """Set Veusz' compatibility level (-1: the newest)."""

    @_command
    def SetVerbose(self, v=True):
        """Does nothing: it is there for programs written for Veusz."""

    # ---- data

    @_command
    def SetData(self, name, val, symerr=None, negerr=None, poserr=None):
        """Set a dataset of numbers, with its symmetric, negative and
        positive errors."""

    @_command
    def SetDataText(self, name, val):
        """Set a dataset of texts."""

    @_command
    def SetData2D(self, name, data, xrange=None, yrange=None, xedge=None, yedge=None,
                  xcent=None, ycent=None):
        """Set a 2D dataset from rows, the first at the lowest y. Where the
        pixels are: `xrange` as (min, max), or their edges or centres."""

    @_command
    def SetDataND(self, name, val):
        """Set a dataset of any number of dimensions."""

    @_command
    def SetDataRange(self, name, numsteps, val, symerr=None, negerr=None, poserr=None,
                     linked=False):
        """Set a dataset to `numsteps` values evenly from val[0] to val[1].
        `linked`: saved as the range, not as its values."""

    @_command
    def SetDataExpression(self, name, val, symerr=None, negerr=None, poserr=None, linked=False,
                          parametric=None):
        """Set a dataset to an expression of others, such as 'y/max(y)'.
        `linked`: it follows them, otherwise it is computed once.
        `parametric`, (min, max, steps), is for expressions of t."""

    @_command
    def SetData2DExpression(self, name, expr, linked=False):
        """Set a 2D dataset to an expression of 2D datasets."""

    @_command
    def SetData2DExpressionXYZ(self, name, xexpr, yexpr, zexpr, linked=False):
        """Set a 2D dataset from the x, y and z of its points, given as
        expressions of 1D datasets."""

    @_command
    def SetData2DXYFunc(self, name, xstep, ystep, expr, linked=False):
        """Set a 2D dataset to an expression of x and y, each given as
        (min, max, step)."""

    @_command
    def CreateHistogram(self, inexpr, outbinsds, outvalsds, binparams=None, binmanual=None,
                        method='counts', cumulative='none', errors=False):
        """Make the datasets `outbinsds` (positions) and `outvalsds` of the
        histogram of an expression. `binparams` is (number, min, max,
        logarithmic), min and max can be 'Auto'; `binmanual` gives the
        edges instead. `method`: 'counts', 'density' or 'fractions';
        `cumulative`: 'none', 'smalltolarge' or 'largetosmall'."""

    @_command
    def FilterDatasets(self, filterexpr, dataset_list, prefix='', suffix='', invert=False,
                       replaceblanks=False):
        """Make datasets of the values for which an expression is true,
        each named with `prefix` and `suffix`; one of them is needed.
        `replaceblanks`: the others stay, as blanks."""

    @_command
    def DatasetPlugin(self, pluginname, fields, datasetnames=None):
        """Make datasets with a dataset plugin from its `fields`.
        `datasetnames` gives what it makes other names, or None: not made."""

    @_command
    def GetDatasets(self, folder='', recursive=True):
        """The names of the datasets, (Feusz) or of those in a folder."""

    @_command
    def GetDataType(self, name):
        """'1d', '2d', 'text' or 'datetime', or None if there is none."""

    @_command
    def TagDatasets(self, tag, datasets):
        """Give the datasets in a list a tag."""

    @_command
    def UntagDatasets(self, tag, datasets):
        """(Feusz) Take a tag from the datasets in a list."""

    @_command
    def RemoveDatasets(self, datasets):
        """(Feusz) Delete the datasets in a list."""

    @_command
    def UnlinkDatasets(self, datasets):
        """(Feusz) Keep the values of the datasets in a list, no longer
        linked to the file they are from or to what they were made from."""

    @_command
    def RenameDataset(self, oldname, newname, references=True):
        """(Feusz) Give a dataset another name. `references`: also in the
        settings and expressions that use it."""

    @_command
    def GetFolders(self, folder='', recursive=True):
        """(Feusz) The folders of the data, or those in a folder."""

    @_command
    def AddFolder(self, name):
        """(Feusz) A new empty folder."""

    @_command
    def MoveData(self, name, newname=None):
        """(Feusz) Give what is in the data another name or place, whatever
        it is: a column, a value, a function, an operation or a folder with
        all in it. What refers to it follows. Several: {name: newname}."""

    @_command
    def CopyData(self, name, newname):
        """(Feusz) Copy what is in the data. What a folder refers to in
        itself, its copy refers to in the copy."""

    @_command
    def RemoveData(self, names):
        """(Feusz) Delete what is in the data: a name or a list of names."""

    @_command
    def OrderData(self, name, before=''):
        """(Feusz) Put it before another of its folder, or at the end."""

    @_command
    def SetDataAttributes(self, name, quantity=None, unit=None, rows=None):
        """(Feusz) What a column, grid or value measures, and its unit, as
        they are shown; `rows`: the columns whose points are the same have
        the same name of them here."""

    @_command
    def DatasetReference(self, name, widget='.'):
        """(Feusz) A dataset's name as it is written in the settings of
        `widget`, which can have a folder of its own."""

    # ---- files

    @_command
    def AddImportPath(self, directory):
        """Look for files to import in this folder too."""

    @_command
    def ReloadData(self):
        """Read the files of linked datasets again. Returns (names read,
        {name: number of values that could not be read})."""

    @_command
    def ImportString(self, descriptor, dstring, useblocks=False):
        """Import data from a text in Veusz' standard format; the
        descriptor, such as 'x y,+-', names the columns."""

    @_command
    def ImportFile(self, filename, descriptor, useblocks=False, linked=False, prefix='',
                   suffix='', ignoretext=False, encoding='utf_8', renames=None,
                   blockfolders=False):
        """Import a text file in Veusz' standard format; the descriptor,
        such as 'x y,+-', names the columns ('': the file does). `linked`:
        read again by ReloadData.
        `renames` is {name in the file: name}. `blockfolders` (Feusz): each
        block's datasets in a folder."""

    @_command
    def ImportFileCSV(self, filename, readrows=False, delimiter=',', skipwhitespace=False,
                      textdelimiter='"', encoding='utf_8', headerignore=0, rowsignore=0,
                      blanksaredata=False, numericlocale='en_US',
                      dateformat='YYYY-MM-DD|T|hh:mm:ss', headermode='multi', dsprefix='',
                      dssuffix='', prefix='', renames=None, linked=False, splitcolumn='',
                      headerrows='', splitheaders=False):
        """Import a CSV file. `readrows`: a dataset is a row, not a column.
        `headermode`: 'multi', '1st' or 'none' (no names in the file).
        `rowsignore`: lines left out at the start; `headerignore`: after
        each header. `splitcolumn` (Feusz): a folder for each value in this
        column. `headerrows` (Feusz): what the rows after each header are,
        such as 'unit' or 'quantity, unit, comment'; `splitheaders`: a header
        'Time (s)' is the name Time with the unit s. `linked` and `renames` as
        for ImportFile. `dsprefix` 'run1/' puts all in the folder run1 (`prefix`
        is Veusz' older one, which adds a '_' to it)."""

    @_command
    def ImportFileXLSX(self, filename, sheet='', readrows=False, headerignore=0, rowsignore=0,
                       blanksaredata=False, headermode='multi', prefix='', suffix='',
                       renames=None, linked=False, splitcolumn='', headerrows='',
                       splitheaders=False):
        """(Feusz) Import a sheet of an Excel workbook (.xlsx), the first
        if `sheet` is not given. The other arguments are as for
        ImportFileCSV and ImportFile. The values saved in the workbook are
        read; formulas are not calculated."""

    @_command
    def ImportString2D(self, datasetnames, dstring, xrange=None, yrange=None, invertrows=False,
                       invertcols=False, transpose=False):
        """Import 2D data from a text."""

    @_command
    def ImportFile2D(self, filename, datasetnames, xrange=None, yrange=None, invertrows=False,
                     invertcols=False, transpose=False, gridatedge=False, mode='text',
                     csvdelimiter=',', csvtextdelimiter='"', csvlocale='en_US', prefix='',
                     suffix='', encoding='utf_8', renames=None, linked=False):
        """Import 2D data from a text file, or with mode='csv' a CSV file.
        `gridatedge`: the first row and column are the coordinates."""

    @_command
    def ImportStringND(self, dataset, dstring, shape=None, transpose=False):
        """Import data of any number of dimensions from a text."""

    @_command
    def ImportFileND(self, filename, dataset, shape=None, transpose=False, mode='text',
                     csvdelimiter=',', csvtextdelimiter='"', csvlocale='en_US', prefix='',
                     suffix='', encoding='utf_8', linked=False):
        """Import data of any number of dimensions from a file."""

    @_command
    def ImportFileHDF5(self, filename, items, namemap=None, slices=None, twodranges=None,
                       twod_as_oned=None, convert_datetime=None, prefix='', suffix='',
                       renames=None, linked=False, groupfolders=False):
        """Import the datasets and groups `items` of an HDF5 file.
        `groupfolders` (Feusz): groups become folders."""

    @_command
    def ImportFileFITS(self, filename, items, namemap=None, slices=None, twodranges=None,
                       twod_as_oned=None, wcsmodes=None, prefix='', suffix='', renames=None,
                       linked=False):
        """Import the parts `items` of a FITS file."""

    @_command
    def ImportFITSFile(self, dsname, filename, hdu, datacol=None, symerrcol=None,
                       poserrcol=None, negerrcol=None, wcsmode=None, renames=None, linked=False):
        """Veusz' old command for FITS files: use ImportFileFITS."""

    @_command
    def ImportFilePlugin(self, plugin, filename, linked=False, encoding='utf_8', prefix='',
                         suffix='', renames=None, tags=None, **fields):
        """Import a file with an import plugin and its `fields`: one Feusz
        has, or a reader of a plugin loaded by feusz.load_plugin()."""

    # ---- variables, functions, analysis and definitions

    @_command
    def SetVariable(self, name, value, error=None, kind='number', format=''):
        """(Feusz) Set a variable to a number, to an expression as a text,
        or with `kind` 'text' or 'date' to those. `format`: how labels show
        it."""

    @_command
    def GetVariable(self, name, part='value'):
        """(Feusz) The value of a variable; `part` 'error' or 'text' its
        error or how labels show it. Results of operations have such names
        too: 'fit1/a'."""

    @_command
    def SetFunction(self, name, expr, over=None, params=None, domain=None, implicit=False,
                    format=''):
        """(Feusz) Set a function of the variables `over` ('x' or a list),
        with {parameter: value} and {variable: [min, max]}. Several
        expressions in a list make a curve or surface; `implicit`: where the
        expression is zero."""

    @_command
    def AddOperation(self, name, kind, settings=None, update='', formats=None, results=None,
                     inputs=None):
        """(Feusz) Add an operation of Analysis, such as 'Fit', with its
        settings, or one of a plugin loaded by feusz.load_plugin(), such as
        'someone.spectra:baseline'. `update`: 'auto', or 'manual' for RunOperation. `results`
        and `inputs` are written by saving."""

    @_command
    def AddRule(self, name, kind, settings=None, each='', into='', update='', units=None,
                formats=None):
        """(Feusz) Do an operation in each folder beside `name` that `each`
        matches: AddRule('fits', 'Fit', {...}, each='run*', into='fit') makes
        'run1/fit', 'run2/fit' and so on, also in folders that come later. Names
        in the settings are those in each folder. `units` of its results:
        {'k': 's^{-1}'}."""

    @_command
    def RunOperation(self, name=''):
        """(Feusz) Compute an operation, or all that are out of date.
        Returns the names of those computed."""

    @_command
    def GetParts(self, kind=''):
        """(Feusz) The names of the variables, functions and operations, or
        of those of a kind: 'variable', 'function' or 'operation'."""

    @_command
    def RenamePart(self, oldname, newname):
        """(Feusz) Give a variable, function, operation or custom definition
        another name, also where it is used."""

    @_command
    def RemovePart(self, name):
        """(Feusz) Delete a variable, function or operation."""

    @_command
    def AddCustom(self, ctype, name, val, mode='appendalways'):
        """Add a custom 'definition' (or 'constant', 'function'), 'import',
        'color', 'colormap', or (Feusz) 'palette'. `mode`: 'append' and
        'replace' replace one of the same name, 'append' at the end."""

    @_command
    def RemoveCustom(self, name, ctype=None):
        """Remove the first custom definition of this name, (Feusz) of kind
        `ctype` if given."""
