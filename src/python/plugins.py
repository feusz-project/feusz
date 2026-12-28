# SPDX-License-Identifier: GPL-3.0-or-later
"""The user's plugins (dev_log/plugin_spec.md): what a file says of itself,
read without running it, then loading it and running its readers.

Every problem of a plugin is given as a text. Nothing it raises gets out,
not even SystemExit.
"""
import hashlib, importlib, importlib.metadata, importlib.util
import os, re, sys, threading, traceback, types

_lock = threading.RLock()
_plugins = {}  # by id
_faulty = {}   # path: problem, of files that are not plugins
_seen = {}     # by path, those looked at that are not switched on

_block_re = re.compile(r'(?m)^# /// script$\s(?P<content>(^#(| .*)$\s)+)^# ///$')
_id_re = re.compile(r'^[A-Za-z0-9_-]+(\.[A-Za-z0-9_-]+)+$')

class Problem(Exception):
    """`trace`: the traceback of the plugin's code, if it raised something"""
    def __init__(self, text, trace=''):
        super().__init__(text)
        self.trace = trace

class Missing(Problem):
    """`command`: the one that installs what is missing"""
    def __init__(self, text, command):
        super().__init__(text)
        self.command = command

def _api():
    """The module feusz.plugin: the package's, or where Feusz embeds Python
    made of the same file."""
    package = sys.modules.get('feusz')
    if package is not None and getattr(package, '__file__', None):
        return importlib.import_module('feusz.plugin')
    mod = sys.modules.get('feusz.plugin')
    if mod is None:
        import _feusz
        if package is None:
            package = types.ModuleType('feusz', "Feusz. Plugins have feusz.plugin.")
            package.__path__ = []
            sys.modules['feusz'] = package
        mod = types.ModuleType('feusz.plugin')
        mod.__file__ = ':/feusz/python/plugin.py'
        mod.__package__ = 'feusz'
        sys.modules['feusz.plugin'] = mod
        try:
            exec(compile(_feusz.resource('plugin.py'), mod.__file__, 'exec'), mod.__dict__)
        except BaseException:
            del sys.modules['feusz.plugin']
            raise
        package.plugin = mod
    return mod

# --------------------------------------------------------------------------
# What a file says of itself

def _versions(text):
    m = re.match(r'^\s*v?(\d+(?:\.\d+)*)', text)
    return tuple(int(n) for n in m.group(1).split('.')) if m else None

def _satisfies(version, spec):
    """Whether `version` is one `spec` (">=1.2,<3") allows. What cannot be
    told, such as other kinds of versions, is allowed."""
    have = _versions(version)
    for part in filter(None, (p.strip() for p in spec.split(','))):
        m = re.match(r'^(~=|==|!=|<=|>=|<|>)\s*([^\s]+)$', part)
        want = _versions(m.group(2)) if m else None
        if have is None or want is None:
            continue
        op = m.group(1)
        size = max(len(have), len(want))
        a, b = (v + (0,) * (size - len(v)) for v in (have, want))
        if m.group(2).endswith('.*'):
            a, b = have[:len(want)], want
        if op == '~=':
            ok = a >= b and have[:len(want) - 1] == want[:-1]
        else:
            ok = {'==': a == b, '!=': a != b, '<=': a <= b, '>=': a >= b, '<': a < b,
                  '>': a > b}[op]
        if not ok:
            return False
    return True

def _missing(requirement):
    """Whether what `requirement` ("scipy>=1.11") asks for is not there."""
    # (for some systems only: not judged)
    if ';' in requirement:
        return False
    m = re.match(r'^\s*([A-Za-z0-9][A-Za-z0-9._-]*)\s*(?:\[[^\]]*\])?\s*\(?([^)@]*)\)?\s*(@.*)?$',
                 requirement)
    if not m:
        return False
    name, spec = m.group(1), m.group(2)
    try:
        return not _satisfies(importlib.metadata.version(name), spec)
    except importlib.metadata.PackageNotFoundError:
        pass
    # (a package may be there without its description)
    try:
        return importlib.util.find_spec(re.sub(r'[-.]+', '_', name)) is None
    except (ImportError, ValueError):
        return True

