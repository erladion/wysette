# Printing a pydata-sphinx-theme site

Two ways to put a Sphinx site built with pydata-sphinx-theme on paper. A page
printed from the browser (Ctrl+P or File → Print) gets the PDF's page setup. A PDF
button in each page's header gives the whole manual, as `wysette-cli` makes it. Tested
with pydata-sphinx-theme 0.25 and Sphinx 9.1.

## The files

Copy them into the folder with `conf.py`:

| File | What it does |
|---|---|
| `_static/print.css` | The PDF's page setup when a page is printed: A4, its margins, its text and heading sizes, page breaks that keep headings with their text and tables and notes whole, "page / pages" at the foot. Hides what pydata leaves on paper (the sidebars, the footer, the back-to-top button) and the shadows that print as black boxes. |
| `_static/print.js` | The manual's name and the page's title in the headers (CSS can't take them from the page), and the light theme on paper when the reader has the dark one. |
| `_templates/pdf-link.html` | The PDF button in the page's header. |
| `conf-additions.py` | What to add to `conf.py`. |
| `.wysette.toml` | `site_css = false`: `print.css` is for the website's pages, and would change the PDF's look. |

Change `Harbor.pdf` in `conf-additions.py` to the PDF's name.

## Building

Make the PDF first, so Sphinx copies it to the site's top:

```sh
mkdir -p docs/_pdf
wysette-cli --export-pdf docs --output docs/_pdf/Harbor.pdf
sphinx-build -b html docs docs/_build/html
```

The headers and footers are CSS page margin boxes: Chrome and Edge 131 or newer show
them. Other browsers print the rest of the page setup, with their own headers and
footers.
