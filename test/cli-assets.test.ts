// The C++ command line's copy of the PDF layout (cli/assets) is the app's own.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { expect, test } from 'vitest';
import { ASSETS_DIR, cliAssets } from '../scripts/cli-assets.js';

test('cli/assets is current (npx tsx scripts/cli-assets.ts writes it)', () => {
  for (const [name, text] of Object.entries(cliAssets())) expect(readFileSync(join(ASSETS_DIR, name), 'utf8'), name).toBe(text);
});