def _install_command(missing, packages):
    quoted = ' '.join('"%s"' % r.strip() for r in missing)
    if not packages:
        return 'python -m pip install %s' % quoted
    try:
        import numpy
        quoted += ' "numpy==%s"' % numpy.__version__
    except ImportError:
        pass
    # (any pip will do: Feusz' own Python has none)
    return ('python -m pip install --target "%s" --python-version %d.%d --only-binary=:all: %s' %
            (packages, sys.version_info[0], sys.version_info[1], quoted))

class _Plugin:
    def __init__(self, path):
        self.path = os.path.abspath(path)
        self.main = os.path.join(self.path, '__init__.py') if os.path.isdir(self.path) else \
            self.path
        self.module = None
        self.readers = {}
        self.operations = {}
        self.problem = None  # of loading it, a Problem
        self.lock = threading.RLock() # (loading one does not keep the others)
        self.stamp = None  # of the files loaded
        self.describe()

    def files(self):
        if self.main == self.path:
            return [self.path]
        out = []
        for folder, folders, names in os.walk(self.path):
            folders[:] = sorted(f for f in folders if f != '__pycache__')
            out += [os.path.join(folder, n) for n in sorted(names) if n.endswith('.py')]
        return out

    def now(self):
        """What tells whether the files changed."""
        out = []
        for name in self.files():
            st = os.stat(name)
            out.append((name, st.st_mtime_ns, st.st_size))
        return out

    def source(self):
        try:
            with open(self.main, 'rb') as f:
                data = f.read()
        except OSError as e:
            raise Problem('it cannot be read: %s' % (e.strerror or e))
        try:
            return data.decode('utf_8_sig').replace('\r\n', '\n').replace('\r', '\n')
        except UnicodeDecodeError as e:
            raise Problem('line %d is not UTF-8 text' % (data[:e.start].count(b'\n') + 1))

    def describe(self):
        """Reads the block at the top; raises Problem."""
        import tomllib
        text = self.source()
        blocks = list(_block_re.finditer(text))
        if not blocks:
            if 'importpluginregistry' in text or 'ImportPlugin' in text:
                raise Problem('it is a plugin for Veusz, which Feusz does not load. In Feusz a '
                              'reader is a function with @feusz.plugin.reader')
            raise Problem('it does not begin with the block "# /// script" with a part '
                          '[tool.feusz] that says what plugin it is')
        if len(blocks) > 1:
            raise Problem('it has more than one block "# /// script"')
        content = ''.join(line[2:] if line.startswith('# ') else line[1:]
                          for line in blocks[0].group('content').splitlines(keepends=True))
        try:
            data = tomllib.loads(content)
        except tomllib.TOMLDecodeError as e:
            raise Problem('the block "# /// script" is wrong: %s' % e)
        tool = data.get('tool')
        about = tool.get('feusz') if isinstance(tool, dict) else None
        if not isinstance(about, dict):
            raise Problem('the block "# /// script" has no part [tool.feusz]')
        for key in ('id', 'version'):
            if not isinstance(about.get(key), str) or not about[key].strip():
                raise Problem('[tool.feusz] needs %s, a text' % key)
        if not _id_re.match(about['id']):
            raise Problem('the id %r is not two names or more with dots between, such as '
                          '"someone.spectra"' % about['id'])
        api = about.get('api')
        if type(api) is not int or api < 1:
            raise Problem('[tool.feusz] needs api, the number of the interface it is written '
                          'for (api = %d)' % _api().API)
        if api > _api().API:
            raise Problem('it needs a newer Feusz (its api is %d, and this Feusz has %d)' %
                          (api, _api().API))
        name = about.get('name', about['id'])
        needs = data.get('dependencies', [])
        python = data.get('requires-python', '')
        if not isinstance(name, str) or not isinstance(python, str) or \
                not isinstance(needs, list) or not all(isinstance(n, str) for n in needs):
            raise Problem('the block "# /// script" has a value of a wrong kind')
        self.id, self.name, self.version = about['id'], name, about['version'].strip()
        self.dependencies, self.python = needs, python

    def load(self, packages):
        """Runs the file, if it was not or has changed; raises Problem."""
        try:
            now = self.now()
        except OSError as e:
            raise Problem('it cannot be read: %s' % (e.strerror or e))
        if now == self.stamp:
            if self.problem:
                raise self.problem
            return
        self.module, self.problem, self.stamp = None, None, now
        self.readers, self.operations = {}, {}
        try:
            self._run(packages)
        except Missing as e:
            # (it may be there the next time)
            self.problem, self.stamp = e, None
            raise
        except KeyboardInterrupt:
            self.stamp = None
            raise Problem('it was stopped') from None
        except Problem as e:
            self.problem = e
            raise
        except BaseException as e:
            self.problem = Problem(_told(e, self), _trace(e, self))
            raise self.problem from None

    def _run(self, packages):
        ident = self.id
        self.describe()
        if self.id != ident:
            self.id, new = ident, self.id
            raise Problem('its id changed from %s to %s: start Feusz again' % (ident, new))
        if not _satisfies('%d.%d.%d' % sys.version_info[:3], self.python):
            raise Problem('it needs Python %s, and this is %d.%d' %
                          ((self.python,) + tuple(sys.version_info[:2])))
        # (the folder may have been made since Python was started)
        if packages and packages not in sys.path and os.path.isdir(packages):
            sys.path.append(packages)
        importlib.invalidate_caches()
        missing = [r for r in self.dependencies if _missing(r)]
        if missing:
            command = _install_command(missing, packages)
            raise Missing('it needs %s. Install with: %s' % (', '.join(missing), command), command)
        self.sha256 = self.digest()
        fp = _api()
        if 'feusz_plugins' not in sys.modules:
            parent = types.ModuleType('feusz_plugins')
            parent.__path__ = []
            sys.modules['feusz_plugins'] = parent
        modname = 'feusz_plugins.' + ident.replace('-', '_').replace('.', '__')
        for old in [m for m in sys.modules if m == modname or m.startswith(modname + '.')]:
            del sys.modules[old]
        module = types.ModuleType(modname)
        module.__file__ = self.main
        module.__package__ = modname if self.main != self.path else 'feusz_plugins'
        if self.main != self.path:
            module.__path__ = [self.path]
        sys.modules[modname] = module
        before = getattr(fp._now, 'readers', None), getattr(fp._now, 'operations', None)
        fp._now.readers, fp._now.operations = found, operations = [], []
        try:
            # (not by an import, which would write a file beside it)
            exec(compile(self.source(), self.main, 'exec', dont_inherit=True), module.__dict__)
        except BaseException:
            sys.modules.pop(modname, None)
            raise
        finally:
            fp._now.readers, fp._now.operations = before
        if not found and not operations:
            raise Problem('it has no reader or operation (a function with @fp.reader or '
                          '@fp.operation)')
        self.module = module
        self.readers = {r.name: r for r in found}
        self.operations = {o.name: o for o in operations}

    def digest(self):
        h = hashlib.sha256()
        for name in self.files():
            with open(name, 'rb') as f:
                data = f.read()
            if self.main != self.path:
                h.update(os.path.relpath(name, self.path).replace(os.sep, '/').encode() + b'\0')
                h.update(b'%d\0' % len(data))
            h.update(data)
        return h.hexdigest()

