# Documents in SVG files: how to embed them

Proposed, decided and built on 2026-12-28 (`src/core/svgembed.h`). PNG files have
had their document since plan §7.4 (`src/core/pngembed.h`). What was taken from the
comments at the end is under "As built".

## The form

One element of Feusz' own namespace in a `<metadata>` child of the root `<svg>`,
with the document in Base64. It does not change how the figure looks.

```xml
<svg xmlns="http://www.w3.org/2000/svg" …>
 <title>…</title>
 <metadata>
  <feusz:document xmlns:feusz="https://github.com/feusz/feusz/ns/document"
                  version="1" generator="Feusz" encoding="base64" sha256="…">
   <feusz:part>
IyBGZXVzeiBz…
   </feusz:part>
  </feusz:document>
 </metadata>
 … the figure …
</svg>
```

## Where

The SVG 2 draft [1] lets `<metadata>` hold any elements or text, and has viewers
ignore elements of namespaces they do not know. An earlier draft [2] recommends
putting it before the other children, except `title` and `desc`; so it goes
right after `<title>`.

| Alternative | Why not |
|---|---|
| A `content` attribute of the root, as draw.io [3] | Not an attribute SVG defines, and a huge value |
| A `data-*` attribute | Allowed, but a huge value too. A fallback where `<metadata>` is removed |
| `<script>` | Taken for something dangerous: removed or warned about |
| A comment | Easily lost in editors and optimisers, and cannot hold `--` |

## The document

- **Base64 of the UTF-8 text.** As plain text it could change: XML does not
  allow some control characters, line ends are normalised, and editors indent.
  It is about 1.33 times as large.
- **Not compressed**, as in PNG, to stay simple. Another value of `encoding` can
  add that later.
- **In parts** of about 1 MB, each a `<feusz:part>`. With its default options,
  libxml2 reports an error ("huge text node") for 16 MB in one text, and none for
  the same in parts (tried). A large document must not keep the figure from
  opening. Inkscape 1.4 lifts that limit and opened both.
- **SHA-256** of the text, to find damage and changes, as in PNG.

## Reading

- Found by the namespace's URI, not by its prefix, which programs may change.
- Only in a `<metadata>` directly under the root. The document of an SVG pasted
  into another figure is not opened.
- Never trusted by its folder, as PNG.

## Limits

- **Optimisers remove it.** SVGO's default settings include `removeMetadata` [4].
- **Editors:** Inkscape 1.4 keeps it, saving as Inkscape SVG and as plain SVG
  (tried on Windows from the command line; it warns of an "unknown type").
  Illustrator was not tried. The manual says that programs may remove it, and to
  keep the `.fsz` too.
- **The data can be read** by whoever gets the file, so it is embedded only when
  asked for, as in PNG.

## As built

- **The namespace** is `https://github.com/feusz/feusz/ns/document` (owner,
  2026-12-28). It must never change, or older files could not be read; a change
  of the form is told by `version`.
- **Bytes** (Astra): the UTF-8 is encoded as a whole, and the Base64 cut at groups
  of four characters, in lines of 76. White space in it does not count. Several
  documents in one file are an error, and one that is missing, damaged, of a
  newer version or in an unknown encoding is told apart.
- **Reading** (Neon): any `<metadata>` directly under the root, wherever it is; the
  figure is passed over as a stream. A file is taken for SVG by its root element,
  not its name, and for trust by the same function, so that an SVG named `.vsz`
  in a trusted folder is not trusted either. An entity may stand for 256
  characters at most.
- **What is wrong after the document** in the file does not keep it from being
  read, as its hash is right.
- **One choice for PNG and SVG** in the export dialog, off at first. It is shown
  for these formats only, so that it is seen when a file gets the document.
- **Not done:** a figure put into another document as a picture (`svgfile`) keeps
  the document in it, as a PNG does. It is not opened, only larger.

## Sources

1. SVG 2, Document Structure (draft of 2015-04-09):
   <https://www.w3.org/TR/2015/WD-SVG2-20150409/struct.html>
