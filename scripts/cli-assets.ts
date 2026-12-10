// What the C++ command line (cli/) shares with the app's PDF export: the layout script
// and print stylesheet (src/main/pdf/layout.ts), and the constants they're built on.
// Written to cli/assets/, which the C++ build embeds; run after changing layout.ts:
//
//   npx tsx scripts/cli-assets.ts
//
// test/cli-assets.test.ts checks that the files there are current.
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { PAPER_MM, PDF_MARGIN_MM } from '../src/core/editor-config.js';
import { CODE_FONTS, layoutScript, PRINT_CSS, TEXT_FONTS, type LayoutOptions } from '../src/main/pdf/layout.js';

// Stands for the options' JSON in layout.js: the command line puts its own there.
export const OPTIONS_PLACEHOLDER = '__WYSETTE_LAYOUT_OPTIONS__';

export function cliAssets(): Record<string, string> {
  const sample: LayoutOptions = {
    rootDoc: 'index',
    paper: 'A4',
    title: null,
    subtitle: '',
    note: '',
    coverLogo: null,
    coverBackground: null,
    coverColor: null,
    coverImages: [],
    coverPlaces: {},
    marginLogo: null,
    header: ['', '', ''],
    footer: ['', '', ''],
    fonts: { text: '', heading: '', code: '', faces: '' },
    headersOn: 'numbered',
    numbering: 'content',
    tocDepth: 2,
    date: '',
    project: '',
    version: '',
    release: '',
    variables: {},
  };
  const script = layoutScript(sample);
  const json = `(${JSON.stringify({ ...sample, paperSize: PAPER_MM[sample.paper] })})\n`;
  if (!script.endsWith(json)) throw new Error('layoutScript no longer ends with its options: update scripts/cli-assets.ts');
  return {
    'layout.js': `${script.slice(0, -json.length)}(${OPTIONS_PLACEHOLDER})\n`,
    'print.css': PRINT_CSS,
    'constants.json': `${JSON.stringify({ textFonts: TEXT_FONTS, codeFonts: CODE_FONTS, paperMm: PAPER_MM, marginMm: PDF_MARGIN_MM }, null, 2)}\n`,
  };
}

export const ASSETS_DIR = join(import.meta.dirname, '..', 'cli', 'assets');

if (process.argv[1] && import.meta.filename === process.argv[1]) {
  for (const [name, text] of Object.entries(cliAssets())) writeFileSync(join(ASSETS_DIR, name), text);
}