def _told(e, plugin):
    """What to tell of an exception, with the line of the plugin's file."""
    if isinstance(e, _api().Error):
        return str(e) or 'it gave no reason'
    if isinstance(e, SystemExit):
        text = 'it called sys.exit()'
    elif isinstance(e, KeyboardInterrupt):
        text = 'it was interrupted'
    else:
        try:
            text = ''.join(traceback.format_exception_only(type(e), e)[-1:]).strip()
        except BaseException:
            text = type(e).__name__
    own = set(map(os.path.normcase, plugin.files()))
    where = ''
    if isinstance(e, SyntaxError) and e.filename and os.path.normcase(e.filename) in own:
        # (its text names neither)
        text = '%s: %s' % (type(e).__name__, e.msg)
        where = '%s, line %d' % (os.path.basename(e.filename), e.lineno or 0)
    else:
        for frame in traceback.extract_tb(e.__traceback__):
            if os.path.normcase(frame.filename) in own:
                where = '%s, line %d' % (os.path.basename(frame.filename), frame.lineno or 0)
    return '%s (%s)' % (text, where) if where else text

def _trace(e, plugin):
    """The traceback of an exception from the plugin's own code on; empty for
    a problem it told in its own words."""
    if isinstance(e, _api().Error):
        return ''
    own = set(map(os.path.normcase, plugin.files()))
    tb = e.__traceback__
    while tb is not None and os.path.normcase(tb.tb_frame.f_code.co_filename) not in own:
        tb = tb.tb_next
    try:
        return ''.join(traceback.format_exception(type(e), e, tb))
    except BaseException:
        return ''

