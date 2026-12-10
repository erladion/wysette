// Printing a page of the manual: the manual's name and the page's title in the
// headers (CSS can't take them from the page), and the light theme on paper.
(() => {
  // Only in the pydata theme: not in Wysette's own one-page build of the PDF.
  if (!document.querySelector('.bd-article')) {
    return;
  }
  const quote = (s) => '"' + s.replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"';
  const textOf = (el) => {
    if (!el) {
      return '';
    }
    const copy = el.cloneNode(true);
    copy.querySelectorAll('.headerlink').forEach((a) => a.remove());
    return copy.textContent.replace(/\s+/g, ' ').trim();
  };
  const box = 'font-family: "Noto Sans", "DejaVu Sans", Arial, sans-serif; font-size: 8.5pt; color: #57606a;';
  const manual = textOf(document.querySelector('.navbar-brand .logo__title'));
  const page = textOf(document.querySelector('.bd-article h1'));
  const style = document.createElement('style');
  style.media = 'print';
  style.textContent = `@page { @top-left { content: ${quote(manual)}; ${box} } @top-right { content: ${quote(page)}; ${box} } }`;
  document.head.append(style);

  // A dark page would print dark: paper gets the light theme.
  let theme = null;
  addEventListener('beforeprint', () => {
    theme = document.documentElement.dataset.theme;
    document.documentElement.dataset.theme = 'light';
  });
  addEventListener('afterprint', () => {
    if (theme) {
      document.documentElement.dataset.theme = theme;
    }
  });
})();
