
(async (opts) => {
  const main = document.querySelector('[role="main"]') || document.body;
  // What the website puts around the content (a template's banner, header or footer)
  // isn't printed: anything before the cover would take a page of its own.
  for (let el = main; el !== document.body && el.parentElement; el = el.parentElement) {
    for (const other of el.parentElement.children) if (other !== el) other.classList.add('pdf-hidden');
  }
  const isMarker = (el) => el && el.tagName === 'SPAN' && el.id.startsWith('document-');
  // The page (document) an element came from: the section after a document-… marker.
  const docOf = (el) => {
    for (let s = el.closest('section'); s; s = s.parentElement && s.parentElement.closest('section')) {
      if (isMarker(s.previousElementSibling)) return s.previousElementSibling.id.slice('document-'.length);
    }
    return opts.rootDoc;
  };
  const depth = (el) => {
    let d = 0;
    for (let x = el; x && x !== main; x = x.parentElement) if (x.tagName === 'SECTION') d++;
    return d;
  };
  const headingOf = (s) => [...s.children].find((c) => /^H[1-6]$/.test(c.tagName));
  const textOf = (el) => el.textContent.replace(/\s+/g, ' ').trim();

  for (const a of main.querySelectorAll('a.headerlink')) a.remove();

  // Ids are unique within a page, not across pages: later ones get a number.
  const ids = new Map(); // "doc#id" → the id now
  const taken = new Set([...main.querySelectorAll('[id^="document-"]')].map((m) => m.id));
  for (const el of main.querySelectorAll('[id]')) {
    if (isMarker(el)) continue;
    const old = el.id;
    let id = old;
    for (let n = 2; taken.has(id); n++) id = old + '-' + n;
    taken.add(id);
    ids.set(docOf(el) + '#' + old, id);
    el.id = id;
  }
  // Links to other pages are written "#document-<page>#<id>" (or "#document-<page>").
  for (const a of main.querySelectorAll('a[href^="#"]')) {
    const href = decodeURIComponent(a.getAttribute('href').slice(1));
    const m = /^document-([^#]+)(?:#(.+))?$/.exec(href);
    const page = m && document.getElementById('document-' + m[1]);
    const start = page && page.nextElementSibling && page.nextElementSibling.id ? page.nextElementSibling.id : 'document-' + (m && m[1]);
    const target = m ? (m[2] ? ids.get(m[1] + '#' + m[2]) || m[2] : start) : ids.get(docOf(a) + '#' + href) || href;
    a.setAttribute('href', '#' + target);
  }

  const sections = [...main.querySelectorAll('section')];
  const root = sections.find((s) => depth(s) === 1);
  // Chapters: the pages in the root page's contents, each from a new PDF page, on a
  // page style of its own (for {chapter} in the margins).
  const chapters = sections.filter((s) => depth(s) === 2 && isMarker(s.previousElementSibling) && headingOf(s));
  chapters.forEach((s, i) => {
    s.classList.add('pdf-chapter');
    s.style.page = 'pdf-c' + i;
  });
  const numbering = chapters.length ? opts.numbering : 'cover';

  const h1 = root && headingOf(root);
  let manual = opts.title || (h1 ? textOf(h1) : document.title.trim());
  // The PDF's own placeholders, then the project's variables; anything else is left as written.
  const fill = (text, chapter) =>
    text.replace(/\{(\w+)\}/g, (all, name) => {
      const own = { title: manual, date: opts.date, version: opts.version, release: opts.release, project: opts.project, chapter: chapter || '' };
      return Object.hasOwn(own, name) ? own[name] : Object.hasOwn(opts.variables, name) ? opts.variables[name] : all;
    });
  // The title may say {version}, {release} or {date} too.
  manual = fill(manual);

  // The cover: the logo, the title, the subtitle and a note at its foot. The root
  // page's title is taken out of the outline, so chapters are its top level.
  const cover = document.createElement('div');
  cover.className = 'pdf-title';
  cover.style.page = 'pdf-cover';
  const paper = opts.paperSize;
  // A part moved from its usual place: where it was put, in mm from the page's corner.
  // (The title's box holds the subtitle too, unless that's been moved by itself; its
  // size is the title's own.)
  const place = (el, part, sized = el) => {
    const at = opts.coverPlaces[part];
    if (!at) return;
    Object.assign(el.style, { position: 'absolute', margin: '0', left: at.x + 'mm', top: at.y + 'mm' });
    if (part === 'logo') {
      if (at.width != null) Object.assign(el.style, { width: at.width + 'mm', maxWidth: 'none', maxHeight: 'none', height: 'auto' });
    } else {
      el.style.width = (at.width ?? paper.width - at.x - 20) + 'mm';
      if (at.size != null) sized.style.fontSize = at.size + 'pt';
      if (at.align) el.style.textAlign = at.align;
    }
  };
  if (opts.coverLogo) {
    const img = document.createElement('img');
    img.className = 'pdf-cover-logo';
    img.src = opts.coverLogo;
    place(img, 'logo');
    cover.append(img);
  }
  const text = (cls, content) => {
    const div = document.createElement('div');
    div.className = cls;
    div.textContent = content;
    return div;
  };
  const block = document.createElement('div');
  block.className = 'pdf-title-block';
  const title = text('pdf-title-text', manual);
  const subtitle = text('pdf-subtitle', fill(opts.subtitle));
  block.append(title);
  if (opts.coverPlaces.subtitle) {
    place(subtitle, 'subtitle');
    subtitle.style.marginTop = '0';
  } else block.append(subtitle);
  place(block, 'title', title);
  const note = text('pdf-note', fill(opts.note));
  place(note, 'note');
  cover.append(block, ...(opts.coverPlaces.subtitle ? [subtitle] : []), note);
  Object.assign(cover.style, { width: paper.width + 'mm', height: paper.height + 'mm', padding: '22mm 20mm 20mm' });
  if (opts.coverBackground) cover.style.backgroundImage = 'url("' + opts.coverBackground + '")';
  if (opts.coverColor) {
    cover.style.color = opts.coverColor;
    cover.classList.add('pdf-title-colored');
  }
  for (const g of opts.coverImages) {
    const img = document.createElement('img');
    img.className = 'pdf-cover-image';
    img.src = g.src;
    Object.assign(img.style, { left: g.x + 'mm', top: g.y + 'mm', width: g.width + 'mm', height: g.height == null ? 'auto' : g.height + 'mm' });
    cover.append(img);
  }
  if (h1) h1.remove();

  // The contents: links to sections, with room for page numbers (filled in after a
  // first print, without changing the layout).
  const toc = document.createElement('nav');
  toc.className = 'pdf-toc';
  toc.style.page = 'pdf-front';
  toc.innerHTML = '<div class="pdf-toc-title">Contents</div>';
  const entries = [];
  for (const s of sections) {
    const level = depth(s) - 1;
    const h = headingOf(s);
    if (level < 1 || level > opts.tocDepth || !h || !s.id) continue;
    const a = document.createElement('a');
    a.className = 'pdf-toc-entry pdf-toc-l' + level;
    a.href = '#' + s.id;
    a.innerHTML = '<span class="pdf-toc-text"></span><span class="pdf-toc-dots"></span><span class="pdf-toc-page"></span>';
    a.firstChild.textContent = textOf(h);
    toc.append(a);
    entries.push({ a, h });
  }
  // The root page's own text, before the chapters, goes with the front pages.
  for (const el of root ? root.children : []) {
    if (chapters.some((c) => el === c || el.contains(c))) break;
    el.style.page = 'pdf-front';
  }
  // The markers between pages (links now go to the pages' sections): on no page
  // style of their own, they'd each get a blank page.
  for (const m of main.querySelectorAll('[id^="document-"]')) if (isMarker(m)) m.style.display = 'none';
  main.prepend(cover, toc);

  // Headers and footers: CSS page margin boxes (the cover has no margins: drawn on it,
  // when it has them). With numbering from the content, the front pages aren't counted
  // or numbered, and slots with {page} or {pages} stay empty there.
  const style = document.createElement('style');
  document.head.append(style);
  const str = (t) => '"' + t.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\A ') + '"';
  const content = (template, chapter, pages) => {
    const parts = [];
    for (const piece of template.split(/(\{(?:page|pages|logo)\})/)) {
      if (piece === '{page}') parts.push('counter(page)');
      else if (piece === '{pages}') parts.push(pages == null ? 'counter(pages)' : str(String(pages)));
      else if (piece === '{logo}') opts.marginLogo && parts.push('url("' + opts.marginLogo + '")');
      else if (piece) parts.push(str(fill(piece, chapter)));
    }
    return parts.length ? parts.join(' ') : 'none';
  };
  const SLOTS = ['top-left', 'top-center', 'top-right', 'bottom-left', 'bottom-center', 'bottom-right'];
  const box = 'font-family: ' + opts.fonts.text + '; font-size: 8.5pt; color: #57606a;';
  const templates = [...opts.header, ...opts.footer];
  const counts = (template) => /\{pages?\}/.test(template);
  const boxes = (chapter, pages, unnumbered) =>
    SLOTS.map((slot, i) => '@' + slot + ' { content: ' + (unnumbered && counts(templates[i]) ? 'none' : content(templates[i], chapter, pages)) + '; ' + box + ' }').join(' ');
  const blank = SLOTS.map((slot) => '@' + slot + ' { content: none; }').join(' ');
  const skip = numbering === 'content' ? 'counter-increment: page 0; ' : '';

  // The cover's, drawn on it: its page has no margins (for its background).
  const coverSlots = [];
  if (opts.headersOn === 'all') {
    for (const row of ['top', 'bottom']) {
      const div = document.createElement('div');
      div.className = 'pdf-cover-margin pdf-cover-' + row;
      for (let i = 0; i < 3; i++) coverSlots.push(div.appendChild(document.createElement('span')));
      cover.append(div);
    }
  }
  const drawCover = (pages) =>
    coverSlots.forEach((span, i) => {
      span.replaceChildren();
      if (numbering === 'content' && counts(templates[i])) return;
      for (const piece of templates[i].split(/(\{(?:page|pages|logo)\})/)) {
        if (piece === '{logo}') {
          if (!opts.marginLogo) continue;
          const img = document.createElement('img');
          img.src = opts.marginLogo;
          span.append(img);
        } else if (piece) span.append(piece === '{page}' ? '1' : piece === '{pages}' ? (pages == null ? '' : String(pages)) : fill(piece, ''));
      }
    });

  window.__pdfMargins = (pages) => {
    let css = '@page { size: ' + opts.paper + '; margin: 22mm 20mm 20mm; ' + boxes('', pages, false) + ' }';
    css += ' @page pdf-cover { margin: 0; ' + skip + blank + ' }';
    const front = numbering === 'content' ? (opts.headersOn === 'numbered' ? blank : boxes('', pages, true)) : boxes('', pages, false);
    css += ' @page pdf-front { ' + skip + front + ' }';
    chapters.forEach((s, i) => (css += ' @page pdf-c' + i + ' { ' + boxes(textOf(headingOf(s)), pages, false) + ' }'));
    style.textContent = css;
    drawCover(pages);
  };
  window.__pdfMargins(null);

  // Fonts: the project's files, and the families chosen.
  const faces = document.createElement('style');
  faces.textContent = opts.fonts.faces;
  document.head.append(faces);
  const vars = document.documentElement.style;
  vars.setProperty('--pdf-font', opts.fonts.text);
  vars.setProperty('--pdf-heading-font', opts.fonts.heading);
  vars.setProperty('--pdf-code-font', opts.fonts.code);

  // Everything loaded: images (lazy ones too), fonts and math.
  for (const img of document.images) img.loading = 'eager';
  await Promise.all([...document.images].map((img) => (img.complete ? null : new Promise((r) => { img.onload = img.onerror = r; }))));
  await Promise.all([...document.fonts].map((f) => f.load().catch(() => null)));
  await document.fonts.ready;
  if (window.MathJax && MathJax.startup && MathJax.startup.promise) await Promise.race([MathJax.startup.promise, new Promise((r) => setTimeout(r, 15000))]);

  const headings = [...main.querySelectorAll('h1, h2, h3, h4, h5, h6')].filter((h) => h.getClientRects().length);
  window.__pdfNumber = (pages) => {
    for (const { a, h } of entries) {
      const page = pages[headings.indexOf(h)];
      a.lastChild.textContent = page > 0 ? String(page) : '';
    }
  };
  return {
    headings: headings.map(textOf),
    firstChapter: numbering === 'content' ? headings.indexOf(headingOf(chapters[0])) : -1,
  };
})(__WYSETTE_LAYOUT_OPTIONS__)