# --------------------------------------------------------------------------
# For runtime.cpp

def _same(path):
    return os.path.normcase(os.path.abspath(path))

def use(paths):
    """Makes the plugins in `paths` those switched on, and forgets others."""
    with _lock:
        keep = set(map(_same, paths))
        for ident in [i for i, p in _plugins.items() if _same(p.path) not in keep]:
            p = _plugins.pop(ident)
            _seen[_same(p.path)] = p
        _faulty.clear()
        for path in paths:
            add(path)

def about(path, run, again, packages=''):
    """What the window shows of the plugin in `path`, switched on or not:
    (id, name, version, problem, traceback, command to install what is
    missing, readers, operations). `run`: also runs its file if needed, `again` in any
    case; otherwise the readers are those of before."""
    key = _same(path)
    with _lock:
        p = next((p for p in _plugins.values() if _same(p.path) == key), None) or _seen.get(key)
    problem = None
    try:
        if p is None:
            p = _Plugin(path)
            with _lock:
                p = _seen.setdefault(key, p)
        if run:
            with p.lock:
                if again:
                    p.stamp = None
                p.load(packages)
        elif p.stamp is None:
            p.describe()
        problem = p.problem
    except Problem as e:
        problem = e
    except Exception as e:
        problem = Problem('%s: %s' % (type(e).__name__, e))
    if p is None:
        return '', '', '', str(problem), '', '', [], []
    readers = [('%s:%s' % (p.id, r.name), r.title, r.description, list(r.extensions),
                [(s.kind, name, s.label, default, s.options())
                 for name, (s, default) in r.settings.items()])
               for r in p.readers.values()]
    return (p.id, p.name, p.version, str(problem) if problem else '',
            getattr(problem, 'trace', ''), getattr(problem, 'command', ''), readers,
            [('%s:%s' % (p.id, o.name), o.title, o.description) for o in p.operations.values()])

def add(path):
    """Makes the plugin in `path` known, without running it. Returns
    (id, problem); id is '' if it is not a plugin."""
    path = os.path.abspath(path)
    with _lock:
        same = os.path.normcase(path)
        for p in _plugins.values():
            if os.path.normcase(p.path) == same:
                return p.id, ''
        try:
            p = _seen.pop(same, None) or _Plugin(path)
            if p.id in _plugins:
                raise Problem('there is another plugin with the id %s: %s' %
                              (p.id, _plugins[p.id].path))
        except Problem as e:
            _faulty[path] = str(e)
            return '', str(e)
        except Exception as e:
            _faulty[path] = '%s: %s' % (type(e).__name__, e)
            return '', _faulty[path]
        _faulty.pop(path, None)
        _plugins[p.id] = p
        return p.id, ''

def load(ident, packages=''):
    """Runs the plugin's file if needed. Returns (names of its readers and
    operations as ImportFilePlugin() and AddOperation() take them, problem)."""
    p = _plugins[ident]
    with p.lock:
        try:
            p.load(packages)
        except Problem as e:
            return [], str(e)
        return ['%s:%s' % (ident, name) for name in [*p.readers, *p.operations]], ''

