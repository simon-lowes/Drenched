// How long the interface takes to show a change, in milliseconds, in each look: Mix turned, Decay
// turned, and the pointer moved from one control to another. Each time runs from the change to the
// second frame after it, so 33 is the least there can be. A table to read, not a test: it depends on
// the computer. "A redraw touches only what has changed" in interface.test.mjs is the test that keeps
// it short.
//
//   DRENCHED_UI_BROWSER=webkit node redraw-times.mjs [look ...]

import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import * as browsers from 'playwright';

const page0 = pathToFileURL (path.resolve (path.dirname (fileURLToPath (import.meta.url)), '../../source/ui/index.html')).href;
const everyLook = ['anodised', 'section', 'catalogue', 'field', 'vitrine', 'signal', 'aperture', 'contact', 'strata', 'rotunda', 'material', 'folio'];
const looks = process.argv.length > 2 ? process.argv.slice (2) : everyLook;
const engine = process.env.DRENCHED_UI_BROWSER || 'chromium';
const browser = await browsers[engine].launch();

console.log (engine + ' ' + browser.version() + ', ' + process.platform + ' ' + process.arch);
console.log ('look       ' + ['Mix', 'Decay', 'pointer'].map (s => s.padStart (8)).join (''));

for (const look of looks)
{
    // At two pixels to a point, as on nearly every Mac
    const page = await browser.newPage ({ viewport: { width: 1200, height: 760 }, deviceScaleFactor: 2 });
    await page.goto (page0 + '#' + look);
    await page.waitForTimeout (900);

    const times = await page.evaluate (async () =>
    {
        const frame = () => new Promise (requestAnimationFrame), bands = st.bands.slice(), controls = [...document.querySelectorAll ('[data-knob]')];
        const middle = async (change) =>
        {
            const took = [];

            for (let i = 0; i < 9; ++i)
            {
                const start = performance.now();
                change (i);
                await frame();
                await frame();
                took.push (performance.now() - start);
            }

            return took.sort ((a, b) => a - b)[4];
        };

        return [await middle (i => { st.mix = 20 + i * 7; schedule(); }),
                await middle (i => { st.bands = bands.map (b => b * (1 + 0.03 * i)); st.rbands = st.bands.slice(); schedule(); }),
                await middle (i => controls[i % controls.length].dispatchEvent (new PointerEvent ('pointerover', { bubbles: true })))];
    });

    console.log (look.padEnd (11) + times.map (t => t.toFixed (0).padStart (8)).join (''));
    await page.close();
}

await browser.close();
