// Draws the app's icon for each system from packaging/icon/drenched.svg, and from drenched-small.svg
// where it is shown at 64 pixels or less. Run it after changing either, with Playwright's Chromium:
//
//     cd tests/ui && npm ci && node ../../tools/draw_icon.mjs
//
// source/plugin/CMakeLists.txt gives the pictures and the .icns to the app, packaging/windows/Drenched.iss
// the .ico to the installer.

import { createRequire } from 'node:module';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve (path.dirname (fileURLToPath (import.meta.url)), '..');
const { chromium } = createRequire (path.join (root, 'tests/ui/package.json')) ('playwright');
const folder = path.join (root, 'packaging/icon');
const svg = (name) => fs.readFileSync (path.join (folder, name), 'utf8');

// A Mac's icons have a margin round them, which the drawings have; elsewhere they fill their square.
const filling = (drawing) => drawing.replace ('viewBox="0 0 1024 1024"', 'viewBox="84 84 856 856"');
const large = svg ('drenched.svg'), small = svg ('drenched-small.svg');

const browser = await chromium.launch();
const page = await browser.newPage();

/** The drawing at a size, as { size, png, rgba }. */
async function draw (drawing, size)
{
    await page.setViewportSize ({ width: size, height: size });
    await page.setContent ('<body style="margin:0">' + drawing.replace ('<svg ', '<svg width="' + size + '" height="' + size + '" style="display:block" ') + '</body>');
    const png = await page.screenshot ({ omitBackground: true });
    const rgba = await page.evaluate (async (data) =>
    {
        const bitmap = await createImageBitmap (new Blob ([Uint8Array.from (atob (data), c => c.charCodeAt (0))]));
        const canvas = new OffscreenCanvas (bitmap.width, bitmap.height).getContext ('2d');
        canvas.drawImage (bitmap, 0, 0);
        return [...canvas.getImageData (0, 0, bitmap.width, bitmap.height).data];
    }, png.toString ('base64'));
    return { size, png, rgba };
}

/** One picture of an .ico: a bitmap, bottom row first, with an empty mask; the largest is a PNG. */
function entry ({ size, png, rgba })
{
    if (size === 256)
        return png;

    const header = Buffer.alloc (40), pixels = Buffer.alloc (size * size * 4), mask = Buffer.alloc (Math.ceil (size / 32) * 4 * size);
    [40, size, size * 2].forEach ((v, i) => header.writeInt32LE (v, i * 4));
    header.writeInt16LE (1, 12);
    header.writeInt16LE (32, 14);

    for (let y = 0; y < size; ++y)
        for (let x = 0; x < size; ++x)
        {
            const from = (y * size + x) * 4, to = ((size - 1 - y) * size + x) * 4;
            [2, 1, 0, 3].forEach ((channel, i) => { pixels[to + i] = rgba[from + channel]; });
        }

    return Buffer.concat ([header, pixels, mask]);
}

function ico (pictures)
{
    const entries = pictures.map (entry), head = Buffer.alloc (6 + 16 * pictures.length);
    head.writeInt16LE (1, 2);
    head.writeInt16LE (pictures.length, 4);
    let at = head.length;

    pictures.forEach (({ size }, i) =>
    {
        const e = 6 + 16 * i;
        head[e] = head[e + 1] = size % 256;
        head.writeInt16LE (1, e + 4);
        head.writeInt16LE (32, e + 6);
        head.writeInt32LE (entries[i].length, e + 8);
        head.writeInt32LE (at, e + 12);
        at += entries[i].length;
    });

    return Buffer.concat ([head, ...entries]);
}

/** A Mac's icon file: a PNG of each size, under the types that macOS's own tools give them. */
function icns (pictures)
{
    const types = { 32: ['ic11'], 64: ['ic12'], 128: ['ic07'], 256: ['ic08', 'ic13'], 512: ['ic09', 'ic14'], 1024: ['ic10'] };

    const block = (type, data) =>
    {
        const head = Buffer.alloc (8);
        head.write (type, 'latin1');
        head.writeUInt32BE (8 + data.length, 4);
        return Buffer.concat ([head, data]);
    };

    return block ('icns', Buffer.concat (pictures.flatMap (({ size, png }) => types[size].map (type => block (type, png)))));
}

const write = (name, data) => { fs.writeFileSync (path.join (folder, name), data); console.log (name + ': ' + data.length + ' bytes'); };

write ('mac.png', (await draw (large, 1024)).png);
write ('mac-small.png', (await draw (small, 64)).png);
write ('window.png', (await draw (filling (large), 256)).png);
write ('window-small.png', (await draw (filling (small), 64)).png);

const pictures = [], macPictures = [];

for (const size of [16, 20, 24, 32, 40, 48, 64, 256])
    pictures.push (await draw (filling (size > 64 ? large : small), size));

for (const size of [32, 64, 128, 256, 512, 1024])
    macPictures.push (await draw (size > 64 ? large : small, size));

write ('window.ico', ico (pictures));
write ('mac.icns', icns (macPictures));
await browser.close();
