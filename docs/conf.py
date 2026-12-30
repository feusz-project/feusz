# SPDX-License-Identifier: GPL-3.0-or-later
# The manual: python -m sphinx -W -b html docs out/manual
# (docs/requirements.txt has what it needs; Feusz need not be built)
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE / "_ext"), str(HERE.parent / "src" / "pymodule")]

project = "Feusz"
copyright = "Takuro Hosomi and Feusz / Veusz contributors"
release = version = re.search(r'^version = "(.+)"', (HERE.parent / "pyproject.toml").read_text(
    encoding="utf-8"), re.M).group(1)

extensions = ["myst_parser", "sphinx.ext.autodoc", "widget_pages", "gallery_page"]
# (veusz.md is read in the repository only)
exclude_patterns = ["_ext", "_static", "requirements.txt", "veusz.md"]
html_theme = "furo"
html_static_path = ["_static"]
html_css_files = ["gallery.css"]
html_title = "Feusz"
html_baseurl = "https://feusz-project.github.io/feusz/"
html_favicon = "../src/app/appicon/feusz.svg"
html_theme_options = {
    # (the site has the manual of the main branch, ahead of the releases)
    "announcement": "Manual of the development version",
}

myst_heading_anchors = 4
# the compiled part of the package, for reading the descriptions only
autodoc_mock_imports = ["feusz._core"]
autodoc_member_order = "bysource"
smartquotes = False  # (commands are copied from here)
default_role = "code"  # (`name` in the docstrings)


# the pages link to others of the repository, for reading them there
def _outside(app, docname, source):
    source[0] = re.sub(r"\]\(\.\./((?!examples/)[^)]+)\)",
                       r"](https://github.com/feusz-project/feusz/blob/main/\1)", source[0])
    source[0] = source[0].replace(
        "](veusz.md", "](https://github.com/feusz-project/feusz/blob/main/docs/veusz.md")


def setup(app):
    app.connect("source-read", _outside)