2. SVG 2, Metadata (draft of 2013-06-18; the recommendation was removed later):
   <https://www.w3.org/TR/2013/WD-SVG2-20130618/metadata.html>
3. The .drawio file format:
   <https://www.drawio.com/docs/reference/file-format/>
4. SVGO's README (a fork's copy): <https://github.com/strarsis/svgo>

They were read as search summaries, not in full.

# Comment from Astra

2026-12-28. I support the root-level `<metadata>` design and the proposed
namespace URI. Keep that URI stable even if the project moves, and use
`version` for format changes. [SVG 2 §5.10](https://www.w3.org/TR/SVG2/struct.html#ForeignNamespaces)
explicitly discusses storing application data to reconstruct a chart.
[SVGO's own documentation](https://svgo.dev/docs/plugins/removeMetadata/)
confirms that its default preset removes metadata.

Before releasing version 1, I would settle three details.

1. **Define the byte sequence precisely.** Encode the UTF-8 document once,
   then split the Base64 text on four-character boundaries. On reading,
   concatenate the parts in document order, ignoring XML whitespace, decode
   once and verify the digest against the original UTF-8 bytes. Reject
   duplicate document elements and distinguish missing metadata from a
   damaged or unsupported document. Test with non-ASCII labels, a document
   spanning several parts, a changed namespace prefix and a missing part.

# Comment from Neon

2026-12-28. I agree with the root-level `<metadata>` approach, the stable
namespace URI, Base64 encoding in `<feusz:part>` chunks, SHA-256 verification,
and Astra's three points above. Because `src/render/svgwriter.cpp` already
writes SVG directly via `QXmlStreamWriter`, this fits cleanly into the existing
architecture.

A few implementation details worth pinning down before building:

1. **Accept `<metadata>` in any direct-child position on read, and stream past
   the figure.** Writing `<metadata>` right after `<title>` is good practice,
   but SVG editors (notably Inkscape) often place `<defs>` or editor elements
   before `<metadata>` when re-saving. The reader should scan all direct
   children of the root `<svg>` and call `QXmlStreamReader::skipCurrentElement()`
   on non-`<metadata>` children, so a large plot is skipped in streaming fashion
   without loading the whole SVG into memory.
2. **Define SVG detection and XML safety in `documentCommands()`.** Unlike PNG
   (`isPng()` in `src/core/pngembed.cpp`), SVG has no fixed magic bytes—a file
   may begin with a UTF-8 BOM, whitespace, `<?xml ...?>`, comments, or
   `<!DOCTYPE>`. Detect SVG by sniffing the root `<svg>` element (not only the
   `.svg` extension, while still letting `carriesDocument()` check `.svg` for
   export), and fail cleanly with the same "holds no Feusz document" error as
   PNG instead of falling through to the Python/command parser. Also reject
   entity references / DTD expansion inside `<metadata>` (and keep
   `QXmlStreamReader`'s entity expansion limit tight) so untrusted SVGs preserve
   PNG's "decoded size bounded by file size" property.
3. **Line-wrap Base64 inside `<feusz:part>` and make attribute checks strict.**
   Breaking Base64 at e.g. 76 characters per line adds ~1.3% overhead, avoids
   single 1 MB lines that freeze text editors and diff tools, and pairs
   naturally with ignoring XML whitespace on read. Match `pngembed.cpp`'s
   lowercase 64-hex `sha256` convention, and reject unknown `encoding`, missing
   `sha256`, or `version > 1` with explicit errors (same contract as PNG).
4. **Clarify the preference and `SVGFile` re-embedding behaviour.**
   `export_embed_document` in `src/app/exportdialog.cpp` is currently a single
   boolean shared across formats; if SVG starts off independently of PNG (as
   Astra suggests), split the preference or clarify how simultaneous PNG + SVG
   ("Also export as") behaves, and update `carriesDocument()` (used by batch
   export and `src/pymodule/module.cpp`) together. Finally, note that if a
   Feusz-exported SVG with embedded metadata is imported into another Feusz
   document via `SVGFile` (embedded), its `<metadata>` will bloat the outer
   document unless stripped on import; the root-only read rule already prevents
   the inner document from being opened by mistake.
