# SPDX-License-Identifier: GPL-3.0-or-later
"""The manual's page of the example figures, written from the index in
examples/gallery/README.md into docs/gallery.md (not in git) before Sphinx
reads it. The examples under "More Examples" there are not shown. What is wrong with the index ends the build."""

import re
from pathlib import Path

GALLERY = Path(__file__).resolve().parents[2] / "examples" / "gallery"

# the sections, and a word of the fields in the index that go there (the
# first that fits; the last section takes the others)
SECTIONS = (
    ("Space", ("astro", "cosmology", "celestial")),
    ("Life sciences and medicine", ("bio", "medic", "epidem", "genomics", "pharma", "neuro",
                                    "zoology")),
    ("Earth and climate", ("climate", "geophys", "seismo", "meteor", "ocean")),
    ("Chemistry and materials", ("chemi", "material", "metal", "crystal", "spectroscopy",
                                 "surface", "polymer")),
    ("Physics and engineering", ("",)),
)

# the mathematics in the index, for captions and alternative texts
MATHS = ((r"\to", "→"), (r"\gamma", "γ"), (r"\ell", "ℓ"), ("^*", "*"), ("_{z^2}", " z²"),
         ("_m", "ₘ"))


def _plain(text):
    def maths(m):
        out = m[1]
        for tex, char in MATHS:
            out = out.replace(tex, char)
        if re.search(r"[\\{}^_]", out):
            raise ValueError(f"mathematics not known to docs/_ext/gallery_page.py: {m[1]}")
        return out
    return re.sub(r"\$([^$]*)\$", maths, text.replace("**", "")).strip()


def _escaped(text):
    """`text` as it is in Markdown (the * of Z* would end the bold)."""
    return re.sub(r"([\\`*_\[\]<>])", r"\\\1", text)


def figures():
    """[(name of the files, title, field, [(what, data file)])] of the index."""
    out, others, shown = [], set(), True
    for line in (GALLERY / "README.md").read_text(encoding="utf-8").splitlines():
        shown = shown and line != "## More Examples"
        if not re.match(r"\| \d+ \|", line):
            continue
        cells = [c.strip() for c in line.strip("|").split(" | ")]
        links = re.findall(r"\[([^]]*)\]\(([^)]*)\)", cells[-1])
        name = next(f for _, f in links if f.endswith(".fsz"))[:-4]
        for _, file in links:
            if not (GALLERY / file).is_file():
                raise FileNotFoundError(f"in the index of the gallery, but not there: {file}")
        if not shown:
            others.add(name)
            continue
        out.append((name, _plain(cells[1]), _plain(cells[2]),
                    [(_plain(t).strip("`"), f) for t, f in links
                     if not f.endswith((".fsz", ".png"))]))
    missing = {f.stem for f in GALLERY.glob("*.fsz")} - {f[0] for f in out} - others
    if missing:
        raise ValueError(f"not in the index of the gallery: {', '.join(sorted(missing))}")
    return out


def section(field):
    return next(s for s, words in SECTIONS if any(w in field.lower() for w in words))


def page():
    all_figures = figures()
    lines = [
        "# Gallery", "",
        f"{len(all_figures)} figures made with Feusz, from different sciences. Click on a "
        "picture to see it larger. To open", "a figure in Feusz, download the document "
        "(`.fsz`) and its data files into one folder: Feusz reads the data when it opens the "
        "document. The folder",
        "[examples/gallery](https://github.com/feusz-project/feusz/tree/main/examples/gallery) has all "
        "of them, and lists", "what each figure shows of Feusz.", "",
        "The data are simulated or illustrative values, not results to cite.", ""]
    for name, _ in SECTIONS:
        lines += [f"## {name}", "", "````{container} gallery", ""]
        for stem, title, field, data in all_figures:
            if section(field) != name:
                continue
            files = [("document", stem + ".fsz")] + [
                (("data" if t.startswith(".") else t), f) for t, f in data]
            lines += [f"```{{figure}} ../examples/gallery/{stem}.png",
                      f":alt: {title}", f":target: _images/{stem}.png", ":loading: lazy", "",
                      f"**{_escaped(title)}**", "", field + "<br>" +
                      " · ".join(f"[{t}](../examples/gallery/{f})" for t, f in files),
                      "```", ""]
        lines += ["````", ""]
    return "\n".join(lines)


def write(app):
    file = Path(app.srcdir) / "gallery.md"
    text = page()
    if not file.exists() or file.read_text(encoding="utf-8") != text:
        file.write_text(text, encoding="utf-8", newline="\n")


def setup(app):
    app.connect("builder-inited", write)
    return {"parallel_read_safe": True}
