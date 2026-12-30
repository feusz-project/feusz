# Feusz

Feusz makes publication-quality scientific figures. This package makes, changes
and exports its documents from Python, without a screen. The same documents can be
edited by hand in the application, for Windows, macOS and Linux, which is
[downloaded separately](https://github.com/feusz-project/feusz/releases).

```python
import feusz

doc = feusz.Document()
doc.SetData("x", [0, 1, 2, 3])
doc.SetData("y", [0, 1, 4, 9], symerr=[0.5, 0.5, 0.5, 0.5])
doc.To(doc.Add("page"))
doc.To(doc.Add("graph"))
doc.Add("xy", xData="x", yData="y")
doc.Export("figure.pdf")
doc.Save("figure.fsz")
```

- [Using Feusz from Python](https://feusz-project.github.io/feusz/python.html)
- [The manual](https://feusz-project.github.io/feusz/)
- [Source code and issues](https://github.com/feusz-project/feusz)

Feusz is an independent fork of [Veusz](https://veusz.github.io/), whose documents
it opens. It is free software under the GNU General Public License, version 3 or
later.

The wheels have the Qt and HDF5 libraries they need. Without a wheel for your
system, pip builds the package from its source. That needs a C++20 compiler,
CMake, Qt 6.8 or newer and HDF5: see
[Development](https://feusz-project.github.io/feusz/development.html).
