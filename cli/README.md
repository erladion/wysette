# wysette-cli

A Sphinx project's PDF from the command line, made as Wysette's File → Export PDF
makes it, without Electron: for CI. C++17 with Qt Core, Qt 6 or 5.15; Chrome or
Chromium (131 or newer) prints the PDF.

```sh
cmake -S cli -B cli/build -DCMAKE_PREFIX_PATH=~/Qt/6.11.2/gcc_64
cmake --build cli/build
cli/build/wysette-cli --export-pdf docs --python .venv/bin/python --output manual.pdf
```

Without `CMAKE_PREFIX_PATH` CMake uses the system's Qt: Qt 6 if it has it, else
Qt 5.15 (Debian and Ubuntu: `qtbase5-dev`). The first configure downloads toml++
(header-only) from GitHub.

The options are the app's `--export-pdf` ones, with `--chrome` (or `$WYSETTE_CHROME`)
for the browser; `--help` lists them.

## How it matches the app

- **The layout is the app's own code.** `assets/` holds the layout script and print
  stylesheet from `src/main/pdf/layout.ts`, written by `npx tsx scripts/cli-assets.ts`.
  `test/cli-assets.test.ts` fails when they're out of date.
- **The build is the app's.** `resources/sphinx/mysteditor_build.py --pdf` is
  embedded and run with the project's Python.
- **The print is Chromium's**, with the options Electron's `printToPDF` gets (tagged
  PDF, document outline, the CSS page size), over the DevTools protocol on pipes.
- **The page numbers in the contents** come from the first print's outline, read
  by `src/PdfOutline.cpp`. It reads what Chromium writes (PDF 1.4, a classic xref
  table, uncompressed dictionaries), so no PDF library is needed. If it can't read
  the outline, the PDF is still made, without the contents' page numbers.
- **The settings** are read from `.wysette.toml` as the app reads them, with the
  same warnings, for the parts that concern the PDF: `[pdf]`, `[sphinx.env]` and
  unknown sections. Mistakes in `[directives]`, `[roles]`, `[tables]` and
  `[conditions]` aren't reported.

## Not yet

- Windows: Chrome is started with `posix_spawn` and pipes on descriptors 3 and 4.
- Setting up a Python environment from the project's requirements, as the app does
  with uv: give `--python`, or have a virtualenv in or above the project.

## Printing the website too

`examples/pydata/` gives a pydata-sphinx-theme site the PDF's page setup when a page
is printed from the browser, and a button for the whole manual's PDF.