def path_of(reader):
    """The file of the plugin whose reader this is, or ''."""
    p = _plugins.get(reader.partition(':')[0])
    return p.path if p else ''

def _operation(name, packages, load=True):
    """(plugin, operation `name`); raises Problem."""
    ident, _, short = name.partition(':')
    p = _plugins.get(ident)
    if p is None:
        faulty = ''.join('. %s was not loaded: %s' % f for f in _faulty.items())
        raise Problem("the plugin '%s' is not available%s" % (ident, faulty))
    with p.lock:
        if load:
            try:
                p.load(packages)
            except Problem as e:
                raise Problem("the plugin '%s' could not be loaded: %s" % (p.name, e), e.trace)
        o = p.operations.get(short)
        if o is None:
            raise Problem("the plugin '%s' was not loaded yet" % p.name if p.module is None else
                          "the plugin '%s' %s has no operation '%s'" % (p.name, p.version, short))
        return p, o

def operation(name, load, packages=''):
    """What operation `name` is: (problem, title, description, settings,
    version and digest of the plugin). `load`: runs the plugin's file if
    needed."""
    version = sha256 = ''
    try:
        p = _plugins.get(name.partition(':')[0])
        if p is not None:
            version, sha256 = p.version, p.sha256 if p.module is not None else p.digest()
        p, o = _operation(name, packages, load)
        version, sha256 = p.version, p.sha256
    except (Problem, OSError) as e:
        return str(e), '', '', [], version, sha256
    return '', o.title, o.description, [(s.kind, n, s.label, default, s.options())
                                        for n, (s, default) in o.settings.items()], \
        version, sha256

def outputs(name, settings):
    """(problem, [(name, kind)]) of what operation `name` makes. It was
    loaded before."""
    try:
        p, o = _operation(name, '', False)
    except Problem as e:
        return str(e), []
    try:
        return '', o.outputs(o.values(settings))
    except BaseException as e:
        return '%s: %s' % (o.title, _told(e, p)), []

def calculate(name, settings, data, packages=''):
    """What read() returns, of operation `name`."""
    fail = lambda problem, trace='': (problem, [], {}, [], '', '', trace)
    try:
        p, o = _operation(name, packages)
    except Problem as e:
        return fail(str(e), e.trace)
    version, sha256 = p.version, p.sha256
    now = _api()._now
    before = getattr(now, 'warnings', None)
    now.warnings = warnings = []
    try:
        values = o.values(settings)
        return '', o.run(values, data), values, warnings, version, sha256, ''
    except BaseException as e:
        return fail('%s: %s' % (o.title, _told(e, p)), _trace(e, p))
    finally:
        now.warnings = before

def read(reader, filename, encoding, fields, packages=''):
    """Reads `filename`. Returns (problem, [(name, kind, values)], settings,
    warnings, version, sha256, traceback)."""
    ident, _, name = reader.partition(':')
    fail = lambda problem, trace='': (problem, [], {}, [], '', '', trace)
    p = _plugins.get(ident)
    if p is None:
        faulty = ''.join('. %s was not loaded: %s' % f for f in _faulty.items())
        return fail("the import plugin '%s' is not available%s" % (reader, faulty))
    with p.lock:
        try:
            p.load(packages)
        except Problem as e:
            return fail("the plugin '%s' could not be loaded: %s" % (p.name, e), e.trace)
        r = p.readers.get(name)
        if r is None:
            return fail("the plugin '%s' %s has no reader '%s'" % (p.name, p.version, name))
        version, sha256 = p.version, p.sha256
    now = _api()._now
    before = getattr(now, 'warnings', None)
    now.warnings = warnings = []
    try:
        settings = r.values(fields)
        found = r.read(os.path.abspath(filename), encoding, settings)
        return '', found, settings, warnings, version, sha256, ''
    except BaseException as e:
        return fail('%s: %s' % (r.title, _told(e, p)), _trace(e, p))
    finally:
        now.warnings = before
