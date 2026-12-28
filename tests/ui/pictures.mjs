// Takes a picture of every look, Studio and Stage, and of the windows in one of them, to see how the
// interface is drawn by a browser this computer hasn't got: CI keeps the ones from a Mac for three days.
//
//   DRENCHED_UI_BROWSER=webkit node pictures.mjs FOLDER

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import * as browsers from 'playwright';

const here = path.dirname (fileURLToPath (import.meta.url));
const folder = path.resolve (process.argv[2] || 'pictures');
fs.mkdirSync (folder, { recursive: true });
const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));
const browser = await browsers[process.env.DRENCHED_UI_BROWSER || 'chromium'].launch();

for (const look of ['anodised', 'section', 'catalogue', 'field', 'vitrine', 'signal', 'aperture', 'contact', 'strata', 'rotunda', 'material', 'folio'])
{
    const page = await browser.newPage ({ viewport: { width: 1200, height: 760 }, reducedMotion: 'reduce' });
    await page.goto (pathToFileURL (path.resolve (here, '../../source/ui/index.html')).href + '#' + look);
    await page.evaluate (list => { setLibrary (list); st.sp = spaceIndex ('wdr-large-ortf'); schedule(); }, library);

    const take = async (name, changes) =>
    {
        const before = await page.evaluate (c => { const was = {}; for (const k in c) was[k] = st[k]; Object.assign (st, c); schedule(); return was; }, changes);
        await page.evaluate (() => new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r))));  // drawn, however slow the first time is
        await page.waitForTimeout (700);
        await page.screenshot ({ path: path.join (folder, look + '-' + name + '.jpg'), type: 'jpeg', quality: 80 });
        await page.evaluate (c => { Object.assign (st, c); schedule(); }, before);
    };

    await take ('studio', { mode: 'studio' });
    await take ('stage', { mode: 'stage' });

    if (look === 'anodised' || look === 'folio')
        for (const [name, changes] of Object.entries ({ spaces: { browse: true }, more: { adv: true }, eq: { eq: true }, mics: { mics: true }, presets: { prs: true }, through: { thru: true, thing: 6 }, looks: { skins: true } }))
            await take (name, changes);

    await page.close();
}

await browser.close();
console.log (fs.readdirSync (folder).length + ' pictures in ' + folder);
