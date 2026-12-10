# Add to the project's conf.py (pydata-sphinx-theme). Merge with what it already has:
# templates_path, html_static_path and html_theme_options are often set already.

# Printing a page: the PDF's page setup (_static/print.css, _static/print.js).
html_static_path = ["_static"]
html_css_files = [("print.css", {"media": "print"})]
# Deferred: Sphinx puts scripts in the page's head, before the article exists.
html_js_files = [("print.js", {"defer": "defer"})]

# The whole manual's PDF, made by wysette-cli into _pdf/ before this build, at the
# site's top, with a PDF button in each page's header.
html_extra_path = ["_pdf"]
html_context = {"pdf_file": "Harbor.pdf"}
templates_path = ["_templates"]
html_theme_options = {"article_header_end": ["pdf-link"]}
