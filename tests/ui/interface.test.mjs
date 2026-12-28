// The interface, driven in a browser with the plugin faked: random clicks, drags, keys,
// typing and messages from the plugin, in every look, must never raise a script error.
// A script error can leave a control dead or a change unsent to the plugin.
//
//   npm install && npx playwright install chromium && npm test
//
// Windows shows the interface in Chromium's engine, macOS and Linux in WebKit's. To run it there:
//
//   npx playwright install webkit && DRENCHED_UI_BROWSER=webkit npm test

import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import * as browsers from 'playwright';

const here = path.dirname (fileURLToPath (import.meta.url));
const page0 = pathToFileURL (path.resolve (here, '../../source/ui/index.html')).href;
const engine = process.env.DRENCHED_UI_BROWSER || 'chromium', chromium = engine === 'chromium';
// DRENCHED_UI_ACTIONS and DRENCHED_UI_SEED run the random test longer or shorter, or on other
// seeds. CI runs 50 actions on a new seed for each pull request, and 200 every night.
const actionsPerLook = +(process.env.DRENCHED_UI_ACTIONS || 200);
const firstSeed = +(process.env.DRENCHED_UI_SEED || 1000);
assert.ok (Number.isInteger (actionsPerLook) && actionsPerLook > 0, 'DRENCHED_UI_ACTIONS: ' + process.env.DRENCHED_UI_ACTIONS);
assert.ok (Number.isSafeInteger (firstSeed) && firstSeed >= 0, 'DRENCHED_UI_SEED: ' + process.env.DRENCHED_UI_SEED);

/** Stands in for JUCE's bridge: records what the page sends, and lets the test send. */
function fakePlugin()
{
    const listeners = {};
    window.__sent = [];
    window.__JUCE__ = { backend: {
        addEventListener: (name, fn) => { (listeners[name] = listeners[name] || []).push (fn); },
        removeEventListener: () => {},
        emitEvent: (name, payload) => { window.__sent.push ([name, payload]); },
    } };
    window.__fromPlugin = (name, payload) => (listeners[name] || []).forEach (fn => fn (payload));
}

let browser, page, errors;

/** A page with the plugin faked, whose errors are kept. */
async function pageFor (height, platform = 'Linux x86_64')
{
    const made = await browser.newPage ({ viewport: { width: 1200, height } });
    await made.addInitScript (fakePlugin);

    // On a Mac the web view gives the host its keys, elsewhere the page does. These tests see to the
    // page's part, on whatever computer they run; the Mac's has a test of its own.
    await made.addInitScript (p => Object.defineProperty (navigator, 'platform', { get: () => p }), platform);

    // A click hands the keyboard back to the page a moment after it (pointed, in app.js). On a busy
    // machine that moment can come after a test has focused something, which then loses the keyboard,
    // so a focus waits until the page has done what the last click left it to do.
    const focus = made.focus.bind (made);
    made.focus = async (...args) => { await made.evaluate (() => new Promise (r => setTimeout (r, 0))); return focus (...args); };

    made.on ('pageerror', e => errors.push (String (e)));
    made.on ('console', m => { if (m.type() === 'error') errors.push (m.text()); });
    return made;
}

before (async () =>
{
    browser = await browsers[engine].launch();
    page = await pageFor (760);
});

after (async () => browser?.close());

async function open (look)
{
    errors = [];
    await page.goto (page0 + '?k=' + look + '#' + look);
    await page.waitForTimeout (100);
    await drawn();
}

const fromPlugin = (name, payload) => page.evaluate (([n, p]) => window.__fromPlugin (n, p), [name, payload]);

/** Waits until the page has done what the last click or key left it to do, and has drawn: a change redraws it on the next animation frame. */
const drawn = (on = page) => on.evaluate (() => new Promise (r => setTimeout (() => requestAnimationFrame (() => requestAnimationFrame (r)), 0)));

/** Waits until the page has sent the plugin a message called name whose payload has key, and returns them all. */
async function sentWith (name, key)
{
    await page.waitForFunction (([n, k]) => window.__sent.some (([m, p]) => m === n && p && k in p), [name, key], { timeout: 2000 });
    return page.evaluate (([n, k]) => window.__sent.filter (([m, p]) => m === n && p && k in p).map (([, p]) => p), [name, key]);
}

/** Waits until the page has sent the plugin this message count times, and returns each payload. */
async function sentAs (name, count)
{
    await page.waitForFunction (([n, c]) => window.__sent.filter (([m]) => m === n).length >= c, [name, count], { timeout: 2000 });
    return page.evaluate (n => window.__sent.filter (([m]) => m === n).map (([, p]) => p), name);
}

/** The value shown in the visible field with this data-fid. */
const shown = (fid) => page.evaluate (f => [...document.querySelectorAll ('[data-fid="' + f + '"],[data-fid^="' + f + '~"]')].find (e => e.getBoundingClientRect().width > 0)?.value, fid);

// Messages the plugin really sends (PluginEditor.cpp), with awkward but possible contents.
const NAMES = ['St Paul\'s <Nave> & "Choir"', '', 'x'.repeat (200), 'é日本 room', '<img src=x onerror=window.__ran=1>', 'a\\b\'c'];

/** A waveform as the plugin sends one: quiet, but for a click a quarter of the way along, up in the left output and down in the right. */
const wave = (seconds) =>
{
    const flat = () => Array.from ({ length: 480 }, () => 0), low = [flat(), flat()], high = [flat(), flat()];
    high[0].fill (100000, 118, 123);
    low[1].fill (-100000, 118, 123);
    return { seconds, low, high };
};

function pluginMessage (rnd, pick)
{
    const name = pick (NAMES), decays = () => Array.from ({ length: 8 }, () => pick ([0.1, 1, 2.5, 20]));
    const r = rnd();

    if (r < 0.3)
    {
        const ui = pick ([
            () => ({ ir: pick ([{ name, missing: true }, { name, missing: false, bands: decays(), ch: pick ([1, 2, 4, 12, 16]) }]), irEvent: Math.floor (rnd() * 1000), irError: pick (['', name]) }),
            () => ({ scenes: pick ([[], [{ number: 1, name, space: name }], Array.from ({ length: 64 }, (_, i) => ({ number: i + 1, name: name + i, space: 'Hall' }))]) }),
            () => ({ outputs: pick ([[{ name: 'L', wet: true }, { name: 'R', wet: true }], Array.from ({ length: 16 }, (_, i) => ({ name: 'Ch ' + i, wet: i % 3 > 0 }))]) }),
            () => ({ speakers: pick (['', '0,0;30,0;-30,0', name]) }),
            () => ({ shortened: pick ([0, 10.5]) }),
            () => ({ spaceId: pick (['user', 'no-such-space']) }),
            () => ({ locks: pick (['', 'mix,decay,pre,size']) }),
        ])();
        return ['state', { ui }];
    }

    if (r < 0.45)
    {
        // A host's automation that isn't a number reaches the page as null.
        const params = {};

        for (const id of ['mix', 'decay63', 'decayR1k', 'size', 'predelay', 'scene', 'eq1Gain', 'freeze', 'decayLink', 'listenerX'])
            if (rnd() < 0.4)
                params[id] = null;

        return ['state', { params }];
    }

    if (r < 0.6)
        return ['matched', pick ([{ listening: true, file: name }, { error: name },
                                  { bands: decays(), heard: Array.from ({ length: 8 }, () => pick ([0, 3, 40])), spaceId: pick (['no-such', 'user']), spaceName: name, file: name, seconds: pick ([5, 600]) }])];

    if (r < 0.75)
        return ['capture', { stage: pick (['idle', 'playing', 'working', 'failed']), progress: pick ([0, 0.5, 1]), peakDb: pick ([-100, -6, 0]), message: name,
                             recording: rnd() < 0.5, loaded: rnd() < 0.5, remark: pick (['', name]) }];

    if (r < 0.85)
        return ['licence', { state: pick (['beta', 'licensed', 'trial', 'ended']), name, licence: pick (['', 'DRN-1234']), daysLeft: pick ([0, 13]), machine: 'ABC',
                             page: 'https://example.invalid/activate', busy: rnd() < 0.3, message: pick (['', name]), error: rnd() < 0.5, testKey: false }];

    if (r < 0.95)
    {
        // ResponseAnalysis: always 40 slices of 31 bands, 200 decay points and 8 RT60s.
        const seconds = pick ([0.01, 2.5, 20]);
        return ['analysis', { seconds, bands: Array.from ({ length: 31 }, (_, i) => 20 * Math.pow (2, i / 3)),
                              waterfall: Array.from ({ length: 40 }, () => Array.from ({ length: 31 }, () => pick ([-100, -20, 0]))), sliceSeconds: seconds / 40,
                              decay: Array.from ({ length: 200 }, (_, i) => -i * 0.4), decayStep: seconds / 199, rt60: decays(),
                              ...pick ([{}, { wave: { seconds, low: [], high: [] } }, { wave: wave (seconds), early: wave (Math.min (seconds, 0.2)) }]) }];
    }

    if (r < 0.975)
        return ['described', pick ([{ looking: true, name }, { name, error: name },
                                    { name, kind: pick (['room', 'chapel', 'hall', 'outdoor']), place: name, W: 4, D: 5, H: 2.5, mat: name, bands: decays(), pre: 8, dist: 40, el: 55,
                                      words: name, understood: [name], known: rnd() < 0.5, from: pick (['words', 'photo']), applied: rnd() < 0.5,
                                      seen: [{ name, probability: 0.7, indoors: true }] }])];

    if (r < 0.985)
        return ['listening', pick ([{ state: pick (['off', 'waiting', 'playing', 'stopped']), again: rnd() < 0.5 }, { state: name }, null])];

    return ['pasted', { target: pick (['licKey', 'licCode']), text: name }];
}

async function visible (selector)
{
    const out = [];

    for (const e of await page.$$ (selector))
        if (await e.isVisible())
            out.push (e);

    return out;
}

async function randomly (look, seed)
{
    // An LCG modulo 2^31, worked in 32-bit integers: in doubles the product passes 2^53 and
    // loses its low bits, and about 1 seed in 60 then fell into a cycle of a few hundred draws.
    let s = seed & 0x7fffffff;
    const rnd = () => (s = (Math.imul (s, 1103515245) + 12345) & 0x7fffffff) / 2147483648;
    const pick = a => a[Math.floor (rnd() * a.length)];
    const done = [];

    for (let i = 0; i < actionsPerLook; ++i)
    {
        const r = rnd();

        try
        {
            if (r < 0.5)
            {
                const controls = await visible ('[data-act]:not([disabled])');

                if (! controls.length)
                    continue;

                const c = pick (controls);
                done.push ('click ' + await c.evaluate (x => [x.getAttribute ('data-act'), x.getAttribute ('data-v'), x.getAttribute ('data-k')].filter (Boolean).join (' ')));
                await c.click ({ force: true, timeout: 500 });
            }
            else if (r < 0.75)
            {
                const targets = await visible ('[data-knob],svg[data-decay],[data-eqn],[data-drag]');

                if (! targets.length)
                    continue;

                const b = await pick (targets).boundingBox();

                if (! b)
                    continue;

                const x = b.x + rnd() * b.width, y = b.y + rnd() * b.height, dx = (rnd() - 0.5) * 600, dy = (rnd() - 0.5) * 600;
                done.push ('drag');
                await page.mouse.move (x, y);
                await page.mouse.down();
                await page.mouse.move (x + dx / 2, y + dy / 2, { steps: 3 });
                await page.mouse.move (x + dx, y + dy, { steps: 3 });
                await page.mouse.up();
            }
            else if (r < 0.85)
            {
                const key = pick (['Escape', 'Tab', 'Enter', ' ', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'PageUp', 'PageDown', 'Home', 'End', 'a', 'Backspace', 'Delete']);
                done.push ('key ' + key);
                await page.keyboard.press (key);
            }
            else if (r < 0.9)
            {
                const fields = await visible ('input:not([disabled])');

                if (! fields.length)
                    continue;

                const text = pick (NAMES.concat (['hall', '0', '-12']));
                done.push ('type ' + JSON.stringify (text.slice (0, 20)));
                await pick (fields).fill (text, { timeout: 500 });
            }
            else
            {
                const [name, payload] = pluginMessage (rnd, pick);
                done.push ('plugin ' + name);
                await fromPlugin (name, payload);
            }
        }
        catch (e)
        {
            // The page redrew under the driver (a control hidden or replaced between finding it
            // and clicking it); only the page's own errors count.
            if (! /Timeout|not attached|detached|not visible|outside of the viewport|intercepts pointer/.test (String (e)))
                errors.push (String (e));
        }

        if (errors.length)
            break;
    }

    return done.slice (-12).join (' | ');
}

test ('Random use of every look raises no script errors', async (t) =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const [i, look] of looks.entries())
    {
        await t.test (look, async () =>
        {
            await open (look);
            const seed = firstSeed + i;
            const last = await randomly (look, seed);
            // Enough to run this look again: DRENCHED_UI_SEED=<first seed> DRENCHED_UI_ACTIONS=<actions>.
            assert.deepEqual (errors, [], `seed ${seed} (DRENCHED_UI_SEED=${firstSeed}), ${actionsPerLook} actions, after: ${last}`);
            assert.equal (await page.evaluate (() => window.__ran), undefined, 'a name was shown as markup');
        });
    }
});

test ('A redraw while a field is being edited completes', async () =>
{
    await open ('anodised');
    await page.click ('[data-act="adv"]');
    const field = (await visible ('input[data-fid="ro-decay"]'))[0];
    assert.ok (field, 'the Decay value field');
    await page.evaluate (() => { window.__sent = []; });
    await field.fill ('12');

    // Messages from the plugin redraw the page around the field being edited: the Pre-delay
    // field beside it shows the new value, and the Decay field still holds what was typed.
    await fromPlugin ('state', { ui: { locks: 'mix' }, params: { predelay: 30 } });
    await drawn();
    assert.equal (await shown ('ro-pre'), '30\u2009ms', 'the page did not redraw');
    assert.deepEqual (await page.evaluate (() => [document.activeElement.getAttribute ('data-fid'), document.activeElement.value]), ['ro-decay', '12']);
    assert.deepEqual (await page.evaluate (() => window.__sent), [], 'sent before Enter');

    // Then Enter commits it: once, as 12 s, and the field shows it formatted.
    await page.keyboard.press ('Enter');
    const sent = await sentWith ('params', 'decay1k');
    assert.equal (sent.length, 1, JSON.stringify (sent));
    assert.ok (Math.abs ((sent[0].decay500 + sent[0].decay1k) / 2 - 12) < 1e-9, 'decay sent: ' + JSON.stringify (sent[0]));
    assert.equal (await shown ('ro-decay'), '12.0\u2009s');
    assert.deepEqual (errors, []);
});

test ('A value typed while the plugin sends updates is what was typed, and only it is sent', async () =>
{
    // Automation on any parameter redraws the page. That must neither commit half of what is
    // being typed nor put the next key after the formatted value ("1%2" read as 2).
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    let tried = 0;

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        const field = (await visible ('input[data-fid="ro-mix"]'))[0];

        if (! field)
            continue;

        ++tried;
        await field.click();
        await page.evaluate (() => { window.__sent = []; document.activeElement.__typedIn = true; });
        await page.keyboard.press ('ControlOrMeta+A');
        await page.keyboard.type ('1');
        await fromPlugin ('state', { params: { size: 120, decay1k: 3 } });
        await drawn();
        await fromPlugin ('state', { ui: { locks: 'mix' } });
        await drawn();
        const mid = await page.evaluate (() => ({ value: document.activeElement.value, same: document.activeElement.__typedIn === true }));
        await page.keyboard.type ('2');
        await fromPlugin ('state', { params: { predelay: 30 } });
        await drawn();
        await page.keyboard.press ('Enter');
        await drawn();

        // A field that was clicked gives the keyboard back at Enter, so the value is read from the field itself.
        const shown = (await visible ('input[data-fid="ro-mix"]'))[0];
        const end = await page.evaluate (() => ({ mix: st.mix,
                                                  sent: window.__sent.filter (([n, p]) => n === 'params' && 'mix' in p).map (([, p]) => p.mix) }));
        assert.deepEqual (mid, { value: '1', same: true }, look + ': the field was disturbed by the update');
        assert.equal (end.mix, 12, look);
        assert.deepEqual (end.sent, [12], look + ': values sent to the plugin');
        assert.equal (await shown.inputValue(), '12%', look + ': the entered value is shown formatted');
    }

    assert.ok (tried >= 3, 'looks with a Mix value field: ' + tried);
    assert.deepEqual (errors, []);
});

test ('The focused control is kept across a redraw, and an input method can compose in the search', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    // A knob changed from the keyboard stays the same element, so a screen reader hears its
    // value change rather than a new control.
    await page.focus ('[data-fid="kn-mix"]');
    await page.evaluate (() => { document.activeElement.__mark = true; });
    await page.keyboard.press ('ArrowUp');
    await fromPlugin ('state', { params: { size: 120 } });
    await drawn();
    assert.equal (await page.evaluate (() => document.querySelector ('[data-fid="kn-size"]')?.getAttribute ('aria-valuenow')), '120', 'the page did not redraw');
    assert.ok (await page.evaluate (() => document.activeElement.__mark === true && document.activeElement.getAttribute ('aria-valuenow') === String (+st.mix.toFixed (2))),
               'the knob was replaced');

    // Japanese typed into the space search: "ka", "kat", then the choice is committed. (Only Chromium
    // has a way for a test to compose; elsewhere the word comes in one piece.)
    await page.click ('[data-act="browse"]');
    await drawn();
    await page.evaluate (() => { document.activeElement.__mark = true; });
    const cdp = chromium && await page.context().newCDPSession (page);
    const compose = async (text) => { if (cdp) await cdp.send ('Input.imeSetComposition', { text, selectionStart: text.length, selectionEnd: text.length }); await drawn(); };
    await compose ('ka');
    await compose ('kat');
    await fromPlugin ('state', { params: { mix: 40 } });
    await drawn();
    await page.keyboard.insertText ('かと');
    await drawn();
    if (cdp) await cdp.detach();

    const q = await page.evaluate (() => ({ value: document.activeElement.value, id: document.activeElement.id, same: document.activeElement.__mark === true, searched: st.brwQ }));
    assert.deepEqual (q, { value: 'かと', id: 'brw-q', same: true, searched: 'かと' });

    // Plain typing keeps the caret where it is.
    await page.evaluate (() => document.activeElement.setSelectionRange (0, 0));
    await page.keyboard.type ('ab');
    await drawn();
    assert.deepEqual (await page.evaluate (() => [document.activeElement.value, document.activeElement.selectionStart, document.activeElement.__mark === true]), ['abかと', 2, true]);
    assert.deepEqual (errors, []);
});

test ('Every control of the Catalogue look is on the plate and can be clicked, in every space', async () =>
{
    // The column beside the photograph holds the name, the details, the decay figure, the
    // values, Mix and the actions; a long name or several positions must not push any off.
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));

    try
    {
        for (const viewport of [{ width: 1200, height: 760 }, { width: 600, height: 380 }])
        {
            await page.setViewportSize (viewport);

            for (const which of ['preview', 'library'])
            {
                await page.goto ('about:blank');
                await open ('catalogue');

                const bad = await page.evaluate (async ([lib]) =>
                {
                    if (lib)
                        setLibrary (lib);

                    const out = [], frame = () => new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r)));

                    for (let i = 0; i < SPACES.length; ++i)
                    {
                        for (const mode of ['studio', 'stage'])
                        {
                            Object.assign (st, { sp: i, mode, bands: SPACES[i].bands.slice(), rbands: SPACES[i].bands.slice() });
                            window.schedule();
                            await frame();

                            const screen = document.querySelector ('#live .screen'), box = screen.getBoundingClientRect(), where = SPACES[i].name + ', ' + mode + ': ';

                            if (screen.scrollHeight > 760 || screen.scrollTop)
                                out.push (where + 'the plate is ' + screen.scrollHeight + ' px tall');

                            for (const c of screen.querySelectorAll ('[data-act],[data-knob],input,[tabindex="0"]'))
                            {
                                const r = c.getBoundingClientRect();

                                if (! r.width)
                                    continue;

                                const hit = document.elementFromPoint (r.left + r.width / 2, r.top + r.height / 2);

                                if (r.top < box.top - 0.5 || r.bottom > box.bottom + 0.5 || r.left < box.left - 0.5 || r.right > box.right + 0.5 || ! hit || ! (hit === c || c.contains (hit)))
                                    out.push (where + (c.getAttribute ('data-act') || c.getAttribute ('data-knob') || c.getAttribute ('data-fid')));
                            }
                        }
                    }

                    return out;
                }, [which === 'library' ? library : null]);

                assert.deepEqual (bad, [], viewport.width + 'x' + viewport.height + ', ' + which + ' spaces');
            }
        }
    }
    finally
    {
        await page.setViewportSize ({ width: 1200, height: 760 });
    }

    assert.deepEqual (errors, []);
});

test ('The interface scripts are ASCII only', () =>
{
    // WebKitGTK may not read the scripts as UTF-8; write other characters as \u escapes.
    const ui = path.resolve (here, '../../source/ui');
    const scripts = fs.readdirSync (ui, { recursive: true }).filter (f => f.endsWith ('.js'));
    assert.ok (scripts.length >= 2, 'scripts found: ' + scripts);

    for (const f of scripts)
    {
        const bytes = fs.readFileSync (path.join (ui, f)), at = bytes.findIndex (b => b > 0x7f);
        const line = at < 0 ? 0 : bytes.subarray (0, at).toString ('latin1').split ('\n').length;
        assert.equal (at, -1, f + ' has a byte above 0x7F on line ' + line);
    }
});

test ('Every control a drag takes is let go however the drag ends', async () =>
{
    // A fresh page: going to the same address again keeps an earlier test's open panels.
    await page.goto ('about:blank');
    await open ('anodised');

    // How a drag can end: let go, cancelled, the pointer taken away, the window left, or
    // a second pointer starting another drag before the first ends.
    for (const ending of ['pointerup', 'pointercancel', 'lostpointercapture', 'blur', 'second'])
    {
        const held = await page.evaluate ((how) =>
        {
            const knobs = [...document.querySelectorAll ('[data-knob]')].filter (k => k.getBoundingClientRect().width > 0);
            if (knobs.length < 2)
                return { knobs: knobs.length, count: {}, began: false };

            const at = (k, type, dy) =>
            {
                const r = k.getBoundingClientRect();
                k.dispatchEvent (new PointerEvent (type, { bubbles: true, cancelable: true, pointerId: 7, clientX: r.left + r.width / 2, clientY: r.top + r.height / 2 + dy }));
            };

            window.__sent = [];
            at (knobs[0], 'pointerdown', 0);
            at (knobs[0], 'pointermove', -20);

            if (how === 'blur')
                window.dispatchEvent (new Event ('blur'));
            else if (how === 'second')
            {
                at (knobs[1], 'pointerdown', 0);
                at (knobs[1], 'pointerup', 0);
            }
            else
                at (knobs[0], how, -20);

            // Taken minus let go, for each control the page told the plugin about.
            const count = {};

            for (const [name, payload] of window.__sent)
                if (name === 'gesture')
                    for (const id of payload.ids)
                        count[id] = (count[id] || 0) + (payload.begin ? 1 : -1);

            return { count, began: window.__sent.some (([name, payload]) => name === 'gesture' && payload.begin) };
        }, ending);

        assert.ok (held.began, ending + ': the drag never took its control ' + JSON.stringify (held));
        assert.ok (Object.values (held.count).every (n => n === 0), ending + ' left controls held: ' + JSON.stringify (held.count));
    }

    assert.deepEqual (errors, []);
});

test ('Automation that isn\'t a number leaves the controls as they were', async () =>
{
    await open ('anodised');
    const before = await page.evaluate (() => ({ size: st.size, mix: st.mix, band: st.bands[0] }));
    await fromPlugin ('state', { params: { size: null, mix: null, decay63: null } });
    await drawn();
    assert.deepEqual (await page.evaluate (() => ({ size: st.size, mix: st.mix, band: st.bands[0] })), before);
    assert.deepEqual (errors, []);
});

test ('Typed values are read however they are written', async () =>
{
    await open ('anodised');

    // The advanced panel may still be open from an earlier test.
    if (! await page.$ ('input[data-type="hicut"]'))
        await page.click ('[data-act="adv"]');

    // What someone types, and what the control should end up at, in the field's own unit.
    const cases = [
        ['band', '1,5', 1.5], ['band', '800 ms', 0.8], ['band', '.5', 0.5],
        ['pre', '0,1 s', 100], ['pre', '.05 s', 50], ['pre', '12 ms', 12],
        ['gate', '1,5 s', 1500], ['gate', '1,200 ms', 1200], ['gate', '1 200', 1200],
        ['bright', '−3,5 dB', -3.5], ['bright', '–2', -2], ['bright', '-.5', -0.5],
        ['hicut', '8', 8000], ['hicut', '8,5 kHz', 8500], ['hicut', '12,000 Hz', 12000], ['hicut', '12 000', 12000], ['hicut', '800 Hz', 1000], ['hicut', '800', 1000],
        ['xover', '0,5 kHz', 500], ['locut', '120', 120], ['dDel', '2,5', 2.5], ['el', '30 / 70', 70],
    ];

    for (const [type, typed, wanted] of cases)
    {
        const got = await page.evaluate (([ty, text]) =>
        {
            const field = document.querySelector ('input[data-type="' + ty + '"]');
            field.value = text;
            field.dispatchEvent (new Event ('change', { bubbles: true }));
            return ty === 'band' ? curBands (st)[0] : getV (st, ty);
        }, [type, typed]);

        assert.ok (Math.abs (got - wanted) < 1e-6, type + ' typed as ' + JSON.stringify (typed) + ' gave ' + got + ', not ' + wanted);
    }

    assert.deepEqual (errors, []);
});

test ('A dropped impulse response reaches the plugin whole, and nothing else is taken', async () =>
{
    await open ('field');

    const result = await page.evaluate (async () =>
    {
        const drop = (type, files) =>
        {
            const data = new DataTransfer();
            files.forEach (f => data.items.add (f));
            document.querySelector ('#live .screen').dispatchEvent (new DragEvent (type, { bubbles: true, cancelable: true, dataTransfer: data }));
        };

        // Larger than one piece, with every byte value in it.
        const bytes = new Uint8Array (7 * 1024 * 1024 + 5);
        for (let i = 0; i < bytes.length; ++i)
            bytes[i] = (i * 7 + (i >> 11)) & 255;

        const ir = new File ([bytes], 'Hall "B".WAV');
        const out = {};

        drop ('dragenter', [ir]);
        out.shown = document.getElementById ('drop').classList.contains ('on');
        window.__sent = [];
        drop ('drop', [new File (['text'], 'notes.txt'), ir]);
        out.hidden = ! document.getElementById ('drop').classList.contains ('on');

        for (let wait = 0; wait < 200 && ! window.__sent.some (([n, p]) => n === 'dropIr' && p.stage === 'end'); ++wait)
            await new Promise (r => setTimeout (r, 20));

        const sent = window.__sent.filter (([n]) => n === 'dropIr').map (([, p]) => p);
        out.stages = sent.map (p => p.stage);
        out.start = sent[0];
        out.sameId = sent.every (p => p.id === sent[0].id);

        const joined = sent.filter (p => p.stage === 'piece').map (p => Uint8Array.from (atob (p.data), c => c.charCodeAt (0)));
        const all = new Uint8Array (joined.reduce ((n, b) => n + b.length, 0));
        joined.reduce ((at, b) => { all.set (b, at); return at + b.length; }, 0);
        out.whole = all.length === bytes.length && all.every ((b, i) => b === bytes[i]);

        // Only files Drenched can load are sent.
        window.__sent = [];
        drop ('drop', [new File (['x'], 'score.pdf')]);
        await new Promise (r => setTimeout (r, 50));
        out.otherSent = window.__sent.filter (([n]) => n === 'dropIr').length;
        out.otherNote = st.note;

        window.__fromPlugin ('dropFailed', { name: 'Hall "B".WAV' });
        out.failedNote = st.note;
        window.__fromPlugin ('dropFailed', { name: 'Huge.wav', large: true });
        out.largeNote = st.note;
        return out;
    });

    assert.ok (result.shown && result.hidden);
    assert.deepEqual (result.stages, ['start', 'piece', 'piece', 'piece', 'end']);
    assert.equal (result.start.name, 'Hall "B".WAV');
    assert.equal (result.start.size, 7 * 1024 * 1024 + 5);
    assert.equal (result.start.keep, false);
    assert.ok (result.sameId && result.whole);
    assert.equal (result.otherSent, 0);
    assert.match (result.otherNote, /score\.pdf.*isn.t an impulse response.*photograph/);
    assert.match (result.failedNote, /Drop it again/);
    assert.match (result.largeNote, /Huge\.wav.*is too large to drop here.*Your own IRs/);
    assert.ok (page.url().includes ('index.html'));
    assert.deepEqual (errors, []);
});

test ('Impulse responses dropped together go to the plugin as the files of one', async () =>
{
    await open ('field');
    const drop = (files) => page.evaluate (async files =>
    {
        // Every byte says which file it is of, and those of a set follow one another.
        const data = new DataTransfer();
        files.forEach (([name, size], i) => data.items.add (new File ([new Uint8Array (size).fill (i + 1)], name)));
        window.__sent = [];
        document.querySelector ('#live .screen').dispatchEvent (new DragEvent ('drop', { bubbles: true, cancelable: true, dataTransfer: data }));
        const at = st.note, sent = () => window.__sent.filter (([n]) => n === 'dropIr').map (([, p]) => p);

        for (let wait = 0; wait < 200 && sent().length && ! sent().some (p => p.stage === 'end'); ++wait)
            await new Promise (r => setTimeout (r, 20));

        const [start] = sent();
        return { note: at, start, stages: sent().map (p => p.stage), sameId: sent().every (p => p.id === start.id),
                 pieces: sent().filter (p => p.stage === 'piece').map (p => { const b = atob (p.data); return [b.length, ...new Set (Array.from (b, c => c.charCodeAt (0)))]; }) };
    }, files);

    const piece = 3 * 1024 * 1024;
    const pair = await drop ([['Hall R.wav', piece + 5], ['notes.txt', 9], ['Hall <L>.wav', 7]]);
    assert.equal (pair.note, 'Reading <b>Hall R.wav and Hall &lt;L&gt;.wav</b>\u2026');
    assert.deepEqual ({ ...pair.start, id: 0 }, { stage: 'start', id: 0, name: 'Hall R.wav and Hall <L>.wav', size: piece + 12, keep: false,
                                                  files: [{ name: 'Hall R.wav', size: piece + 5 }, { name: 'Hall <L>.wav', size: 7 }] });
    assert.deepEqual (pair.stages, ['start', 'piece', 'piece', 'piece', 'end']);
    assert.deepEqual (pair.pieces, [[piece, 1], [5, 1], [7, 3]], 'no piece has two files in it');
    assert.ok (pair.sameId);

    // More than two are counted, and an empty one is still one of them, for the plugin to say so.
    const four = await drop ([['W.wav', 4], ['X.wav', 0], ['Y.wav', 4], ['Z.wav', 0]]);
    assert.equal (four.start.name, 'W.wav and 3 more');
    assert.deepEqual (four.start.files.map (f => f.size), [4, 0, 4, 0]);
    assert.deepEqual (four.pieces, [[4, 1], [4, 3]]);
    assert.equal (four.stages.at (-1), 'end');

    // One on its own says nothing of files.
    assert.equal ('files' in (await drop ([['Hall L.wav', 4]])).start, false);

    // Another drop while they are read, then what the plugin has to say of them.
    const busy = await page.evaluate (() =>
    {
        const one = (names) => { const data = new DataTransfer(); names.forEach (n => data.items.add (new File (['RIFF'], n))); return data; };
        const send = (names) => document.querySelector ('#live .screen').dispatchEvent (new DragEvent ('drop', { bubbles: true, cancelable: true, dataTransfer: one (names) }));
        send (['Hall L.wav', 'Plate.wav']);
        send (['Other.wav']);
        const note = st.note;
        window.__fromPlugin ('dropFailed', { name: 'Hall L.wav and Plate.wav', why: 'Name them "alike" <so>.', large: false });
        const why = st.note;
        window.__fromPlugin ('dropFailed', { name: 'Hall L.wav and Plate.wav', why: '', large: true });
        const large = st.note;
        window.__fromPlugin ('dropFailed', { name: 'Hall L.wav and Plate.wav', why: '', large: false });
        return { note, why, large, whole: st.note };
    });

    assert.equal (busy.note, '<b>Hall L.wav and Plate.wav</b> are still being read. Drop the next file once they have loaded.');
    assert.equal (busy.why, '<b>Those files</b> aren\u2019t one impulse response. Name them &quot;alike&quot; &lt;so&gt;.');
    assert.match (busy.large, /are too large to drop here/);
    assert.match (busy.whole, /didn.t reach the plugin whole\. Drop them again\./);
    assert.deepEqual (errors, []);
});

/** Opens Capture a space as it first is, set to be recorded here or away from here, and by which method. */
const openCapture = async (where, method) =>
{
    await page.evaluate (() =>
    {
        Object.assign (st, { capture: false, note: null, cap: { where: 'here', method: 'sweep', speakers: 1, sweep: 10, tail: 6, level: -12, listen: 10 } });
        window.__fromPlugin ('capture', { stage: 'idle', message: '' });
        window.__sent = [];
        st.capture = true;
        window.schedule();
    });
    await drawn();

    for (const [k, v] of [['where', where], ['method', method]])
    {
        await page.click ('.cpt [data-act="capopt"][data-k="' + k + '"][data-v="' + v + '"]');
        await drawn();
    }
};

/** What the Capture window shows: its rows, its buttons, and what it says about the capture. */
const captureShown = () => page.evaluate (() =>
{
    const text = (sel) => [...document.querySelectorAll ('.cpt ' + sel)].map (e => e.textContent);
    return { rows: [...document.querySelectorAll ('.cpt .cr [role="radiogroup"]')].map (e => e.querySelector ('button').getAttribute ('data-k')),
             buttons: [...document.querySelectorAll ('.cpt .cft button')].map (e => e.getAttribute ('data-act')), says: text ('.cst > span'), wrong: text ('.cst .err') };
});

test ('Capture a space asks only for what the way it is recorded needs, and each button sends that', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const choose = async (k, v) => { await page.click ('.cpt [data-act="capopt"][data-k="' + k + '"][data-v="' + v + '"]'); await drawn(); };

    for (const [where, method, rows, buttons] of [
        ['here', 'sweep', ['where', 'method', 'speakers', 'sweep', 'tail', 'level'], ['capstart']],
        ['here', 'clap', ['where', 'method', 'listen'], ['capstart']],
        ['away', 'sweep', ['where', 'method', 'speakers', 'sweep', 'tail'], ['capsave', 'capload']],
        ['away', 'clap', ['where', 'method'], ['capload']],
    ])
    {
        await openCapture (where, method);
        const shown = await captureShown();
        assert.deepEqual ([shown.rows, shown.buttons], [rows, buttons], where + ' ' + method);

        // A recorder can have more than two microphones, a track can't.
        const hints = await page.$$eval ('.cpt .cr small', (notes) => notes.map (n => n.textContent).join (' '));
        assert.equal (hints.includes ('true surround'), where === 'away' && method === 'sweep', where + ' ' + method + ': ' + hints);
    }

    // A clap's recording is asked for as one.
    await page.click ('.cpt [data-act="capload"]');
    assert.deepEqual (await sentAs ('useRecording', 1), [{ method: 'clap' }]);

    // The sweep is saved as it is set, and the window says how long its file plays.
    await openCapture ('away', 'sweep');
    assert.match (await page.$eval ('.cpt .cft .ct', e => e.textContent), /^It plays for 19 seconds\./);
    await choose ('speakers', 2);
    await choose ('sweep', 20);
    await choose ('tail', 12);
    assert.match (await page.$eval ('.cpt .cft .ct', e => e.textContent), /^It plays for 69 seconds\./);
    await page.click ('.cpt [data-act="capsave"]');
    assert.deepEqual (await sentAs ('saveSweep', 1), [{ speakers: 2, sweepSeconds: 20, tailSeconds: 12 }]);
    await page.click ('.cpt [data-act="capload"]');
    assert.deepEqual (await sentAs ('useRecording', 1), [{ method: 'sweep' }]);

    // Where it was saved stays to be read while its lengths are looked at, but not over a clap.
    await fromPlugin ('capture', { stage: 'idle', message: 'Saved as Sweep.wav in /home/me/Documents/Drenched/Sweeps.' });
    await drawn();
    assert.deepEqual ((await captureShown()).says, ['Saved as Sweep.wav in /home/me/Documents/Drenched/Sweeps.']);
    await choose ('tail', 6);
    assert.deepEqual ((await captureShown()).says, ['Saved as Sweep.wav in /home/me/Documents/Drenched/Sweeps.']);
    await choose ('method', 'clap');
    assert.deepEqual ((await captureShown()).says, []);
    assert.deepEqual (errors, []);
});

test ('Capture a space shows how far a recording has been read, and what there is to say about the space stays', async () =>
{
    await page.goto ('about:blank');
    await open ('vitrine');
    await openCapture ('away', 'sweep');
    const working = { stage: 'working', recording: true, message: 'Looking for the sweep in Church <1>.wav.' };
    const progress = () => page.evaluate (() => [document.querySelector ('.cpt [data-cap="p"]').style.width, document.querySelector ('.cpt [data-cap="pk"]').textContent]);

    await fromPlugin ('capture', { ...working, progress: 0.1 });
    await drawn();
    assert.deepEqual (await progress(), ['10%', '10%']);
    assert.deepEqual ((await captureShown()).says, [working.message]);
    assert.deepEqual ((await captureShown()).buttons, ['capstop']);
    assert.ok (await page.$$eval ('.cpt [data-act="capopt"]', es => es.length > 0 && es.every (e => e.disabled)), 'nothing to choose meanwhile');

    // How far it is comes often: the window isn't drawn again for it, so the keyboard keeps its place.
    await page.evaluate (() => { document.querySelector ('.cpt').kept = true; });
    await fromPlugin ('capture', { ...working, progress: 0.426 });
    await drawn();
    assert.deepEqual (await progress(), ['42.6%', '42%']);
    assert.equal (await page.$eval ('.cpt', e => e.kept), true);
    await page.click ('.cpt [data-act="capstop"]');
    assert.equal ((await sentAs ('cancelCapture', 1)).length, 1);
    await fromPlugin ('capture', { stage: 'idle', message: 'Stopped.' });
    await drawn();
    assert.equal (await page.evaluate (() => st.capture), true, 'stopped, so nothing has loaded to look at');

    // A space that turned out well is shown, with nothing in front of it.
    await fromPlugin ('capture', { ...working, progress: 0.9 });
    await fromPlugin ('capture', { stage: 'idle', loaded: true, message: 'Saved as Church.wav in /home/me.' });
    await drawn();
    assert.equal (await page.evaluate (() => st.capture), false);

    // One there is something to say about keeps the window open to say it.
    const remark = 'The recording is noisy: a louder sweep would catch more of the room\'s decay.';
    const loaded = { stage: 'idle', loaded: true, message: 'Saved as Church.wav in /home/me.', remark };
    await openCapture ('away', 'sweep');
    await fromPlugin ('capture', { ...working, progress: 0.9 });
    await fromPlugin ('capture', loaded);
    await drawn();
    assert.deepEqual ((await captureShown()).says, [loaded.message, remark]);
    assert.equal (await page.evaluate (() => document.getElementById ('say').textContent), loaded.message + ' ' + remark);

    // The window closed meanwhile: the main display says it, and the window when it is opened again.
    await openCapture ('away', 'sweep');
    await fromPlugin ('capture', { ...working, progress: 0.9 });
    await page.click ('.cpt [data-act="capture"]');
    await fromPlugin ('capture', loaded);
    await drawn();
    assert.equal (await page.evaluate (() => st.capture), false);
    assert.equal (await page.evaluate (() => { const e = document.createElement ('p'); e.innerHTML = st.note; return e.textContent; }), 'Captured. ' + remark);
    await page.evaluate (() => { document.querySelector ('[data-act="browse"]').click(); });
    await drawn();
    await page.click ('.brw [data-act="capture"]');
    await drawn();
    assert.deepEqual ((await captureShown()).says, [loaded.message, remark]);

    await openCapture ('away', 'sweep');
    await fromPlugin ('capture', { ...working, progress: 0.9 });
    await page.click ('.cpt [data-act="capture"]');
    await fromPlugin ('capture', { stage: 'failed', message: 'There is no Drenched sweep in this recording.' });
    await drawn();
    assert.equal (await page.evaluate (() => { const e = document.createElement ('p'); e.innerHTML = st.note; return e.textContent; }), 'No space captured. There is no Drenched sweep in this recording.');
    assert.deepEqual (errors, []);
});

test ('A recording dropped on Capture a space is sent to become one, and can be stopped on its way', async () =>
{
    await page.goto ('about:blank');
    await open ('strata');

    /** Drags files over the window and drops them, and returns what the window said of them meanwhile. */
    const drop = (files) => page.evaluate (async files =>
    {
        const data = new DataTransfer(), send = (type) => document.querySelector ('#live .screen').dispatchEvent (new DragEvent (type, { bubbles: true, cancelable: true, dataTransfer: data }));
        files.forEach (([name, size]) => data.items.add (new File ([new Uint8Array (size)], name)));
        window.__sent = [];
        send ('dragenter');
        const veil = document.getElementById ('drop').textContent.trim();
        send ('drop');
        await window.__frame();
        return veil;
    }, files);
    await page.evaluate (() => { window.__frame = () => new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r))); });
    const stages = async () => (await page.evaluate (() => window.__sent.filter (([n]) => n === 'dropIr').map (([, p]) => p.stage)));
    const ended = () => page.waitForFunction (() => window.__sent.some (([n, p]) => n === 'dropIr' && p.stage === 'end'));

    // Recorded here, there is no recording to wait for: a file is an impulse response, as anywhere else.
    await openCapture ('here', 'sweep');
    assert.match (await drop ([['Hall.wav', 10]]), /^Drop an impulse response/);
    await ended();
    assert.equal ('recording' in (await sentAs ('dropIr', 1))[0], false);

    for (const [method, name] of [['sweep', 'New Recording 4.m4a'], ['clap', 'Claps.WAV']])
    {
        await openCapture ('away', method);
        assert.equal (await drop ([['notes.txt', 3], [name, 10]]), 'Drop the recording to turn it into a space');
        await ended();
        const [start] = await sentAs ('dropIr', 1);
        assert.deepEqual ([start.name, start.size, start.keep, start.recording], [name, 10, false, method]);
        assert.deepEqual (await stages(), ['start', 'piece', 'end']);

        // The plugin takes it from there.
        await fromPlugin ('capture', { stage: 'working', recording: true, progress: 0.5, message: 'Looking in ' + name + '.' });
        await drawn();
        assert.deepEqual ((await captureShown()).says, ['Looking in ' + name + '.']);
        await page.click ('.cpt [data-act="capstop"]');
        assert.equal ((await sentAs ('cancelCapture', 1)).length, 1, 'it is the plugin\'s to stop now');
        await fromPlugin ('capture', { stage: 'idle', message: 'Stopped.' });
    }

    // A recorder that writes a file for each microphone: they go together, and the plugin says if they don't belong.
    await openCapture ('away', 'sweep');
    await drop ([['Nave_Tr1.wav', 10], ['notes.txt', 3], ['Nave_Tr2.wav', 12]]);
    await ended();
    const [both] = await sentAs ('dropIr', 1);
    assert.deepEqual ([both.name, both.size, both.recording], ['Nave_Tr1.wav and Nave_Tr2.wav', 22, 'sweep']);
    assert.deepEqual (both.files, [{ name: 'Nave_Tr1.wav', size: 10 }, { name: 'Nave_Tr2.wav', size: 12 }]);
    await fromPlugin ('dropFailed', { name: both.name, why: 'Drenched can\'t tell <b>which</b>.' });
    await drawn();
    assert.deepEqual ((await captureShown()).wrong, ['Drenched can\'t tell <b>which</b>.']);
    await drop ([['Nave_Tr1.wav', 10], ['Nave_Tr2.wav', 12]]);
    await ended();
    await fromPlugin ('dropFailed', { name: both.name, large: true });
    await drawn();
    assert.deepEqual ((await captureShown()).wrong, ['Nave_Tr1.wav and Nave_Tr2.wav are too large to drop here. Use Load the recording.']);

    // One that is still on its way is stopped here: the plugin is told to forget it, and is sent no more.
    await openCapture ('away', 'sweep');
    await page.evaluate (() =>
    {
        const read = Blob.prototype.arrayBuffer;
        window.__pieces = [];
        Blob.prototype.arrayBuffer = function() { return new Promise (r => window.__pieces.push (() => r (read.call (this)))); };
        window.__restore = () => { Blob.prototype.arrayBuffer = read; };
    });
    await drop ([['Long.wav', 7 * 1024 * 1024]]);
    await page.evaluate (async () => { window.__pieces.shift()(); while (window.__pieces.length === 0) await window.__frame(); await window.__frame(); });
    assert.deepEqual ((await captureShown()).says, ['Reading Long.wav\u2026']);
    assert.equal (await page.$eval ('.cpt [data-cap="pk"]', e => e.textContent), '42%');
    assert.deepEqual (await stages(), ['start', 'piece']);
    await page.click ('.cpt [data-act="capstop"]');
    await page.evaluate (async () => { window.__pieces.shift()(); for (let i = 0; i < 5; ++i) await window.__frame(); window.__restore(); });
    assert.deepEqual (await stages(), ['start', 'piece', 'cancel']);
    const ids = (await sentAs ('dropIr', 3)).map (p => p.id);
    assert.ok (ids.every (id => id === ids[0]));
    assert.equal (await page.evaluate (() => window.__sent.some (([n]) => n === 'cancelCapture')), false);
    assert.deepEqual ((await captureShown()).says, ['Stopped.']);
    assert.deepEqual ((await captureShown()).buttons, ['capsave', 'capload']);

    // What is wrong with a recording is said in the window, which it was dropped on.
    await drop ([['score.pdf', 3]]);
    assert.deepEqual ((await captureShown()).wrong, ['score.pdf isn\u2019t a recording Drenched can read. Use WAV, AIFF or FLAC.']);
    assert.deepEqual (await stages(), []);
    await drop ([['Church.wav', 10]]);
    await ended();
    await fromPlugin ('dropFailed', { name: 'Church.wav' });
    await drawn();
    assert.deepEqual ((await captureShown()).wrong, ['Church.wav didn\u2019t reach the plugin whole. Drop it again.']);
    await drop ([['Church.wav', 10]]);
    await ended();
    await fromPlugin ('dropFailed', { name: 'Church.wav', large: true });
    await drawn();
    assert.deepEqual ((await captureShown()).wrong, ['Church.wav is too large to drop here. Use Load the recording.']);
    assert.equal (await page.evaluate (() => st.note), null, 'nothing about it on the main display, which the window covers');
    assert.deepEqual (errors, []);
});

test ('Describe a room: words are previewed and applied, a photograph is sent scaled, and the room is a space', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');

    // Opened from the Spaces browser's tools, the window takes the keyboard in its field.
    await page.focus ('[data-act="browse"]');
    await page.keyboard.press ('Enter');
    await drawn();
    await page.click ('.brw [data-act="describe"]');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.id), 'desc-q');
    assert.equal (await page.evaluate (() => document.querySelector ('[data-act="describego"]').disabled), true, 'nothing to hear yet');

    // Typing asks for a preview (apply false) once the typing pauses, and only then.
    await page.evaluate (() => { window.__sent = []; });
    await page.keyboard.type ('small tiled bathroom');
    const previews = await sentWith ('describe', 'words');
    assert.deepEqual (previews, [{ words: 'small tiled bathroom', apply: false }]);

    const preview = { name: 'Small tiled bathroom', kind: 'room', place: 'a bathroom', W: 1.5, D: 1.8, H: 2.2, mat: 'Tiles', bands: [1.2, 1.4, 1.6, 1.8, 1.8, 1.6, 1.2, 0.8],
                      pre: 2, dist: 30, el: 60, words: 'small tiled bathroom', understood: ['small', 'tiled', 'bathroom'], known: true, from: 'words', applied: false };
    await fromPlugin ('described', preview);
    await drawn();
    const read = await page.evaluate (() => document.getElementById ('desc-r').textContent);
    assert.match (read, /bathroom.*1\.5.*1\.8.*2\.2 m.*tiles/);
    assert.match (read, /small, tiled, bathroom/);
    assert.equal (await page.evaluate (() => document.querySelector ('[data-act="describego"]').disabled), false);
    assert.equal (await page.evaluate (() => document.activeElement.id), 'desc-q', 'the redraw kept the keyboard in the field');

    // Enter hears it: the same words, applied. The plugin's answer makes the room the space and closes the window.
    await page.evaluate (() => { window.__sent = []; });
    await page.keyboard.press ('Enter');
    assert.deepEqual (await sentWith ('describe', 'apply'), [{ words: 'small tiled bathroom', apply: true }]);
    await fromPlugin ('described', Object.assign ({}, preview, { applied: true }));
    await drawn();
    let state = await page.evaluate (() => ({ open: st.desc, space: SPACES[st.sp].id, name: SPACES[st.sp].name, described: DESCRIBED >= 0, note: st.note,
                                               head: document.querySelector ('#live .screen h1, #live .screen .name, #live .screen .sp-name')?.textContent || '' }));
    assert.equal (state.open, false);
    assert.equal (state.space, 'described');
    assert.equal (state.name, 'Small tiled bathroom');
    assert.ok (state.described);
    assert.match (state.note, /Small tiled bathroom.*bathroom/);

    // Reopened, the window remembers the words; the browser's tool names the room.
    await page.focus ('[data-act="browse"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.match (await page.evaluate (() => document.querySelector ('.brw [data-act="describe"]').textContent), /Describe a room.*Small tiled bathroom/);
    await page.click ('.brw [data-act="describe"]');
    await drawn();
    assert.equal (await page.evaluate (() => document.getElementById ('desc-q').value), 'small tiled bathroom');

    // Photograph asks the plugin to choose one; the window stays open and says so.
    await page.evaluate (() => { window.__sent = []; });
    await page.click ('[data-act="photo"]');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n]) => n === 'describePhoto')), [['describePhoto', {}]]);
    assert.equal (await page.evaluate (() => st.desc), true);

    // While the plugin looks, the field and buttons wait; an error frees them and is said.
    await fromPlugin ('described', { looking: true, name: 'kitchen' });
    await drawn();
    assert.deepEqual (await page.evaluate (() => [document.getElementById ('desc-q').disabled, document.querySelector ('[data-act="photo"]').disabled]), [true, true]);
    await fromPlugin ('described', { name: 'kitchen', error: 'the picture is upside down' });
    await drawn();
    assert.deepEqual (await page.evaluate (() => [document.getElementById ('desc-q').disabled, st.descBusy]), [false, null]);
    assert.match (await page.evaluate (() => st.note), /kitchen.*couldn.t be read.*upside down/);

    // Escape closes it and gives the keyboard back.
    await page.keyboard.press ('Escape');
    await drawn();
    assert.deepEqual (await page.evaluate (() => [st.desc, document.querySelector ('#live [inert]') === null]), [false, true]);

    // A photograph dropped on the window is scaled here to 224 x 224 and sent as RGB bytes.
    const dropped = await page.evaluate (async () =>
    {
        const canvas = document.createElement ('canvas');
        canvas.width = 640;
        canvas.height = 480;
        const g = canvas.getContext ('2d');
        g.fillStyle = '#c04020';
        g.fillRect (0, 0, 640, 480);
        g.fillStyle = '#2040c0';
        g.fillRect (320, 0, 320, 480);
        const blob = await new Promise (r => canvas.toBlob (r, 'image/png'));
        const data = new DataTransfer();
        data.items.add (new File ([blob], 'My Kitchen.PNG', { type: 'image/png' }));
        window.__sent = [];
        document.querySelector ('#live .screen').dispatchEvent (new DragEvent ('drop', { bubbles: true, cancelable: true, dataTransfer: data }));

        for (let wait = 0; wait < 200 && ! window.__sent.some (([n]) => n === 'describePhoto'); ++wait)
            await new Promise (r => setTimeout (r, 20));

        const sent = window.__sent.filter (([n]) => n === 'describePhoto').map (([, p]) => p);
        const rgb = sent.length ? Uint8Array.from (atob (sent[0].rgb), c => c.charCodeAt (0)) : new Uint8Array (0);
        const at = (x, y) => [rgb[(y * 224 + x) * 3], rgb[(y * 224 + x) * 3 + 1], rgb[(y * 224 + x) * 3 + 2]];
        return { count: sent.length, name: sent[0]?.name, bytes: rgb.length, left: at (20, 100), right: at (200, 100), busy: st.descBusy, note: st.note };
    });
    assert.equal (dropped.count, 1);
    assert.equal (dropped.name, 'My Kitchen');
    assert.equal (dropped.bytes, 224 * 224 * 3);
    assert.ok (dropped.left[0] > 150 && dropped.left[2] < 80, 'left half red: ' + dropped.left);
    assert.ok (dropped.right[2] > 150 && dropped.right[0] < 80, 'right half blue: ' + dropped.right);
    assert.equal (dropped.busy, 'My Kitchen');
    assert.match (dropped.note, /Looking at My Kitchen/);

    // The plugin's answer: the room from the photograph, named for the file, with what it saw.
    await fromPlugin ('described', { name: 'My Kitchen', kind: 'room', place: 'a kitchen', W: 4, D: 3, H: 2.4, mat: 'Tiles and wood', bands: [0.8, 0.7, 0.6, 0.6, 0.5, 0.5, 0.4, 0.3],
                                     pre: 5, dist: 35, el: 55, words: 'kitchen, tiles, wood', understood: ['kitchen', 'tiles', 'wood'], known: true, from: 'photo', applied: true,
                                     seen: [{ name: 'kitchen', probability: 0.81, indoors: true }, { name: 'galley', probability: 0.1, indoors: true }] });
    await drawn();
    state = await page.evaluate (() => ({ space: SPACES[st.sp].id, name: SPACES[st.sp].name, rec: SPACES[st.sp].rec, busy: st.descBusy, note: st.note }));
    assert.equal (state.space, 'described');
    assert.equal (state.name, 'My Kitchen');
    assert.match (state.rec, /photograph/);
    assert.equal (state.busy, null);
    assert.match (state.note, /My Kitchen.*kitchen \(81%\)/);

    // Every look draws the window with its field, its two buttons and the hint, over an inert screen.
    for (const look of await page.evaluate (() => SKINS.map (x => x.id)))
    {
        await page.goto ('about:blank');
        await open (look);
        await page.focus ('[data-act="browse"]');
        await page.keyboard.press ('Enter');
        await drawn();
        await page.click ('.brw [data-act="describe"]');
        await drawn();
        const seen = await page.evaluate (() =>
        {
            const dlg = document.querySelector ('#live .dsc');
            const box = (sel) => { const r = dlg?.querySelector (sel)?.getBoundingClientRect(); return r && r.width > 0 && r.height > 0; };
            return { dialog: !! dlg, field: box ('#desc-q'), hear: box ('[data-act="describego"]'), photo: box ('[data-act="photo"]'), hint: box ('.ct'),
                     inert: [...document.querySelector ('#live .screen').children].every (c => c === dlg || c.hasAttribute ('inert')),
                     focus: document.activeElement.id };
        });
        assert.deepEqual (seen, { dialog: true, field: true, hear: true, photo: true, hint: true, inert: true, focus: 'desc-q' }, look);
    }

    assert.deepEqual (errors, []);
});

/** Where the keyboard is: the open window it is in, and whether everything behind that window is inert. */
const whereFocus = () => page.evaluate (() =>
{
    const a = document.activeElement, screen = document.querySelector ('#live .screen');
    const dialog = [...screen.children].filter (c => c.getAttribute ('role') === 'dialog').pop() || null;
    return { inDialog: !! dialog && dialog.contains (a), body: a === document.body,
             behindInert: !! dialog && [...screen.children].every (c => c === dialog || c.hasAttribute ('inert')),
             fid: a.getAttribute ('data-fid'), act: a.getAttribute ('data-act') };
});

test ('A window holds the keyboard, and gives it back to the control that opened it', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    // Opened from the keyboard: Tab and Shift+Tab go round the window, Escape gives the
    // keyboard back to the control that opened it.
    for (const opener of ['[data-act="eq"]', '[data-act="wf"]', '[data-act="thru"]', '[data-act="licence"]', '.wmb[data-act="skins"]', '[data-act="browse"]'])
    {
        await page.focus (opener);
        await page.keyboard.press ('Enter');
        await drawn();
        let at = await whereFocus();
        assert.ok (at.inDialog && at.behindInert, opener + ' opened: ' + JSON.stringify (at));

        for (const key of ['Tab', 'Shift+Tab'])
            for (let i = 0; i < 40; ++i)
            {
                await page.keyboard.press (key);
                at = await whereFocus();
                assert.ok (at.inDialog, opener + ', ' + key + ' ' + (i + 1) + ' left the window: ' + JSON.stringify (at));
            }

        await page.keyboard.press ('Escape');
        await drawn();
        assert.ok (await page.evaluate ((sel) => document.activeElement === document.querySelector (sel) && ! document.querySelector ('#live [inert]'), opener),
                   opener + ': Escape left the keyboard at ' + JSON.stringify (await whereFocus()));
    }

    // A window opened from another (the browser's tools) gives the keyboard back to the first opener.
    await page.focus ('[data-act="browse"]');
    await page.keyboard.press ('Enter');
    await drawn();
    await page.focus ('.brw [data-act="scenes"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal ((await whereFocus()).inDialog, true);
    await page.focus ('.scn .cx');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-act')), 'browse', 'closed with its Close button');

    // A look picked from the keyboard: the keyboard is on the new look's own wordmark.
    await page.focus ('.wmb[data-act="skins"]');
    await page.keyboard.press ('Enter');
    await drawn();
    await page.focus ('.skins .sk[data-v="signal"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.deepEqual (await page.evaluate (() => [st.skin, document.activeElement.matches ('#live .s-signal .wmb[data-act="skins"]')]), ['signal', true]);

    // Capture closes itself when the room is captured: the keyboard goes back as well.
    await page.focus ('[data-act="browse"]');
    await page.keyboard.press ('Enter');
    await drawn();
    await page.focus ('.brw [data-act="capture"]');
    await page.keyboard.press ('Enter');
    await drawn();
    await fromPlugin ('capture', { stage: 'working', progress: 1, peakDb: -12, message: '' });
    await drawn();
    await fromPlugin ('capture', { stage: 'idle', progress: 0, peakDb: -100, message: '', loaded: true });
    await drawn();
    assert.deepEqual (await page.evaluate (() => [st.capture, document.activeElement.getAttribute ('data-act')]), [false, 'browse']);
    assert.deepEqual (errors, []);
});

/** The keys the page has passed on for the host since this last looked: each by its place on the
    keyboard, with the ones held with it, and with a minus as it comes up. */
const passed = () => page.evaluate (() =>
{
    const keys = window.__sent.filter (([name]) => name === 'hostKey').map (([, k]) =>
        (k.down ? '' : '-') + ['ctrl', 'alt', 'shift', 'meta'].filter (m => k[m]).map (m => m + '+').join ('') + k.code + (k.repeat ? '...' : ''));
    window.__sent.length = 0;
    return keys;
});

test ('A control clicked or dragged leaves the host its keys, and the keyboard keeps every control', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    await passed();

    const centre = async (sel) => { const b = await (await page.$ (sel)).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; };
    const decay = () => page.evaluate (() => decayOf (st.bands));

    // Click Decay, then Home (return to zero in many hosts): the decay stays, and the key isn't taken.
    const d0 = await decay();
    await page.mouse.click (...await centre ('[data-fid="kn-decay"]'));
    await drawn();
    await page.keyboard.press ('Home');
    await page.keyboard.press ('ArrowUp');
    await drawn();
    assert.equal (await decay(), d0, 'Home or an arrow after a click changed Decay');
    assert.deepEqual (await passed(), ['Home', '-Home', 'ArrowUp', '-ArrowUp'], 'keys the page did not use');

    // Drag Mix, then the arrows: Mix stays where the drag left it.
    const [mx, my] = await centre ('[data-fid="kn-mix"]');
    await page.mouse.move (mx, my);
    await page.mouse.down();
    await page.mouse.move (mx, my - 40, { steps: 4 });
    await page.mouse.up();
    await drawn();
    const mix = await page.evaluate (() => st.mix);
    await page.keyboard.press ('ArrowDown');
    await page.keyboard.press ('End');
    assert.equal (await page.evaluate (() => st.mix), mix);
    assert.deepEqual (await passed(), ['ArrowDown', '-ArrowDown', 'End', '-End']);

    // Click Freeze, then Space (play and stop in every host): Freeze stays on.
    await page.click ('[data-act="freeze"]');
    await drawn();
    await page.keyboard.press (' ');
    await drawn();
    assert.equal (await page.evaluate (() => st.freeze), true, 'Space after a click toggled Freeze back');
    assert.deepEqual (await passed(), ['Space', '-Space']);

    // Click a point on the decay graph, then the arrows: the band stays.
    const band = await page.evaluate (() => st.bands[3]);
    const [nx, ny] = await centre ('[data-fid="nd-3"]');
    await page.mouse.move (nx, ny);
    await page.mouse.down();
    await page.mouse.up();
    await drawn();
    const clicked = await page.evaluate (() => st.bands[3]);
    await page.keyboard.press ('ArrowUp');
    assert.equal (await page.evaluate (() => st.bands[3]), clicked);
    assert.ok (Math.abs (clicked - band) < 0.2);

    // Click an EQ point, then Delete: its gain stays. The window keeps the keyboard itself.
    await page.click ('[data-act="eq"]');
    await drawn();
    await page.evaluate (() => { st.eq3g = 6; window.schedule(); });
    await drawn();
    await page.mouse.click (...await centre ('[data-eqn="2"] circle'));
    await drawn();
    await page.keyboard.press ('Delete');
    await drawn();
    assert.equal (await page.evaluate (() => st.eq3g), 6, 'Delete after a click reset the EQ point');
    assert.deepEqual ((await passed()).filter (k => /Delete/.test (k)), [], 'Delete went to the host, which would delete something of its own');
    assert.deepEqual (await whereFocus(), { inDialog: true, body: false, behindInert: true, fid: 'dlg-eq', act: null });

    // From the keyboard every one of them still works.
    await page.focus ('[data-eqn="2"]');
    await page.keyboard.press ('Delete');
    assert.equal (await page.evaluate (() => st.eq3g), 0, 'Delete on an EQ point focused from the keyboard');
    await page.keyboard.press ('Escape');
    await drawn();
    await page.focus ('[data-act="freeze"]');
    await page.keyboard.press (' ');
    await drawn();
    assert.equal (await page.evaluate (() => st.freeze), false, 'Space on Freeze focused from the keyboard');
    await page.focus ('[data-fid="kn-decay"]');
    await page.keyboard.press ('Home');
    const low = await decay();
    assert.ok (low < 0.11, 'Home on Decay focused from the keyboard: ' + low);

    assert.deepEqual (await passed(), [], 'keys that worked a control went to the host as well');

    // Keys with Ctrl, Alt or Cmd held are the host's, even on a focused control.
    await page.keyboard.press ('Control+ArrowUp');
    await page.keyboard.press ('Alt+End');
    await page.keyboard.press ('Meta+ArrowUp');
    await page.keyboard.press ('Control+Shift+KeyS');
    assert.equal (await decay(), low);
    assert.deepEqual (await passed(), ['ctrl+ArrowUp', '-ctrl+ArrowUp', 'alt+End', '-alt+End', 'meta+ArrowUp', '-meta+ArrowUp', 'ctrl+shift+KeyS', '-ctrl+shift+KeyS']);

    // A text field clicked keeps the keyboard, to type in.
    await page.click ('input[data-fid="ro-mix"]');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-fid')), 'ro-mix');
    assert.deepEqual (errors, []);
});

/** Clicks the middle of an element with the mouse, and waits for what the click leaves the page to do. */
async function clickOn (sel)
{
    const b = await (await page.$ (sel)).boundingBox();
    await page.mouse.click (b.x + b.width / 2, b.y + b.height / 2);
    await drawn();
}

/** Presses Space and says whether the host got it (it would play). */
async function playsHost()
{
    await passed();
    await page.keyboard.press (' ');
    await page.waitForTimeout (20);
    const keys = await passed();
    assert.ok (keys.length === 0 || keys.join() === 'Space,-Space', 'one press sent ' + keys);
    return keys.length > 0;
}

test ('Every key that can be the host\'s is passed on, and no other', async () =>
{
    const codes = JSON.parse (fs.readFileSync (path.resolve (here, 'bridge.json'), 'utf8')).hostKeys;
    assert.ok (codes.length > 100, 'keys the plugin knows: ' + codes.length);
    await page.goto ('about:blank');
    await open ('anodised');
    await passed();

    // The keys as a browser says them, whatever this one makes of a keyboard it hasn't got.
    const press = (code, more = {}) => page.evaluate (([code, more]) =>
    {
        const { altGraph, ...rest } = more;
        const e = new KeyboardEvent ('keydown', { code, key: 'x', bubbles: true, cancelable: true, modifierAltGraph: !! altGraph, ...rest });
        // WebKit takes neither of these from a script.
        Object.defineProperty (e, 'keyCode', { value: rest.keyCode ?? 88 });
        Object.defineProperty (e, 'getModifierState', { value: m => m === 'AltGraph' && !! altGraph });
        document.activeElement.dispatchEvent (e);
        document.activeElement.dispatchEvent (new KeyboardEvent ('keyup', { code, key: 'x', bubbles: true }));
        return e.defaultPrevented;
    }, [code, more]);

    for (const code of codes)
    {
        assert.equal (await press (code), true, code + ' was left to the web view too');
        assert.deepEqual (await passed(), [code, '-' + code]);
    }

    for (const code of ['Tab', 'ShiftLeft', 'ControlRight', 'AltLeft', 'MetaLeft', 'CapsLock', 'NumLock', 'ContextMenu', 'PrintScreen', 'MediaPlayPause', 'F0', 'F25', '', 'Unidentified'])
        assert.equal (await press (code), false, code);

    // Something still being written, a letter typed with AltGr, and the window's own menu and closing.
    assert.equal (await press ('KeyA', { isComposing: true }), false);
    assert.equal (await press ('KeyA', { keyCode: 229 }), false);
    assert.equal (await press ('KeyQ', { ctrlKey: true, altKey: true, altGraph: true }), false);
    assert.equal (await press ('F4', { altKey: true }), false);
    assert.equal (await press ('Space', { altKey: true, key: ' ' }), false);
    assert.deepEqual (await passed(), []);

    // Copying what is selected is the page's; with nothing selected the host copies.
    await press ('KeyC', { ctrlKey: true });
    assert.deepEqual (await passed(), ['ctrl+KeyC', '-KeyC']);
    await page.evaluate (() => { const b = document.createElement ('p'); b.id = 'words'; b.textContent = 'some words'; b.style.userSelect = b.style.webkitUserSelect = 'text'; document.body.append (b); getSelection().selectAllChildren (b); });
    assert.equal (await press ('KeyC', { ctrlKey: true }), false);
    await page.evaluate (() => { getSelection().removeAllRanges(); document.getElementById ('words').remove(); });

    // Delete and Backspace alone go no further than the window, and with Ctrl they do.
    for (const key of ['Delete', 'Backspace'])
    {
        assert.equal (await press (key, { key }), true);
        assert.deepEqual (await passed(), [], key);
        await press (key, { key, ctrlKey: true });
        assert.deepEqual (await passed(), ['ctrl+' + key, '-' + key]);
    }

    assert.deepEqual (errors, []);
});

test ('A key held is passed on as held, and let go when the window loses the keyboard', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    await passed();

    await page.keyboard.down (' ');
    await page.keyboard.down (' ');
    assert.deepEqual (await passed(), ['Space', 'Space...']);
    await page.evaluate (() => window.dispatchEvent (new Event ('blur')));
    assert.deepEqual (await passed(), ['-Space']);
    await page.keyboard.up (' ');
    assert.deepEqual (await passed(), [], 'let go twice');

    // One that went down in a field comes up there too, wherever the keyboard is by then.
    await clickOn ('input[data-fid="ro-mix"]');
    await page.keyboard.down ('1');
    await page.evaluate (() => document.activeElement.blur());
    await page.keyboard.up ('1');
    assert.deepEqual (await passed(), []);
    assert.deepEqual (errors, []);
});

test ('A click on a value selects it whole in every look, so that typing replaces it', async (t) =>
{
    const selected = () => page.evaluate (() => { const a = document.activeElement; return a.value.slice (a.selectionStart, a.selectionEnd); });

    for (const look of everyLook)
    {
        await t.test (look, async () =>
        {
            await page.goto ('about:blank');
            await open (look);

            // WebKit, the web view on macOS and Linux, puts the caret where the mouse lets go of
            // text that was selected under it, unless the page has kept the release to itself.
            await page.evaluate (() => window.addEventListener ('mouseup', (e) =>
            {
                const a = document.activeElement;

                if (! e.defaultPrevented && a.matches ('input') && a.selectionStart === 0 && a.selectionEnd === a.value.length)
                    a.setSelectionRange (1, 1);
            }));

            const value = await page.evaluate (() =>
            {
                const seen = (n) => { const r = n.getBoundingClientRect(); return r.width > 0 && document.elementFromPoint (r.x + r.width / 2, r.y + r.height / 2) === n; };
                return [...document.querySelectorAll ('input.ro[data-type]')].filter (seen).map ((n) => n.dataset.fid).find ((f) => /size|decay/.test (f));
            });
            assert.ok (value, 'no value to click');
            const box = await (await page.$ (`[data-fid="${value}"]`)).boundingBox();
            const middle = box.y + box.height / 2;

            await page.mouse.click (box.x + box.width / 2, middle, { delay: 20 });
            assert.equal (await selected(), await page.evaluate (() => document.activeElement.value), 'after a click');
            assert.equal (await page.evaluate (() => document.activeElement.dataset.fid), value);

            // Once it has the keyboard, a click puts the caret where it is wanted, as in any field.
            await page.waitForTimeout (600);
            await page.mouse.click (box.x + box.width / 2, middle, { delay: 20 });
            assert.equal (await selected(), '', 'after a second click');
            assert.deepEqual (errors, []);
        });
    }
});

test ('Once a value is typed the host has its keys again, unless Tab brought the keyboard there', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const mix = () => page.evaluate (() => st.mix);

    // Clicked, typed, entered.
    await clickOn ('input[data-fid="ro-mix"]');
    await passed();
    await page.keyboard.press ('ControlOrMeta+KeyA');
    await page.keyboard.type ('31 ');
    assert.deepEqual (await passed(), [], 'what was typed went to the host');
    await page.keyboard.press ('Enter');
    assert.deepEqual (await passed(), [], 'the Enter that ends it went to the host');
    assert.equal (await mix(), 31);
    assert.equal (await playsHost(), true, 'Space after a typed value');
    assert.equal (await shown ('ro-mix'), '31%');

    // Thought better of: the value it had, and the host's keys.
    await clickOn ('input[data-fid="ro-mix"]');
    await page.keyboard.press ('ControlOrMeta+KeyA');
    await page.keyboard.type ('77');
    await page.keyboard.press ('Escape');
    assert.equal (await playsHost(), true, 'Space after Escape');
    assert.equal (await mix(), 31);
    assert.equal (await shown ('ro-mix'), '31%');

    // A knob clicked twice to type.
    const knob = await (await page.$ ('[data-fid="kn-mix"]')).boundingBox();
    await page.mouse.dblclick (knob.x + knob.width / 2, knob.y + knob.height / 2);
    await drawn();
    await page.keyboard.type ('42');
    await page.keyboard.press ('Enter');
    assert.equal (await mix(), 42);
    assert.equal (await playsHost(), true, 'Space after a value typed for a knob');

    // Reached with Tab, a field keeps the keyboard, for Tab to go on from.
    await page.focus ('input[data-fid="ro-mix"]');
    await page.keyboard.press ('ControlOrMeta+KeyA');
    await page.keyboard.type ('55');
    await page.keyboard.press ('Enter');
    assert.equal (await mix(), 55);
    assert.equal ((await whereFocus()).fid, 'ro-mix');
    assert.equal (await playsHost(), false, 'Space in a field');

    // So does one clicked first and then left and come back to with Tab.
    await clickOn ('input[data-fid="ro-mix"]');
    await page.keyboard.press ('Tab');
    await page.keyboard.press ('Shift+Tab');
    assert.equal ((await whereFocus()).fid, 'ro-mix');
    await page.keyboard.press ('Enter');
    assert.equal ((await whereFocus()).fid, 'ro-mix');
    assert.deepEqual (errors, []);
});

test ('A window opened with the mouse gives the host its keys back when it closes', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const space = () => page.evaluate (() => SPACES[st.sp].id);
    const first = await space();

    // Spaces, a search and Enter: a new space, and Space plays.
    await clickOn ('[data-act="browse"]');
    await page.keyboard.type ('chapel');
    await drawn();
    await page.keyboard.press ('Enter');
    await drawn();
    const second = await space();
    assert.notEqual (second, first);
    assert.equal (await playsHost(), true, 'Space after choosing a space');
    assert.equal (await page.evaluate (() => st.browse), false, 'Space opened Spaces again');

    // Closed without choosing.
    await clickOn ('[data-act="browse"]');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await playsHost(), true, 'Space after closing Spaces');
    assert.equal (await page.evaluate (() => st.browse), false);

    // Tab goes on from the control that opened it all the same.
    await clickOn ('[data-act="browse"]');
    await page.keyboard.press ('Escape');
    await drawn();
    await page.keyboard.press ('Tab');
    await page.keyboard.press ('Shift+Tab');
    assert.equal ((await whereFocus()).act, 'browse');

    // From the keyboard, that control has it back, and Space presses it.
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await page.evaluate (() => st.browse), true);
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal ((await whereFocus()).act, 'browse');
    assert.equal (await playsHost(), false);
    assert.equal (await page.evaluate (() => st.browse), true, 'Space on the focused control');
    assert.deepEqual (errors, []);
});

test ('In a window with a list the host has its keys, and a letter typed searches', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    await clickOn ('[data-act="browse"]');

    // A click beside the list: the keyboard is on the window itself.
    await clickOn ('.brw h2, .brw .dt, .brw b');
    assert.deepEqual ((await whereFocus()).fid, await page.evaluate (() => document.querySelector ('.brw').getAttribute ('data-fid')), 'the window itself has the keyboard');
    assert.equal (await playsHost(), true, 'Space in Spaces, with nothing being typed');
    await passed();
    await page.keyboard.type ('ch');
    await drawn();
    assert.equal (await page.$eval ('#brw-q', q => q.value), 'ch');
    assert.deepEqual (await passed(), [], 'letters typed to search went to the host');
    assert.equal (await playsHost(), false, 'Space in the search');
    assert.deepEqual (errors, []);
});

test ('The first key after a click shows where it takes the keyboard', async () =>
{
    // WebKit goes by how the control before was reached: left to itself it shows nothing after a click in a window.
    const goesTo = async (key, sel, where) =>
    {
        await page.keyboard.press (key);
        await drawn();
        const at = await page.evaluate (s => { const a = document.activeElement; return { there: a.matches (s), ring: a.matches (':focus-visible'), it: a.outerHTML.slice (0, 80) }; }, sel);
        assert.deepEqual ([at.there, at.ring], [true, true], where + ', then ' + key + ': ' + at.it);
    };

    await page.goto ('about:blank');
    await open ('anodised');
    await clickOn ('[data-fid="kn-decay"]');
    await goesTo ('Tab', '#live [data-fid]', 'a knob clicked');

    for (const key of ['Tab', 'Shift+Tab'])
    {
        await page.goto ('about:blank');
        await open ('anodised');
        await clickOn ('[data-act="browse"]');
        await clickOn ('.brw h2, .brw .dt, .brw b');
        await goesTo (key, '.brw button, .brw input, .brw [tabindex]:not([role="dialog"])', 'a click beside the list of spaces');
        await goesTo ('Escape', '[data-act="browse"]', 'and on from there');
    }

    // the button that has the keyboard now opens a window, with nothing clicked since
    await goesTo ('Enter', '#brw-q', 'Spaces opened with a key');
    await page.keyboard.press ('Escape');
    await drawn();
    await clickOn ('[data-act="browse"]');
    await clickOn ('[data-act="irs"]');
    await fromPlugin ('irs', { list: ['Hall.wav', 'Room.wav'].map ((name, i) => ({ id: 'f' + i, name, group: 'Mine' })), folder: '/Mine', missing: false, reading: false, more: false, current: '' });
    await drawn();
    await clickOn ('.irs h2, .irs .dt, .irs b');
    await page.keyboard.type ('.wav');
    await drawn();
    await goesTo ('ArrowDown', '.irr[data-v="f0"]', 'typed to search your own impulse responses');
    await goesTo ('ArrowDown', '.irr[data-v="f1"]', 'the same list');
    assert.deepEqual (errors, []);
});

test ('A drop-down that was clicked gives the host its keys back once something is chosen', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    await clickOn ('[data-act="browse"]');
    const drop = '.brw-snd select';
    const other = await page.$eval (drop, s => [...s.options].map (o => o.value).find (v => v !== s.value));

    // However short the click, its list stays open; closed without a choice, the keys are the host's again.
    // (Without a screen only Chromium opens the list at all.)
    if (chromium)
    {
        const isOpen = () => page.$eval (drop, s => s === document.activeElement && s.matches (':open'));
        await clickOn (drop);
        assert.equal (await isOpen(), true, 'the list a click opened');
        await page.keyboard.press ('Escape');
        assert.equal (await isOpen(), false, 'the list after Escape');
        assert.equal (await page.evaluate (() => !! st.browse), true, 'the window after the list closed');
        assert.equal (await playsHost(), true, 'Space after a list closed without a choice');
    }

    // The list itself is the system's, which a test can't click in: opened, and then its choice made.
    await clickOn (drop);
    await page.selectOption (drop, other);
    await drawn();
    assert.equal (await page.$eval (drop, s => s.value), other);
    assert.equal (await playsHost(), true, 'Space after a choice');

    // Focused from the keyboard it keeps it, as its own keys choose.
    await page.focus (drop);
    await passed();
    await page.keyboard.press ('ArrowUp');
    await drawn();
    assert.equal (await page.evaluate (d => document.activeElement === document.querySelector (d), drop), true);
    assert.deepEqual (await passed(), []);
    assert.deepEqual (errors, []);
});

test ('The corner can be dragged for another size in every look, and covers nothing', async () =>
{
    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);

        const box = await (await page.$ ('#corner')).boundingBox();
        const { width, height } = page.viewportSize();
        assert.deepEqual ([box.x + box.width, box.y + box.height], [width, height], look + ': it is the corner of the window');

        const under = await page.evaluate (() =>
        {
            const c = document.getElementById ('corner'), r = c.getBoundingClientRect();
            const top = document.elementFromPoint (r.right - 3, r.bottom - 3) === c;
            c.style.pointerEvents = 'none';
            const e = document.elementFromPoint (r.right - 3, r.bottom - 3);
            c.style.pointerEvents = '';
            return { top, control: !! (e && e.closest ('button, input, select, [data-act], [data-type]')) };
        });
        assert.deepEqual (under, { top: true, control: false }, look);

        const told = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'corner').map (([, what]) => what));
        const x = box.x + box.width - 3, y = box.y + box.height - 3;
        await page.mouse.move (x, y);
        await page.mouse.move (x - 1, y);
        assert.deepEqual (await told(), [], look + ': only pointing at it');

        await page.mouse.down();
        await page.evaluate (() => window.dispatchEvent (new Event ('blur'))); // as in some hosts at every press
        await page.mouse.move (x - 100, y - 60, { steps: 5 });
        await page.waitForTimeout (40);
        await page.mouse.up();
        const drag = await told();
        assert.equal (drag[0], 'taken', look);
        assert.ok (drag.length > 1 && drag.slice (1).every (w => w === 'moved'), look + ': ' + drag);

        await page.mouse.move (x - 200, y - 120, { steps: 3 });
        await page.waitForTimeout (40);
        assert.equal ((await told()).length, drag.length, look + ': let go');

        await page.mouse.dblclick (x, y);
        assert.equal ((await told()).at (-1), 'usual', look);
    }

    assert.deepEqual (errors, []);
});

// Plays WebKitGTK's part in Chromium: without a screen no other browser opens a drop-down's list.
test ('The press after a drop-down was used works, though Linux leaves half of it out', { skip: ! chromium }, async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    // WebKitGTK gives the mouse to an open list: the page isn't told that the button came up,
    // and then not that it went down again either, but for mousedown.
    await page.evaluate (() =>
    {
        let down = null;
        const hide = e => e.stopImmediatePropagation();
        window.addEventListener ('pointerdown', e => { if (! e.isTrusted) return; if (down) hide (e); else if (e.target.matches ('select')) down = e.target; }, true);
        window.addEventListener ('pointerup', e => { if (down && e.target === down) hide (e); else down = null; }, true);
    });

    const drop = '.brw-snd select';
    const drag = async () =>
    {
        const before = await page.evaluate (() => st.mix);
        const knob = await (await page.$ ('[data-fid="kn-mix"]')).boundingBox();
        await page.mouse.move (knob.x + knob.width / 2, knob.y + knob.height / 2);
        await page.mouse.down();
        await page.mouse.move (knob.x + knob.width / 2, knob.y + knob.height / 2 - 20, { steps: 4 });
        await page.mouse.up();
        await drawn();
        return await page.evaluate (() => st.mix) - before;
    };

    await clickOn ('[data-act="browse"]');
    await clickOn (drop);
    await page.keyboard.press ('Escape');
    await clickOn (drop);
    await page.keyboard.press ('Escape');
    assert.equal (await playsHost(), true, 'Space after a list opened twice and closed');

    await clickOn (drop);
    await page.keyboard.press ('Escape');
    await page.evaluate (() => { st.browse = false; window.schedule(); });
    await drawn();
    const first = await drag(), second = await drag();
    assert.ok (first > 0, 'the first drag after a drop-down moved the knob by ' + first);
    assert.ok (second > 0 && Math.abs (second - first) <= 1, `one drag moved it by ${first}, the next by ${second}`);
    assert.deepEqual (errors, []);
});

test ('A Mac\'s web view hands keys on by itself, so there the page passes none', async () =>
{
    const mac = await browser.newPage ({ viewport: { width: 1200, height: 760 } });

    try
    {
        await mac.addInitScript (() => Object.defineProperty (navigator, 'platform', { get: () => 'MacIntel' }));
        await mac.addInitScript (fakePlugin);
        await mac.goto (page0 + '?k=anodised#anodised');
        await mac.waitForTimeout (100);
        await drawn (mac);
        await mac.evaluate (() => { window.__left = []; window.addEventListener ('keydown', e => window.__left.push ([e.key, e.defaultPrevented])); });

        for (const key of [' ', 'Home', 'Meta+KeyS', 'Delete', 'Backspace'])
            await mac.keyboard.press (key);

        assert.deepEqual (await mac.evaluate (() => window.__sent.filter (([n]) => n === 'hostKey')), []);
        assert.deepEqual (await mac.evaluate (() => window.__left.filter (([k]) => k !== 'Meta')),
                          [[' ', false], ['Home', false], ['s', false], ['Delete', true], ['Backspace', true]]);

        // There the click on a drop-down ends for the page once its list has closed.
        await mac.evaluate (() => { st.browse = true; window.schedule(); });
        await drawn (mac);
        const drop = await (await mac.waitForSelector ('.brw-snd select')).boundingBox();
        await mac.mouse.click (drop.x + drop.width / 2, drop.y + drop.height / 2);
        await drawn (mac);
        assert.equal (await mac.evaluate (() => document.activeElement.matches ('select')), false, 'a drop-down kept the keyboard');
    }
    finally
    {
        await mac.close();
    }
});

test ('Every focusable field has its own focus id in every look, so a redraw keeps focus where it was', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const repeated = [];

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);

        for (const [mode, view] of [['studio', 'plan'], ['studio', 'section'], ['stage', 'plan']])
        {
            await page.evaluate (([m, v]) => { st.mode = m; st.view = v; window.schedule(); }, [mode, view]);
            await drawn();
            const fids = await page.evaluate (() => [...document.querySelectorAll ('#live [data-fid]')].map (e => e.getAttribute ('data-fid')));
            for (const f of new Set (fids.filter ((f, i) => fids.indexOf (f) !== i)))
                repeated.push (look + ' ' + mode + ' ' + view + ': ' + f);
        }
    }

    assert.deepEqual (repeated, []);
});

test ('Only the main button drags a control: a right press opens the host\'s menu instead', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    const centre = async (sel) => { const b = await (await page.$ (sel)).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; };
    const values = () => page.evaluate (() => ({ mix: st.mix, band: st.bands[3], sent: window.__sent.length }));
    const before = await values();

    for (const [sel, dy] of [['[data-fid="kn-mix"]', -60], ['[data-fid="nd-3"]', -40]])
        for (const button of ['right', 'middle'])
        {
            const [x, y] = await centre (sel);
            await page.mouse.move (x, y);
            await page.mouse.down ({ button });
            await page.mouse.move (x, y + dy, { steps: 4 });
            await page.mouse.up ({ button });
            await drawn();
        }

    assert.deepEqual (await values(), before, 'a right or middle drag changed a value');

    // The main button still drags.
    const [x, y] = await centre ('[data-fid="kn-mix"]');
    await page.mouse.move (x, y);
    await page.mouse.down();
    await page.mouse.move (x, y - 60, { steps: 4 });
    await page.mouse.up();
    await drawn();
    assert.ok ((await values()).mix > before.mix, 'a left drag no longer moves Mix');
});

test ('The Decay knob covers the whole range of the bands, and never moves against the key', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const all = (v) => Object.fromEntries (['decay63', 'decay125', 'decay250', 'decay500', 'decay1k', 'decay2k', 'decay4k', 'decay8k'].map (id => [id, v]));
    const knob = () => page.evaluate (() =>
    {
        const k = document.querySelector ('[data-fid="kn-decay"]');
        return { bands: st.bands.slice(), now: +k.getAttribute ('aria-valuenow'), min: +k.getAttribute ('aria-valuemin'), max: +k.getAttribute ('aria-valuemax') };
    });

    // Every band at the 20 s ceiling: the knob reports 20 within its range, and Up leaves it there.
    await fromPlugin ('state', { params: all (20) });
    await drawn();
    await page.focus ('[data-fid="kn-decay"]');
    let k = await knob();
    assert.deepEqual ([k.now, k.min, k.max], [20, 0.1, 20]);
    for (const key of ['ArrowUp', 'PageUp', 'Shift+ArrowUp', 'End'])
        await page.keyboard.press (key);
    await drawn();
    assert.deepEqual ((await knob()).bands, Array (8).fill (20), 'a step up pulled the bands down');
    await page.keyboard.press ('ArrowDown');
    await drawn();
    k = await knob();
    assert.ok (k.bands.every (b => b < 20) && k.now < 20 && k.now >= k.min, JSON.stringify (k));

    // Long but under the old 12 s end: Up still lengthens it.
    await fromPlugin ('state', { params: all (15) });
    await drawn();
    await page.keyboard.press ('ArrowUp');
    await drawn();
    assert.ok ((await knob()).bands.every (b => b > 15));

    // At the 0.1 s floor, and just above it, a step down never raises it.
    for (const v of [0.1, 0.14])
    {
        await fromPlugin ('state', { params: all (v) });
        await drawn();
        for (const key of ['ArrowDown', 'Shift+ArrowDown', 'PageDown', 'Home'])
            await page.keyboard.press (key);
        await drawn();
        k = await knob();
        assert.ok (k.bands.every (b => b <= v) && k.now >= k.min, v + ': ' + JSON.stringify (k));
    }

    // A small step up from just above the floor never lowers it either.
    await fromPlugin ('state', { params: all (0.14) });
    await drawn();
    await page.keyboard.press ('Shift+ArrowUp');
    await drawn();
    assert.ok ((await knob()).bands.every (b => b >= 0.14));
    assert.deepEqual (errors, []);
});

/** Pixels around the focused control whose colour focused and unfocused differ by 3:1 or more. */
async function focusRing()
{
    const box = await page.evaluate (() =>
    {
        const a = document.activeElement;
        if (! a || a === document.body)
            return null;
        const r = a.getBoundingClientRect();
        return { x: r.left, y: r.top, w: r.width, h: r.height, id: a.getAttribute ('data-fid') || [a.getAttribute ('data-act'), a.getAttribute ('data-v'), a.getAttribute ('data-k')].filter (Boolean).join (' ') || a.tagName };
    });

    if (! box)
        return null;

    const m = 6, x = Math.max (0, Math.floor (box.x - m)), y = Math.max (0, Math.floor (box.y - m));
    const clip = { x, y, width: Math.min (1200, Math.ceil (box.x + box.w + m)) - x, height: Math.min (page.viewportSize().height, Math.ceil (box.y + box.h + m)) - y };

    if (clip.width <= 0 || clip.height <= 0)
        return { ...box, count: 0 };

    const focused = await page.screenshot ({ clip });
    await page.evaluate (() => { window.__ring = document.activeElement; window.__ring.blur(); });
    const plain = await page.screenshot ({ clip });
    await page.evaluate (() => window.__ring.focus ({ preventScroll: true }));

    const count = await page.evaluate (async ([a, b]) =>
    {
        const pixels = async (s) =>
        {
            const bitmap = await createImageBitmap (new Blob ([Uint8Array.from (atob (s), c => c.charCodeAt (0))], { type: 'image/png' }));
            const ctx = new OffscreenCanvas (bitmap.width, bitmap.height).getContext ('2d');
            ctx.drawImage (bitmap, 0, 0);
            return ctx.getImageData (0, 0, bitmap.width, bitmap.height).data;
        };
        const lum = (r, g, b) => [r, g, b].map (v => (v /= 255) <= 0.03928 ? v / 12.92 : Math.pow ((v + 0.055) / 1.055, 2.4)).reduce ((s, v, i) => s + v * [0.2126, 0.7152, 0.0722][i], 0);
        const p = await pixels (a), q = await pixels (b);
        let n = 0;

        for (let i = 0; i < p.length; i += 4)
        {
            const l1 = lum (p[i], p[i + 1], p[i + 2]), l2 = lum (q[i], q[i + 1], q[i + 2]);
            n += (Math.max (l1, l2) + 0.05) / (Math.min (l1, l2) + 0.05) >= 3 ? 1 : 0;
        }

        return n;
    }, [focused.toString ('base64'), plain.toString ('base64')]);

    return { ...box, count };
}

test ('Every control shows where the keyboard is, at 3:1 or more, in every look', async () =>
{
    // Tab through each look, Studio and Stage, and through two windows, measuring the change
    // focus makes around each control: at least its perimeter in pixels must change by 3:1.
    const weak = [];

    for (const look of everyLook)
    {
        for (const where of ['studio', 'stage', ...(look === 'signal' || look === 'catalogue' ? ['capture', 'eq'] : [])])
        {
            await page.goto ('about:blank');
            await open (look);
            await page.evaluate ((w) =>
            {
                if (w === 'stage')
                    st.mode = 'stage';
                else if (w === 'capture')
                    st.capture = true;
                else if (w === 'eq')
                    st.eq = true;
                window.schedule();
            }, where);
            await drawn();
            await page.mouse.move (1199, 1);
            const seen = new Set();

            for (let i = 0; i < 80; ++i)
            {
                await page.keyboard.press ('Tab');
                const r = await focusRing();

                if (! r)
                    break;

                const key = r.id + '@' + Math.round (r.x) + ',' + Math.round (r.y);

                if (seen.has (key))
                    break;

                seen.add (key);

                if (r.count < 2 * (r.w + r.h))
                    weak.push (look + ' ' + where + ' ' + r.id + ': ' + r.count + ' of ' + Math.round (2 * (r.w + r.h)));
            }

            assert.ok (seen.size >= (where === 'eq' || where === 'capture' ? 8 : 30), look + ' ' + where + ': only ' + seen.size + ' controls reached');
        }
    }

    assert.deepEqual (weak, []);
    assert.deepEqual (errors, []);
});

test ('Status messages are announced from one region the redraws never touch', async () =>
{
    await page.goto ('about:blank');
    await open ('field');
    const regions = () => page.evaluate (() =>
    {
        const say = document.getElementById ('say'), err = document.getElementById ('say-err');
        return { polite: say.textContent.trim(), alert: err.textContent.trim(), role: say.getAttribute ('role'), live: say.getAttribute ('aria-live'), alertRole: err.getAttribute ('role'),
                 outside: ! document.getElementById ('live').contains (say), same: say.__mark === true };
    });
    await page.evaluate (() => { document.getElementById ('say').__mark = true; });

    // A space chosen: "<space> loaded" is said once, and stays through redraws and meter ticks.
    await page.focus ('[data-act="next"]');
    await page.keyboard.press ('Enter');
    await drawn();
    let r = await regions();
    assert.match (r.polite, /loaded/);
    assert.deepEqual ([r.role, r.live, r.alertRole, r.outside], ['status', 'polite', 'alert', true]);
    const said = r.polite;

    for (let i = 0; i < 5; ++i)
    {
        await fromPlugin ('meters', { inL: -10 - i, inR: -12, outL: -8, outR: -9, spk: [-8, -9] });
        await fromPlugin ('state', { params: { size: 100 + i } });
        await page.waitForTimeout (30);
    }

    r = await regions();
    assert.equal (r.polite, said, 'redraws or meters changed what was said');
    assert.ok (r.same, 'the region was replaced');

    // The same message again is said again.
    await page.evaluate (() => { st.note = null; window.schedule(); });
    await drawn();
    await page.evaluate ((n) => { st.note = n; window.schedule(); }, await page.evaluate (() => '<b>' + SPACES[st.sp].name + '</b> loaded. Lock a value to hold it when you change space.'));
    await drawn();
    assert.notEqual (await page.evaluate (() => document.getElementById ('say').textContent), said);

    // Errors are said assertively: a match that failed, a file that didn't load, a capture that failed.
    await fromPlugin ('matched', { error: 'The recording is too short.' });
    await drawn();
    r = await regions();
    assert.match (r.alert, /No match\. The recording is too short\./);
    assert.equal (r.polite, '');

    await fromPlugin ('matched', { listening: true, file: 'Room.wav' });
    await drawn();
    r = await regions();
    assert.match (r.polite, /Listening to Room\.wav/);

    await fromPlugin ('state', { ui: { irEvent: 1, irError: '' } });
    await fromPlugin ('state', { ui: { irEvent: 2, irError: 'Not a sound file.' } });
    await drawn();
    assert.match ((await regions()).alert, /didn.t load\. Not a sound file\./);

    // One file of a pair plays, and it is said what is missing.
    await fromPlugin ('state', { ui: { irEvent: 3, irError: '', irRemark: 'Hall <b>R.wav belongs with it. Load them together to hear the whole recording.' } });
    await drawn();
    assert.match ((await regions()).polite, /loaded\. Hall <b>R\.wav belongs with it\./);

    await page.evaluate (() => { st.capture = true; window.schedule(); });
    await drawn();
    await fromPlugin ('capture', { stage: 'failed', progress: 0, peakDb: -100, message: 'No microphone signal.' });
    await drawn();
    assert.equal ((await regions()).alert, 'No microphone signal.');
    assert.deepEqual (await page.evaluate (() => [...document.querySelectorAll ('#live [aria-live],#live [role="status"],#live [role="alert"]')].length), 0, 'a live region inside the redrawn page');
    assert.deepEqual (errors, []);
});

test ('Stage shows the output the plugin has: its layout, and a meter per channel', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    const layouts = [
        ['2.0', ['L', 'R'], 'Output, Stereo, 2 channels'],
        ['1.0', ['M'], 'Output, Mono, 1 channel'],
        ['5.1', ['L', 'R', 'C', 'Lfe', 'Ls', 'Rs'], 'Output, 5.1, 6 channels'],
        ['9.1.6', ['L', 'R', 'C', 'Lfe', 'Ls', 'Rs', 'Lss', 'Rss', 'Wl', 'Wr', 'Tfl', 'Tfr', 'Trl', 'Trr', 'Tsl', 'Tsr'], 'Output, 9.1.6, 16 channels'],
        ['Ambisonics (AmbiX)', ['W', 'Y', 'Z', 'X'], 'Output, Ambisonics (AmbiX), 4 channels'],
        ['Ambisonics (AmbiX), 3rd order', [...'WYZXVTRSUQOMKLNP'], 'Output, Ambisonics (AmbiX), 3rd order, 16 channels'],
    ];

    for (const [layout, names, label] of layouts)
    {
        await fromPlugin ('state', { ui: { mode: 'stage', layout, outputs: names.map (n => ({ name: n, wet: n !== 'Lfe' })) } });
        await drawn();
        await fromPlugin ('meters', { inL: -20, inR: -20, outL: -6, outR: -9, spk: names.map ((_, i) => -6 - 3 * i) });
        await page.waitForTimeout (20);

        const shown = await page.evaluate (() =>
        {
            const met = document.querySelector ('.stg-met'), box = met.getBoundingClientRect();
            return { label: met.querySelector ('.lbl').textContent, names: [...met.querySelectorAll ('.mt span')].map (s => s.textContent),
                     levels: [...met.querySelectorAll ('.mt em')].map (e => e.textContent),
                     inside: [...met.querySelectorAll ('.mt')].every (m => { const r = m.getBoundingClientRect(); return r.left >= box.left && r.right <= box.right; }) };
        });

        assert.equal (shown.label, label);
        assert.deepEqual (shown.names, names);
        assert.deepEqual (shown.levels, names.map ((_, i) => (-6 - 3 * i).toFixed (1).replace ('-', '−')));
        assert.ok (shown.inside, layout + ': a meter is outside the panel');
    }

    // Back to Studio: the next test opens this look at the same address, which keeps the view.
    await fromPlugin ('state', { ui: { mode: 'studio', layout: '2.0', outputs: [{ name: 'L', wet: true }, { name: 'R', wet: true }] } });
    await drawn();
    assert.deepEqual (errors, []);
});

test ('On an Ambisonic output, Reverb speakers says there are no speakers to set', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');

    const speakersWindow = async (layout, outputs) =>
    {
        await fromPlugin ('state', { ui: { mode: 'studio', layout, outputs } });
        await drawn();
        await page.click ('[data-act="browse"]');
        await drawn();
        await page.click ('.brw [data-act="speakers"]');
        await drawn();
        const shown = await page.evaluate (() => ({ text: document.querySelector ('.spkd').textContent, fields: document.querySelectorAll ('.spkd input').length }));
        await page.click ('.spkd .cx');
        await drawn();
        return shown;
    };

    const ambisonic = await speakersWindow ('Ambisonics (AmbiX)', ['W', 'Y', 'Z', 'X'].map (name => ({ name, wet: true })));
    assert.match (ambisonic.text, /sound field rather than speakers/);
    assert.equal (ambisonic.fields, 0);

    const third = await speakersWindow ('Ambisonics (AmbiX), 3rd order', [...'WYZXVTRSUQOMKLNP'].map (name => ({ name, wet: true })));
    assert.match (third.text, /Ambisonics \(AmbiX\), 3rd order, a sound field rather than speakers/);
    assert.equal (third.fields, 0);

    const stereo = await speakersWindow ('2.0', [{ name: 'L', wet: true }, { name: 'R', wet: true }]);
    assert.equal (stereo.fields, 4);
    assert.deepEqual (errors, []);
});

test ('Reverb speakers: Mute keeps a speaker\'s level, and Solo plays speakers alone while the window is open', async () =>
{
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const solos = () => page.evaluate (() => window.__sent.filter (([m]) => m === 'speakerSolo').map (([, p]) => p.speakers));
    const kept = async () => (await sentWith ('ui', 'speakers')).at (-1).speakers;
    const outputs = names => names.map (name => ({ name, wet: name !== 'Lfe' }));
    const surround = outputs (['L', 'R', 'C', 'Lfe', 'Ls', 'Rs']);

    for (const look of looks)
    {
        const at = (act, i) => '.spkd [data-act="' + act + '"][data-i="' + i + '"]';
        const pressed = (act, i) => page.getAttribute (at (act, i), 'aria-pressed');
        const level = () => page.inputValue ('.spkd [data-fid="spl-4"]');
        const off = () => page.$$eval ('.spkd .spr.off b', l => l.map (e => e.textContent));
        const windowed = async on => { await page.evaluate (o => { st.spk = o; window.schedule(); }, on); await drawn(); };

        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('state', { ui: { mode: 'studio', layout: '5.1', outputs: surround, speakers: '0 0;0 0;0 0;0 0;-3 20;0 0' } });
        await windowed (true);
        assert.equal (await page.locator ('.spkd [data-act="spkmute"]').count(), 5, look + ': none for the LFE');
        assert.equal (await page.locator ('.spkd [data-act="spksolo"]').count(), 5, look);

        // The headings stand over their fields, nothing is cut short, and the window fits.
        assert.deepEqual (await page.evaluate (() =>
        {
            const box = s => document.querySelector (s).getBoundingClientRect();
            const heads = [...document.querySelectorAll ('.spkd .sph span')].map (e => e.getBoundingClientRect().left);
            const fields = ['.spkd .spr b', '.spkd .spr .bar', '.spkd [data-fid="spl-0"]', '.spkd [data-fid="spd-0"]'].map (s => box (s).left);
            const cut = [...document.querySelectorAll ('.spkd .sph span, .spkd .spr b, .spkd .spr button, .spkd .spr input')].filter (e => e.scrollWidth > e.clientWidth + 1 && e.clientWidth > 0);
            const c = box ('.spkd .cbox'), l = document.querySelector ('.spkd .spl'), label = document.createRange();
            label.selectNodeContents (document.querySelector ('.spkd [data-act="spkreset"]'));
            return { over: heads.every ((h, i) => Math.abs (h - fields[i]) < 1), cut: cut.map (e => e.textContent || e.value), wide: l.scrollWidth > l.clientWidth, inside: c.top >= 0 && c.bottom <= innerHeight, resetLines: label.getClientRects().length };
        }), { over: true, cut: [], wide: false, inside: true, resetLines: 1 }, look);

        // Muted, it is saved as off, which a Drenched from before Mute plays too, with its own level after.
        await page.click (at ('spkmute', 4));
        assert.equal (await kept(), '0 0;0 0;0 0;0 0;-60 20 -3;0 0', look);
        assert.deepEqual ([await pressed ('spkmute', 4), await level(), await off()], ['true', '\u22123.0 dB', ['Ls']], look);

        // A level typed meanwhile is the one it goes back to.
        await page.fill ('.spkd [data-fid="spl-4"]', '-6');
        await page.keyboard.press ('Enter');
        assert.equal (await kept(), '0 0;0 0;0 0;0 0;-60 20 -6;0 0', look);
        await page.click (at ('spkmute', 4));
        assert.equal (await kept(), '0 0;0 0;0 0;0 0;-6 20;0 0', look);
        assert.deepEqual ([await pressed ('spkmute', 4), await off()], ['false', []], look);

        // Solos add up, are never saved, and dim the speakers that don't play.
        const saves = (await sentWith ('ui', 'speakers')).length;
        await page.click (at ('spksolo', 4));
        assert.deepEqual ([await pressed ('spksolo', 4), await off()], ['true', ['L', 'R', 'C', 'Rs']], look);
        assert.match (await page.textContent ('.spkd .cft .ct'), /^Only the reverb in Ls plays, without the dry sound/, look);
        await page.click (at ('spksolo', 5));
        assert.match (await page.textContent ('.spkd .cft .ct'), /^Only the reverb in 2 speakers plays/, look);
        await page.click (at ('spksolo', 4));
        assert.deepEqual (await solos(), [[4], [4, 5], [5]], look);
        assert.equal ((await sentWith ('ui', 'speakers')).length, saves, look);

        // It ends as the window closes, and stays off when it opens again.
        await page.keyboard.press ('Escape');
        await drawn();
        assert.equal (await page.locator ('.spkd').count(), 0, look);
        assert.deepEqual ((await solos()).at (-1), [], look);
        await windowed (true);
        assert.equal (await pressed ('spksolo', 5), 'false', look);

        // Another layout ends it too: the same places are other speakers.
        await page.click (at ('spksolo', 1));
        await fromPlugin ('state', { ui: { layout: '2.0', outputs: outputs (['L', 'R']) } });
        await drawn();
        assert.deepEqual ([(await solos()).at (-1), await pressed ('spksolo', 1)], [[], 'false'], look);

        // Reset all takes the mutes and the solo with the levels.
        await page.click (at ('spkmute', 0));
        await page.click (at ('spksolo', 1));
        await page.click ('.spkd [data-act="spkreset"]');
        assert.equal (await kept(), '', look);
        assert.deepEqual ([(await solos()).at (-1), await pressed ('spkmute', 0), await pressed ('spksolo', 1)], [[], 'false', 'false'], look);

        // A session saved with a mute shows it.
        await fromPlugin ('state', { ui: { speakers: '0 0;-60 0 2.5' } });
        await drawn();
        assert.deepEqual ([await pressed ('spkmute', 1), await page.inputValue ('.spkd [data-fid="spl-1"]')], ['true', '+2.5 dB'], look);
        assert.deepEqual (errors, [], look);
    }
});

test ('A space this version doesn\'t have stays the session\'s space', async () =>
{
    // A session saved by a newer Drenched may name a space this one lacks. The plugin plays
    // the first modelled space meanwhile, and the session must keep naming the newer one,
    // or saving it here would lose it. So the page never sends another space in its place.
    await page.goto ('about:blank');
    await open ('anodised');
    const playing = await page.evaluate (() => SPACES[st.sp].id);
    await page.evaluate (() => { window.__sent = []; });
    await fromPlugin ('state', { ui: { spaceId: 'from-a-newer-version' } });
    await fromPlugin ('state', { ui: { locks: 'mix' } });
    await drawn();
    assert.equal (await page.getAttribute ('[data-act="lock"][data-k="mix"]', 'aria-pressed'), 'true', 'the page did not take the messages');

    // A change the page must send goes out without a space in it...
    await page.click ('[data-act="lock"][data-k="mix"]');
    assert.deepEqual (await sentWith ('ui', 'locks'), [{ locks: '' }]);
    await page.click ('[data-act="adv"]');
    await drawn();
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n, p]) => n === 'ui' && p && 'spaceId' in p)), []);
    assert.equal (await page.evaluate (() => SPACES[st.sp].id), playing, 'the page shows another space');

    // ...and choosing a space sends it, so the check above would have seen one sent.
    await page.click ('[data-act="adv"]');
    await page.click ('[data-act="browse"]');
    const pick = (await visible ('[data-act="pick"][aria-current="false"]'))[0];
    assert.ok (pick, 'a space to choose');
    const chosen = await pick.evaluate (e => SPACES[+e.getAttribute ('data-v')].id);
    await pick.click();
    assert.deepEqual ((await sentWith ('ui', 'spaceId')).map (p => p.spaceId), [chosen]);
    assert.deepEqual (errors, []);
});

test ('Only the interface\'s own scripts run: markup that gets into the page runs nothing', async (t) =>
{
    // JUCE gives the page the native bridge (clipboard, dropped files, parameters, the licence),
    // so a name or note that ever escaped esc() must not be able to call it. The page's
    // Content-Security-Policy refuses inline handlers and scripts, javascript: links, scripts
    // from anywhere else, frames, forms and requests. Asked of a page that has an address of its own,
    // as in the plugin: "only my own scripts" means less to WebKit in one opened from a file.
    const served = await servedPage(), wrong = [];
    t.after (() => served.close());
    served.on ('pageerror', e => wrong.push (String (e)));
    served.on ('console', m => { if (m.type() === 'error') wrong.push (m.text()); });
    await served.goto ('https://juce.backend/index.html#anodised');
    await drawn (served);
    const refused = await served.evaluate (async () =>
    {
        const seen = [];
        document.addEventListener ('securitypolicyviolation', e => seen.push (e.violatedDirective));
        window.__ran = 0;
        const box = document.createElement ('div');
        box.innerHTML = '<img src="data:," onerror="window.__ran++">'
                      + '<svg><animate onbegin="window.__ran++" attributeName="x" dur="1s"/></svg>'
                      + '<a id="xss-link" href="javascript:window.__ran++">x</a>';
        document.body.appendChild (box);
        const script = document.createElement ('script');
        script.textContent = 'window.__ran++';
        document.body.appendChild (script);
        const remote = document.createElement ('script');
        remote.src = 'https://example.com/x.js';
        document.body.appendChild (remote);
        document.getElementById ('xss-link').click();
        try { await fetch ('https://example.com/'); } catch (e) {}
        await new Promise (r => setTimeout (r, 300));
        box.remove(); script.remove(); remote.remove();
        return { ran: window.__ran, seen };
    });

    assert.equal (refused.ran, 0);
    for (const directive of ['script-src', 'connect-src'])
        assert.ok (refused.seen.some (d => d.startsWith (directive)), directive + ' refused: ' + refused.seen.join (', '));

    // The page itself still works: its own scripts still answer a click.
    const before = await served.evaluate (() => st.adv);
    await served.click ('[data-act="adv"]');
    await served.waitForFunction (was => st.adv !== was, before);
    assert.deepEqual (wrong.filter (e => ! /Content[- ]Security[- ]Policy/.test (e)), []);
});

test ('A note too long for its strip can be read whole from the keyboard or by touch, in every look', async () =>
{
    // The strip under the controls holds one line (two in Strata). Notes carry errors and what
    // to do next, so when one is cut short, More opens all of it; Less or Escape closes it.
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const long = 'Shortened to 10.9 s, the longest this 32-bit version holds in memory at this rate. The 64-bit version plays it in full. Choose a shorter recording to hear all of it.';

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);

        if (! await page.$ ('.hint'))
            continue; // Catalogue sets its notes as wrapping text on the plate

        await page.evaluate (() => { st.note = 'Saved.'; window.schedule(); });
        await drawn();
        assert.equal (await page.isVisible ('.hint-more'), false, look + ': More beside a note that fits');

        await page.evaluate ((t) => { st.note = t; window.schedule(); }, long);
        await drawn();
        assert.equal (await page.isVisible ('.hint-more'), true, look + ': no More beside a cut note');

        await page.focus ('.hint-more');
        await page.keyboard.press ('Enter');
        await drawn();
        const opened = await page.evaluate (() =>
        {
            const h = document.querySelector ('.hint'), m = document.querySelector ('.hint-more');
            return { open: h.classList.contains ('open'), whole: h.scrollWidth <= h.clientWidth + 1 && h.scrollHeight <= h.clientHeight + 1,
                     expanded: m.getAttribute ('aria-expanded'), focused: document.activeElement === m };
        });
        assert.deepEqual (opened, { open: true, whole: true, expanded: 'true', focused: true }, look);

        await page.keyboard.press ('Escape');
        await drawn();
        assert.equal (await page.evaluate (() => document.querySelector ('.hint').classList.contains ('open')), false, look + ': Escape left it open');

        // A new note starts closed.
        await page.click ('.hint-more');
        await page.evaluate ((t) => { st.note = t + ' Again.'; window.schedule(); }, long);
        await drawn();
        assert.equal (await page.evaluate (() => document.querySelector ('.hint').classList.contains ('open')), false, look + ': a new note opened by itself');
    }

    assert.deepEqual (errors, []);
});

test ('Every button\'s name starts from the words it shows, so speaking them reaches it, in every look', async () =>
{
    // Voice control finds a button by the words on it, so a button's accessible name has to
    // hold its visible text (WCAG 2.5.3). Thumbnails drawn inert and text hidden from
    // assistive technology are left out, as a screen reader leaves them out.
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const bad = new Set();

    for (const look of looks)
    {
        for (const where of ['plan', 'section', 'stage', 'browse', 'skins', 'adv'])
        {
            await page.goto ('about:blank');
            await open (look);
            await page.evaluate ((w) =>
            {
                if (w === 'stage')
                    st.mode = 'stage';
                else if (w === 'plan' || w === 'section')
                    st.view = w;
                else
                    st[w] = true;
                window.schedule();
            }, where);
            await drawn();

            const found = await page.evaluate (() =>
            {
                const words = t => t.toLowerCase().replace (/[^a-z0-9]+/g, ' ').trim();
                const out = [];

                document.querySelectorAll ('button[aria-label], a[aria-label], [role="button"][aria-label], [role="radio"][aria-label], [role="checkbox"][aria-label], [role="switch"][aria-label], [role="tab"][aria-label], [role="option"][aria-label]').forEach (el =>
                {
                    if (el.closest ('[inert], [aria-hidden="true"]'))
                        return;

                    const parts = [];
                    const walk = document.createTreeWalker (el, NodeFilter.SHOW_TEXT);

                    for (let n; (n = walk.nextNode());)
                        if (! n.parentElement.closest ('[inert], [aria-hidden="true"], .vh'))
                            parts.push (n.nodeValue);

                    const shown = words (parts.join (' '));

                    if (shown && ! words (el.getAttribute ('aria-label')).includes (shown))
                        out.push ('"' + parts.join (' ').replace (/\s+/g, ' ').trim() + '" named "' + el.getAttribute ('aria-label') + '"');
                });

                return out;
            });

            found.forEach (f => bad.add (look + ' ' + where + ': ' + f));
        }
    }

    assert.deepEqual ([...bad], []);
    assert.deepEqual (errors, []);
});

test ('The listener and source handles on the room drawing say every way they move', async () =>
{
    for (const view of ['plan', 'section'])
    {
        await page.goto ('about:blank');
        await open ('section');
        await page.evaluate ((v) => { st.view = v; window.schedule(); }, view);
        await drawn();

        const lis = '[data-drag="lis"]';
        const text = () => page.getAttribute (lis, 'aria-valuetext');
        const before = await text();
        assert.match (before, /metres from the front, (centre|\d+% (left|right))$/, view);
        assert.ok (await page.getAttribute (lis, 'aria-valuenow') !== null, view + ': no aria-valuenow');

        // Across the room changes what is said, as distance does.
        await page.focus (lis);
        await page.keyboard.press ('ArrowRight');
        await drawn();
        assert.notEqual (await text(), before, view + ': moving across says nothing new');

        await page.keyboard.press ('End');
        await drawn();
        assert.equal (await page.evaluate (() => st.dist), 100, view);
        await page.keyboard.press ('Home');
        await drawn();
        assert.equal (await page.evaluate (() => st.dist), 0, view);
    }

    // The source only moves across, between the walls; it is drawn on the plan.
    await page.evaluate (() => { st.view = 'plan'; window.schedule(); });
    await drawn();
    const src = '[data-drag="src"]';
    await page.focus (src);
    await page.keyboard.press ('End');
    await drawn();
    assert.equal (await page.getAttribute (src, 'aria-valuenow'), '94');
    await page.keyboard.press ('Home');
    await drawn();
    assert.equal (await page.getAttribute (src, 'aria-valuenow'), '6');
    assert.equal (await page.getAttribute (src, 'aria-valuetext'), '88% left');
    assert.deepEqual (errors, []);
});

/** The words on the page as it is drawn now that are too faint: WCAG 1.4.3 asks for 4.5:1, or 3:1
    when they are large. Each text's own colour is measured against the page drawn with every text
    made transparent, so a photo, a graph line or a panel behind it counts. One pixel in ten may be
    lower (antialiased edges, a single bright highlight); a halo drawn round SVG text (paint-order
    stroke) is what that text sits on. Text inside value fields is not measured. within: only the
    words in there. */
async function faintWords (within = 'body')
{
    // A colour on its way to another one says nothing: whatever is fading comes to its end first.
    await drawn();
    await page.evaluate (() => Promise.all (document.getAnimations().filter (a => a.playState === 'running' && a.effect.getComputedTiming().endTime !== Infinity).map (a => a.finished.catch (() => {}))));
    const texts = await page.evaluate ((part) =>
    {
        const rgb = s => { const m = /rgba?\(([^)]+)\)/.exec (s); return m ? m[1].split (',').map (Number) : null; };
        const out = [], seen = new Set();
        const walk = document.createTreeWalker (document.body, NodeFilter.SHOW_TEXT);

        for (let n; (n = walk.nextNode());)
        {
            const el = n.parentElement;

            if (! n.nodeValue.trim() || seen.has (el) || ! el.closest (part) || el.closest ('[inert], [aria-hidden="true"], .vh, #say, #say-err'))
                continue;

            seen.add (el);
            const cs = getComputedStyle (el), svg = el instanceof SVGElement, col = rgb (svg ? cs.fill : cs.color);
            let alpha = col ? (col[3] ?? 1) : 0;

            for (let e = el; e && e !== document.body; e = e.parentElement)
                alpha *= +getComputedStyle (e).opacity;

            const range = document.createRange();
            range.selectNodeContents (el);
            const r = range.getBoundingClientRect();

            if (! col || alpha === 0 || cs.visibility === 'hidden' || r.width < 2 || r.height < 2 || r.right < 0 || r.bottom < 0 || r.left > innerWidth || r.top > innerHeight)
                continue;

            const size = parseFloat (cs.fontSize), weight = +cs.fontWeight || 400;
            out.push ({ text: n.nodeValue.trim().slice (0, 30), col: col.slice (0, 3), alpha,
                        x: r.left, y: r.top, w: r.width, h: r.height,
                        need: size >= 24 || (size >= 18.66 && weight >= 700) ? 3 : 4.5,
                        halo: svg && parseFloat (cs.strokeWidth) >= 2 && cs.paintOrder.startsWith ('stroke') ? rgb (cs.stroke) : null });
        }

        return out;
    }, within);

    assert.ok (texts.length > 0, 'no words in ' + within);

    const hide = await page.addStyleTag ({ content: '*{transition:none!important;color:transparent!important;-webkit-text-fill-color:transparent!important;text-shadow:none!important;caret-color:transparent!important}text,tspan{fill:transparent!important;stroke:transparent!important}' });
    await drawn();
    const shot = (await page.screenshot()).toString ('base64');
    await hide.evaluate (n => n.remove());

    return await page.evaluate (async ([png, list]) =>
    {
        const bitmap = await createImageBitmap (new Blob ([Uint8Array.from (atob (png), c => c.charCodeAt (0))], { type: 'image/png' }));
        const ctx = new OffscreenCanvas (bitmap.width, bitmap.height).getContext ('2d');
        ctx.drawImage (bitmap, 0, 0);
        const px = ctx.getImageData (0, 0, bitmap.width, bitmap.height).data;
        const linear = v => (v /= 255) <= 0.03928 ? v / 12.92 : Math.pow ((v + 0.055) / 1.055, 2.4), whole = Float64Array.from ({ length: 256 }, (_, v) => linear (v));
        const light = (r, g, b) => 0.2126 * r + 0.7152 * g + 0.0722 * b;
        const out = [];

        for (const t of list)
        {
            // Worked out once for the text, unless what is behind it shows through; there are millions of pixels.
            const ratios = [], [tr, tg, tb] = t.col, solid = t.alpha === 1 ? light (linear (tr), linear (tg), linear (tb)) : null;
            const through = (v, back) => linear (v * t.alpha + back * (1 - t.alpha));

            for (let y = Math.max (0, Math.floor (t.y)); y <= Math.min (bitmap.height - 1, Math.ceil (t.y + t.h)); ++y)
                for (let x = Math.max (0, Math.floor (t.x)); x <= Math.min (bitmap.width - 1, Math.ceil (t.x + t.w)); ++x)
                {
                    const i = (y * bitmap.width + x) * 4, r = t.halo ? t.halo[0] : px[i], g = t.halo ? t.halo[1] : px[i + 1], b = t.halo ? t.halo[2] : px[i + 2];
                    const behind = light (whole[r], whole[g], whole[b]), text = solid ?? light (through (tr, r), through (tg, g), through (tb, b));
                    ratios.push ((Math.max (text, behind) + 0.05) / (Math.min (text, behind) + 0.05));
                }

            const r = Float64Array.from (ratios).sort()[Math.floor (ratios.length / 10)];

            if (r < t.need)
                out.push ('"' + t.text + '" ' + r.toFixed (2) + ':1');
        }

        return out;
    }, [shot, texts]);
}

test ('Text reads at 4.5:1 or more against what is behind it (3:1 when large), in every look, Studio and Stage', async () =>
{
    // Over the opening space's picture, then over a plain one as light as any picture is let be
    // (library/README.md), which stands for all the others; and in the list of a room's recordings.
    const low = [];

    // Away from the controls: a help tag would open under a mouse an earlier test left on one, over the words.
    await page.mouse.move (0, 0);

    for (const look of everyLook)
    {
        for (const mode of ['studio', 'stage'])
        {
            const read = async (how, changes, within) =>
            {
                await page.evaluate ((c) => { Object.assign (st, c); window.schedule(); }, changes);
                await page.waitForTimeout (200);
                (await faintWords (within)).forEach (f => low.push (look + ' ' + mode + how + ': ' + f));
            };

            await page.goto ('about:blank');
            await open (look);
            await read ('', { mode });
            await page.addStyleTag ({ content: lightestPicture });
            await read (', lightest picture', {});
            await read (', list of recordings', { posOpen: true }, '.pc-menu');
        }
    }

    assert.deepEqual (low, []);
    assert.deepEqual (errors, []);
});

test ('Material, whose colours follow the kind of space, keeps its text readable with each kind', async () =>
{
    await page.mouse.move (0, 0); // as above
    await lookOver ('material');
    await page.addStyleTag ({ content: lightestPicture });

    const kinds = await page.evaluate (() => Object.keys (MAT)), low = [];
    let lists = 0;

    for (const kind of kinds)
    {
        for (const [changes, within] of [[{ mode: 'studio' }], [{ mode: 'stage' }], [{ mode: 'studio', posOpen: true }, '.pc-menu']])
        {
            // One of a room's several recordings, where the kind has such a room
            const shown = await page.evaluate (async ([k, c]) =>
            {
                const of = SPACES.map ((s, i) => i).filter (i => SPACES[i].kind === k && SPACES[i].recorded), several = of.find (i => roomSpaces (SPACES[i]).length > 1);
                await window.__show (k === 'user' ? 'My hall.wav' : several ?? of[0], c);
                return { kind: spOf (st).kind, list: !! document.querySelector ('.pc-menu') };
            }, [kind, changes]);

            assert.equal (shown.kind, kind);

            if (within && ! shown.list)
                continue;

            lists += shown.list;
            await page.waitForTimeout (450);
            (await faintWords (within)).forEach (f => low.push (kind + ' ' + JSON.stringify (changes) + ': ' + f));
        }
    }

    assert.ok (kinds.length >= 7 && lists >= 4, kinds.length + ' kinds, ' + lists + ' lists');
    assert.deepEqual (low, []);
    assert.deepEqual (errors, []);
});

test ("Section's note beside the curve is clear of it and inside the drawing, for every space and band", async () =>
{
    await lookOver ('section');

    const wrong = await page.evaluate (() =>
    {
        const out = [];

        for (let i = 0; i < SPACES.length; ++i)
        {
            if (! SPACES[i].bands || SPACES[i].kind === 'user')
                continue;

            for (let band = 0; band < 8; ++band)
            {
                for (const link of [true, false])
                {
                    Object.assign (st, { mode: 'studio', sp: i, bands: SPACES[i].bands.slice(), rbands: SPACES[i].bands.map (v => v * 1.2), lastBand: band, link });
                    rigEnv.render();

                    const note = document.querySelector ('.dimt'), svg = note.ownerSVGElement, curve = svg.querySelector ('.dg-cur');
                    const n = note.getBoundingClientRect(), all = svg.getBoundingClientRect(), long = curve.getTotalLength(), to = curve.getScreenCTM();
                    let crossed = false;

                    for (let k = 0; k <= 300; ++k)
                    {
                        const p = curve.getPointAtLength (long * k / 300).matrixTransform (to);
                        crossed = crossed || (p.x > n.left && p.x < n.right && p.y > n.top + 2 && p.y < n.bottom - 2);
                    }

                    if (crossed || n.left < all.left || n.right > all.right + 0.5 || n.top < all.top || n.bottom > all.bottom)
                        out.push (SPACES[i].id + ', band ' + band + (link ? '' : ', one side') + (crossed ? ': crossed' : ': cut off'));
                }
            }
        }

        return out;
    });

    assert.deepEqual (wrong, []);
    assert.deepEqual (errors, []);
});

test ('No control sits inside another, so a screen reader reaches each one, in every look', async () =>
{
    // A slider's or a button's children are presentational: a value field or a lock inside one
    // can be hidden from assistive technology (WCAG 4.1.2).
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const nested = new Set();

    for (const look of looks)
    {
        for (const where of ['studio', 'stage', 'adv', 'eq', 'capture'])
        {
            await page.goto ('about:blank');
            await open (look);
            await page.evaluate ((w) =>
            {
                if (w === 'stage')
                    st.mode = 'stage';
                else if (w !== 'studio')
                    st[w] = true;
                window.schedule();
            }, where);
            await drawn();

            const found = await page.evaluate (() =>
            {
                const control = 'button, input, select, textarea, a[href], [tabindex], [role="slider"], [role="button"], [role="checkbox"], [role="switch"], [role="radio"]';
                const out = [];

                document.querySelectorAll ('[role="slider"], button, [role="button"]').forEach (el =>
                {
                    if (el.closest ('[inert]'))
                        return;

                    for (const inner of el.querySelectorAll (control))
                        if (! inner.closest ('[inert]'))
                            out.push ((el.getAttribute ('data-fid') || el.className) + ' holds ' + (inner.getAttribute ('data-fid') || inner.tagName));
                });

                return out;
            });

            found.forEach (f => nested.add (look + ' ' + where + ': ' + f));
        }
    }

    assert.deepEqual ([...nested], []);
    assert.deepEqual (errors, []);
});

test ('Escape in a value field puts back the value it had, and nothing is sent', async () =>
{
    await open ('anodised');
    await page.click ('[data-act="adv"]');
    const field = (await visible ('input[data-fid="ro-decay"]'))[0];
    const before = await shown ('ro-decay');
    await page.evaluate (() => { window.__sent = []; });
    await field.fill ('12');
    await page.keyboard.press ('Escape');
    assert.deepEqual (await page.evaluate (() => [document.activeElement.getAttribute ('data-fid'), document.activeElement.value]), ['ro-decay', before]);

    // Leaving the field afterwards changes nothing either.
    await page.keyboard.press ('Tab');
    await drawn();
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (m => m[0] === 'params')), []);
    assert.equal (await shown ('ro-decay'), before);
    assert.deepEqual (errors, []);
});

test ('The space list is one Tab stop: the arrow keys move through the spaces', async () =>
{
    await open ('anodised');
    await page.click ('[data-act="browse"]');
    await drawn();
    const stops = await page.evaluate (() => [...document.querySelectorAll ('.brw .brw-pick')].filter (b => b.tabIndex >= 0).length);
    assert.equal (stops, 0);
    assert.ok (await page.evaluate (() => document.querySelectorAll ('.brw .brw-pick').length) > 10);
    assert.deepEqual (errors, []);
});

test ('Catalogue\'s details list holds only terms and their descriptions', async () =>
{
    await open ('catalogue');
    const bad = await page.evaluate (() => [...document.querySelectorAll ('dl')].flatMap (dl => [...dl.children].filter (c => ! /^(DT|DD|DIV)$/.test (c.tagName) || c.hasAttribute ('role')).map (c => c.outerHTML.slice (0, 60))));
    assert.deepEqual (bad, []);
    assert.deepEqual (errors, []);
});

/** Runs in the page. What a person would call broken on the main screen as it stands, a line for
    each: words cut off, lying over other words or hidden behind something; a button out of sight,
    out of reach or with words hanging out of it; a part that has to be scrolled. */
function brokenOnScreen (part = '#live .screen')
{
    const screen = document.querySelector (part), box = screen.getBoundingClientRect(), out = new Set();
    const css = e => getComputedStyle (e), px = v => parseFloat (v) || 0;
    const name = e => e.tagName.toLowerCase() + '.' + (e.getAttribute ('class') || '').trim().replace (/\s+/g, '.') + (e.dataset?.act ? '[' + e.dataset.act + ']' : '');
    const upTo = function* (e) { for (; e && e !== screen; e = e.parentElement) yield e; };
    const isShown = e => css (e).visibility !== 'hidden' && ! e.closest ('.vh, [inert]') && [...upTo (e)].every (q => css (q).display !== 'none' && +css (q).opacity > 0);
    const meet = (a, b) => Math.min (a.r, b.r) - Math.max (a.l, b.l) > 1 && Math.min (a.b, b.b) - Math.max (a.t, b.t) > 1;

    // Whether an element paints over what lies behind it
    const isSolid = e =>
    {
        const c = (css (e).backgroundColor.match (/[\d.]+/g) || []).map (Number);
        return ! (e instanceof SVGElement) && (css (e).backgroundImage !== 'none' || (c.length > 3 ? c[3] > 0.5 : c.length === 3));
    };

    // What the elements around e leave to be seen of it
    const windowOf = e =>
    {
        const w = { l: box.left, t: box.top, r: box.right, b: box.bottom };

        for (const q of upTo (e))
        {
            if (css (q).overflowX === 'visible' && css (q).overflowY === 'visible')
                continue;

            const r = q.getBoundingClientRect();
            Object.assign (w, { l: Math.max (w.l, r.left + q.clientLeft), t: Math.max (w.t, r.top + q.clientTop), r: Math.min (w.r, r.right), b: Math.min (w.b, r.bottom) });
        }

        return w;
    };

    // Every line of words, by its letters and not by the whole height of the font
    const lines = [], walk = document.createTreeWalker (screen, NodeFilter.SHOW_TEXT);

    while (walk.nextNode())
    {
        const text = walk.currentNode.textContent.trim().slice (0, 30), e = walk.currentNode.parentElement;

        if (! text || ! isShown (e))
            continue;

        const range = document.createRange(), half = px (css (e).fontSize) * 0.36, w = windowOf (e);
        const endsInDots = [...upTo (e)].some (q => css (q).textOverflow === 'ellipsis' || ! ['none', ''].includes (css (q).webkitLineClamp));
        range.selectNodeContents (walk.currentNode);

        for (const r of range.getClientRects())
        {
            const middle = (r.top + r.bottom) / 2, all = { l: r.left, r: r.right, t: middle - half, b: middle + half };
            const seen = { l: Math.max (all.l, w.l), r: Math.min (all.r, w.r), t: Math.max (all.t, w.t), b: Math.min (all.b, w.b) };

            if (! endsInDots && Math.max (seen.l - all.l, all.r - seen.r, seen.t - all.t, all.b - seen.b) > 1)
                out.add ('cut off: "' + text + '" in ' + name (e));

            if (seen.r - seen.l > 1 && seen.b - seen.t > 1)
                lines.push ({ ...seen, e, text });
        }
    }

    lines.forEach ((a, i) => lines.slice (i + 1).filter (b => a.e !== b.e && meet (a, b)).forEach (b => out.add ('words over words: "' + a.text + '" and "' + b.text + '"')));

    for (const x of lines)
        for (const at of [x.l + 1.5, (x.l + x.r) / 2, x.r - 1.5])
        {
            const over = [];

            for (let q = document.elementFromPoint (at, (x.t + x.b) / 2); q && ! q.contains (x.e) && ! x.e.contains (q); q = q.parentElement)
                over.push (q);

            if (over.some (isSolid))
                out.add ('hidden: "' + x.text + '" behind ' + name (over.find (isSolid)));
        }

    for (const e of screen.querySelectorAll ('button, input'))
    {
        const r = e.getBoundingClientRect(), w = windowOf (e);

        if (! isShown (e) || r.width < 1 || r.height < 1)
            continue;

        const seen = { l: Math.max (r.left, w.l), r: Math.min (r.right, w.r), t: Math.max (r.top, w.t), b: Math.min (r.bottom, w.b) };

        if (seen.r - seen.l < 2 || seen.b - seen.t < 2)
        {
            out.add ('out of sight: ' + name (e));
            continue;
        }

        // A number lies under the area that is dragged to turn it, by design
        const hit = document.elementFromPoint ((seen.l + seen.r) / 2, (seen.t + seen.b) / 2);

        if (hit && ! e.contains (hit) && ! hit.contains (e) && ! (hit.closest ('[data-knob]') && e.closest ('[data-knob]')))
            out.add ('out of reach: ' + name (e) + ' under ' + name (hit));

        if (e.tagName !== 'BUTTON')
            continue;

        for (const x of lines)
        {
            if (e.contains (x.e) && css (e).display !== 'inline' && (x.l < r.left - 1 || x.r > r.right + 1 || x.t < r.top - 1 || x.b > r.bottom + 1))
                out.add ('words outside their button: "' + x.text + '" of ' + name (e));

            if (! e.contains (x.e) && ! x.e.contains (e) && (isSolid (e) || px (css (e).borderTopWidth)) && meet (x, seen))
                out.add ('words on a button: "' + x.text + '" on ' + name (e));
        }
    }

    for (const e of screen.querySelectorAll (':not(svg, svg *)'))
        if (isShown (e) && ((/auto|scroll/.test (css (e).overflowY) && e.scrollHeight > e.clientHeight + 1) || (/auto|scroll/.test (css (e).overflowX) && e.scrollWidth > e.clientWidth + 1)))
            out.add ('has to be scrolled: ' + name (e));

    return [...out];
}

/** Puts the real library, with the spaces published since downloaded, in the open look, and window.__show,
    which sets the page's state afresh with some values changed, draws it, and says what is broken on it. */
async function lookOver (look)
{
    const library = ['library.json', 'newer.json'].flatMap (name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8')));

    await page.goto ('about:blank');
    await open (look);
    await page.evaluate ('window.__broken = ' + brokenOnScreen);
    await page.evaluate (async lib =>
    {
        setLibrary (lib);

        const fresh = structuredClone (st), frames = () => new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r)));

        window.__show = async (space, changes) =>
        {
            for (const key of Object.keys (st))
                delete st[key];

            Object.assign (st, structuredClone (fresh));

            if (typeof space === 'string')
                window.__fromPlugin ('state', { ui: { spaceId: 'user', ir: { name: space, missing: false, bands: [2, 2, 2, 2, 2, 2, 1, 1], ch: 12 } } });
            else
                Object.assign (st, { sp: space, bands: SPACES[space].bands.slice(), rbands: SPACES[space].bands.slice() });

            Object.assign (st, changes);

            // A look's fonts load when it first uses them, and words are only as wide as their font
            do
            {
                await document.fonts.ready;
                window.schedule();
                await frames();
            }
            while (document.fonts.status !== 'loaded');

            return window.__broken();
        };
    }, library);
}

/** Every picture as light as one may be, all over: nothing in them is lighter than 0.65. */
const lightestPicture = '.phi{background:rgb(166,166,166)!important}';

const everyLook = ['anodised', 'section', 'catalogue', 'field', 'vitrine', 'signal', 'aperture', 'contact', 'strata', 'rotunda', 'material', 'folio'];

test ('No look cuts off, covers or mixes up its words, whatever the space is called and wherever the controls stand', async () =>
{
    for (const look of everyLook)
    {
        await lookOver (look);

        const broken = await page.evaluate (async () =>
        {
            const out = [], most = f => SPACES.reduce ((best, s, i) => f (s) > f (SPACES[best]) ? i : best, 0), size = s => s.W * s.D * s.H;
            const longest = most (s => s.name.length), ownName = 'St Bartholomew the Great, choir stalls to the crossing, take 12';

            const check = async (space, changes, how) =>
            {
                for (const mode of ['studio', 'stage'])
                    for (const fault of await window.__show (space, { ...changes, mode }))
                        out.push ((typeof space === 'string' ? space : SPACES[space].name) + ', ' + how + ', ' + mode + ': ' + fault);
            };

            // The names and places that take the most room, the rooms whose drawings differ the most,
            // and files' names: with spaces, without any, and longer than is ever shown
            for (const space of new Set ([longest, most (s => s.place.length), most (size), most (s => -size (s)), most (s => -s.D), most (s => roomSpaces (s).length),
                                          most (s => roomSpaces (s).length > 1 ? s.name.length : 0),
                                          most (s => aroundOf (s) ? s.name.length : 0),
                                          ownName, 'StBartholomewTheGreat_ChoirStallsToTheCrossing_48k_24bit_take12', 'ST_BARTHOLOMEW_THE_GREAT_CHOIR_STALLS_TO_THE_CROSSING_48K_24BIT_L+R', 'x'.repeat (200)]))
                await check (space, {}, 'as it opens');

            const all = v => ({ bands: Array (8).fill (v), rbands: Array (8).fill (v) });
            const states =
            {
                'left and right apart': { link: false, side: 'L', rbands: [3, 3, 3, 3, 3, 3, 2, 1] },
                'wet EQ': { graph: 'eq' },
                'wet EQ with its cuts close in': { graph: 'eq', locut: 22, hicut: 1000 },
                'everything at its most': { ...all (20), pre: 250, size: 150, bright: -12, el: 100, dist: 100, mix: 100 },
                'everything at its least': { ...all (0.1), pre: 0, size: 50, bright: 12, el: 0, dist: 0, mix: 0 },
                'pre-delay in notes': { preSync: 1, preNote: 12, bpm: 133.33 },
                'the drawing from the side': { view: 'section' },
                'every switch on': { bypass: true, freeze: true, wetOnly: true, licence: { state: 'ended' }, undo: 'Undo', redo: 'Redo', load: { mean: 88, worst: 160, overruns: 12, valid: true }, loadOver: 128,
                                     inL: -0.1, inR: -10.5, outL: -23.4, outR: -0.2, clip: { in: 1, out: 1 }, locks: { mix: 1, decay: 1, pre: 1, size: 1, bright: 1, el: 1, dist: 1 } },
                'the test sound playing': { listen: 'playing', listenOn: true },
                'a long note': { note: 'This recording is made for one ear and the other sits a metre away, so it is played as the left and the right of a pair, and the words that say why go on for a good while past the end of the strip.' },
            };

            for (const [how, changes] of Object.entries (states))
                for (const space of [longest, ownName])
                    await check (space, changes, how);

            return out;
        });

        assert.deepEqual (broken, [], look);
        assert.deepEqual (errors, [], look);
    }
});

test ('The controls\' numbers stand in even rows with their labels, and Stage\'s on one line, in every look', async () =>
{
    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => document.fonts.ready);
        await drawn();

        // Where each number stands, and how far below it its label is, by their middles
        const place = await page.evaluate (() => ['decay', 'pre', 'size', 'bright', 'el', 'dist'].map (k =>
        {
            const middle = e => { const r = e.getBoundingClientRect(); return (r.top + r.bottom) / 2; };
            const number = [...document.querySelectorAll ('.screen [data-type="' + k + '"]')].filter (e => e.getBoundingClientRect().width > 0).pop();

            for (let box = number.parentElement; ; box = box.parentElement)
                for (const walk = document.createTreeWalker (box, NodeFilter.SHOW_TEXT), words = document.createRange(); walk.nextNode();)
                    if (walk.currentNode.textContent.trim().toLowerCase() === P[k].l.toLowerCase())
                    {
                        words.selectNodeContents (walk.currentNode);
                        return { at: middle (number), below: middle (words) - middle (number) };
                    }
        }));

        // Pre-delay has a note button beside it, which must not push it out of line with the others
        const [decay, pre] = place;
        assert.ok (Math.abs (pre.below - decay.below) <= 1, look + ': Pre-delay\'s label is ' + pre.below + ' px below its number, and Decay\'s ' + decay.below);

        // Signal has some of them beside the room and the others under it
        const rows = place.map (p => p.at).sort ((a, b) => a - b).filter ((at, i, all) => ! i || at - all[i - 1] > 1), steps = rows.slice (1).map ((at, i) => at - rows[i]);
        assert.ok (look === 'signal' || Math.max (...steps) - Math.min (...steps) <= 1 || ! steps.length, look + ': the rows of numbers stand at ' + rows.join (', '));

        // Stage's five numbers: some can be typed, some only read, one has the note button
        await page.click ('[data-act="mode"][data-v="stage"]');
        await drawn();
        const tiles = await page.evaluate (() => [...document.querySelectorAll ('.stg-nums .tile')].map (tile => [tile.querySelector ('.lbl'), tile.querySelector ('.ro, .big')].map (e => e.getBoundingClientRect()).map (r => (r.top + r.bottom) / 2)));
        assert.equal (tiles.length, 5);

        for (const [i, what] of ['labels', 'numbers'].entries())
            assert.ok (Math.max (...tiles.map (t => t[i])) - Math.min (...tiles.map (t => t[i])) <= 1, look + ': Stage\'s ' + what + ' stand at ' + tiles.map (t => t[i]).join (', '));
    }

    assert.deepEqual (errors, []);
});

test ('Stage\'s decay graph has its frequencies and seconds, and is a line, in every look', async () =>
{
    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="mode"][data-v="stage"]');
        await drawn();

        const graph = await page.evaluate (() =>
        {
            const curve = document.querySelector ('.stg .dg-cur');
            return { words: [...document.querySelectorAll ('.stg .dg text')].filter (e => e.getBoundingClientRect().width > 0).map (e => e.textContent.toLowerCase()), fill: curve ? getComputedStyle (curve).fill : 'none' };
        });

        for (const [i, need] of ['63', '125', '250', '500', '1k', '2k', '4k', '8k'].entries())
            assert.ok (graph.words.some (w => w === need || w === need + ' hz'), look + ' has no label for band ' + i + ': ' + graph.words.join (', '));

        assert.ok (graph.words.length >= 12, look + ' has no seconds: ' + graph.words.join (', '));
        assert.equal (graph.fill, 'none', look + ' fills the shape under its decay line');
    }

    assert.deepEqual (errors, []);
});

/** What a redraw changes on the page when nothing has changed. A meter's words, for a screen reader, are brought up to date only then. */
const touchedByRedraw = () => page.evaluate (() =>
{
    const seen = new MutationObserver (() => {});
    seen.observe (document.getElementById ('live'), { subtree: true, childList: true, characterData: true, attributes: true });
    rigEnv.render();
    return [...new Set (seen.takeRecords().filter (m => ! (m.attributeName === 'aria-label' && m.target.matches ('.mm')))
        .map (m => m.type + ' ' + (m.attributeName || '') + ' of ' + m.target.nodeName.toLowerCase() + '.' + (m.target.getAttribute?.('class') || '')))];
});

test ('A redraw touches only what has changed, in every look and in the windows that are open while playing', async () =>
{
    // The window's scale was taken off and put back at every redraw, and each look's cards in Skins
    // with it. WebKit, which draws the interface on every Mac and on Linux, then laid out and painted
    // the whole window again: up to a quarter of a second for each step of a drag.
    const views = { Studio: {}, Stage: { mode: 'stage' }, 'All parameters': { adv: true }, 'the EQ on the graph': { graph: 'eq' }, EQ: { eq: true },
                    Waterfall: { wf: true }, Spaces: { browse: true }, Presets: { prs: true }, Mics: { mics: true }, Through: { thru: true }, Skins: { skins: true },
                    'a note too long for its strip': { note: '<b>A long note.</b>' + ' It goes on.'.repeat (40) }, 'a tip': { tour: 1, tourList: null } };
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));

    for (const look of everyLook)
    {
        await open (look);
        await page.mouse.move (0, 0);

        // A hall recorded from many places: in Stage the list of them opens upwards
        const hall = await page.evaluate (lib => { setLibrary (lib); return SPACES.findIndex (s => s.id === 'stpauls-ortf'); }, library);

        for (const [view, changes] of Object.entries ({ ...views, 'the list of recordings': { sp: hall, mode: 'stage', posOpen: true } }))
        {
            await page.evaluate (c => { window.__was = Object.fromEntries (Object.keys (c).map (k => [k, st[k]])); Object.assign (st, c); schedule(); }, changes);
            await drawn();
            await fromPlugin ('spectrum', { levels: Array (31).fill (-20) });
            await fromPlugin ('meters', { inL: -6, inR: -7, outL: -9, outR: -10, spk: [-9, -10] });
            await fromPlugin ('meters', { inL: -18, inR: -20, outL: -24, outR: -25, spk: [-24, -25] });

            assert.deepEqual (await touchedByRedraw(), [], look + ', ' + view);
            assert.equal (await page.$$eval ('.pc-menu', lists => lists.length), view === 'the list of recordings' ? 1 : 0, look + ', ' + view);
            const { bars, marks, more } = await page.evaluate (() =>
            {
                const live = document.getElementById ('live');
                return { bars: [...live.querySelectorAll ('[data-spec] rect')].map (r => +r.getAttribute ('height')), more: ! live.querySelector ('.hint-more').hidden,
                         marks: [...live.querySelectorAll ('[data-mp]')].map (m => m.getBoundingClientRect().height / m.parentNode.getBoundingClientRect().height) };
            });
            assert.equal (bars.length > 0, view.includes ('EQ'), look + ', ' + view + ': the live spectrum');
            assert.ok (bars.every (height => height > 0), look + ', ' + view + ': a redraw puts out the live spectrum');
            assert.ok (marks.length > 0 && marks.every (m => m > 0.95), look + ', ' + view + ': the held peaks are squashed to ' + marks);
            assert.equal (more, view.startsWith ('a note'), look + ', ' + view + ': More beside the note');

            await page.evaluate (() => { Object.assign (st, window.__was); schedule(); });
            await drawn();
        }
    }

    // The help tag, which every drag shows, stays where it is, and is never narrower for having been small at the window's edge
    const tag = () => page.evaluate (() => { const b = document.querySelector ('.tip').getBoundingClientRect(); return [b.left, b.top, b.width, b.height].map (v => Math.round (v)); });

    for (const look of ['rotunda', 'signal'])
    {
        await open (look);
        await page.evaluate (() => { st.helpTags = true; schedule(); });
        const knob = await page.evaluate (() =>
        {
            const right = [...document.querySelectorAll ('[data-knob][role="slider"]')].sort ((a, b) => b.getBoundingClientRect().right - a.getBoundingClientRect().right)[0], b = right.getBoundingClientRect();
            return { name: right.getAttribute ('data-knob'), x: b.left + 4, y: b.top + b.height / 2 };
        });
        await page.mouse.move (knob.x, knob.y);
        await page.waitForSelector ('.tip');
        assert.deepEqual (await touchedByRedraw(), [], look + ', the help tag of ' + knob.name);

        const whole = await tag();
        await page.evaluate (() => { st.tagVal = true; rigEnv.render(); });
        const small = await tag();
        await page.evaluate (() => { st.tagVal = false; rigEnv.render(); });
        assert.ok (small[2] < whole[2] && small[3] < whole[3], look + ': only the value while a control is turned');
        assert.deepEqual (await tag(), whole, look + ': the same tag afterwards');
    }

    assert.deepEqual (errors, []);
});

test ('Field\'s heat map is painted from the decay and follows it, on its card in Skins too', async () =>
{
    /** How much of the map in here is painted at all, and the colours of its lowest left and highest right squares. */
    const map = (where) => page.evaluate (w =>
    {
        const cv = document.querySelector (w + ' canvas[data-heat]'), at = cv.getContext ('2d').getImageData (0, 0, cv.width, cv.height).data;
        return { painted: at.filter ((v, i) => i % 4 === 3 && v > 0).length / (at.length / 4), low: [...at.slice ((cv.height - 1) * cv.width * 4).slice (0, 4)], high: [...at.slice (cv.width * 4 - 4, cv.width * 4)] };
    }, where);

    await open ('field');
    const before = await map ('.fi-heat');
    assert.ok (before.painted > 0.2 && before.painted < 0.9, 'painted: ' + before.painted);
    assert.ok (before.low[0] > 200 && before.low[1] > 150 && before.low[3] === 255, 'loud at the start of the bass: ' + before.low);
    assert.equal (before.high[3], 0, 'silent at the end of the treble');

    // It lies in the graph's frame, whatever size the window has
    const out = await page.evaluate (() =>
    {
        const [a, b] = ['canvas[data-heat]', '.frm'].map (s => document.querySelector ('.fi-heat ' + s).getBoundingClientRect());
        return Math.max (...['left', 'top', 'right', 'bottom'].map (side => Math.abs (a[side] - b[side])));
    });
    assert.ok (out <= 1, 'the map lies ' + out + ' px off its frame');

    // Shorter treble leaves more of it dark; the bass, and so the graph's scale, stays
    await fromPlugin ('state', { params: { decay2k: 0.2, decay4k: 0.2, decay8k: 0.2 } });
    await drawn();
    const after = await map ('.fi-heat');
    assert.ok (after.painted < before.painted - 0.05, before.painted + ' painted before, ' + after.painted + ' after');

    await page.evaluate (() => { st.skins = true; schedule(); });
    await drawn();
    assert.ok (Math.abs ((await map ('.skins')).painted - after.painted) < 0.05, 'the card in Skins shows the same decay');

    assert.deepEqual (errors, []);
});

test ('Recordings of one room each have a place or microphones of their own, and share one size where it is known', () =>
{
    const library = ['library.json', 'newer.json'].flatMap (name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8')));
    const rooms = Map.groupBy (library.filter (s => s.room), s => s.room);

    assert.ok (rooms.size > 0);

    for (const [room, spaces] of rooms)
    {
        const set = f => new Set (spaces.map (f));

        assert.ok (spaces.length > 1, room + ' has one recording, so there is nothing to choose from');
        assert.equal (set (s => s.position + ', ' + s.mics).size, spaces.length, room);
        assert.ok (spaces.every (s => s.position && s.mics), room);

        // The sound comes from the top of the plan, so a car heard from its side is turned: its width is its length.
        if (spaces.every (s => s.fixedSize))
            assert.equal (set (s => [Math.min (s.W, s.D), Math.max (s.W, s.D), s.H].join (' x ')).size, 1, room);
    }
});

test ('Section marks each place a room was captured from in its own colour, and lights the one in use', async () =>
{
    await open ('section');
    const marks = await page.evaluate (() =>
    {
        const probe = document.createElement ('i');
        probe.style.color = 'var(--ac)';
        document.querySelector ('.screen').append (probe);
        const accent = getComputedStyle (probe).color, look = g => getComputedStyle (g.querySelector ('.pl-st'));
        const out = [...document.querySelectorAll ('.pl-pos')].map (g => ({ inUse: g.getAttribute ('aria-pressed') === 'true', filled: look (g).fill === accent, edged: look (g).stroke === accent }));
        probe.remove();
        return out;
    });

    assert.deepEqual (new Set (marks.map (m => m.inUse)), new Set ([true, false]));

    for (const m of marks)
        assert.deepEqual (m, { inUse: m.inUse, filled: m.inUse, edged: true });

    // The keyboard shows on the mark itself
    await page.evaluate (() => document.querySelector ('.pl-pos[aria-pressed="false"]').focus());
    await page.keyboard.press ('Shift+Tab');
    await page.keyboard.press ('Tab');
    assert.notEqual (await page.evaluate (() => getComputedStyle (document.activeElement.querySelector ('.pl-hit')).stroke), 'none');
    assert.deepEqual (errors, []);
});

test ('Section\'s source and listener stand apart as every space opens, the smallest too', async () =>
{
    await lookOver ('section');
    const covered = await page.evaluate (async () =>
    {
        const out = [];

        for (let i = 0; i < SPACES.length; ++i)
        {
            await window.__show (i, {});

            for (const mark of document.querySelectorAll ('.screen [data-drag="src"], .screen [data-drag="lis"]'))
            {
                const r = mark.querySelector ('.pl-hit').getBoundingClientRect(), hit = document.elementFromPoint ((r.left + r.right) / 2, (r.top + r.bottom) / 2);

                if (! mark.contains (hit))
                    out.push (SPACES[i].name + ': ' + mark.dataset.drag);
            }
        }

        return out;
    });

    assert.deepEqual (covered, []);
    assert.deepEqual (errors, []);
});

test ('Section turns a car to where its sound comes from, and rounds the ends of a longer vehicle', async () =>
{
    const cars = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/newer.json'), 'utf8')).filter (s => s.room === 'closed-car');
    const bus = { ...cars[0], id: 'bus', name: 'Bus', room: '', position: '', W: 2.3, D: 10.5, H: 1.95 };
    await lookOver ('section');
    await page.evaluate (l => setLibrary (l), [...cars, bus]);

    const drawing = (id, view) => page.evaluate (async ([id, view]) =>
    {
        const broken = await window.__show (spaceIndex (id), { view }), plan = document.querySelector ('.screen [data-plan]');
        const inside = [...plan.querySelectorAll ('path')].flatMap (e => (e.getAttribute ('d').match (/-?\d+(\.\d+)?/g) || []).map (Number));
        const source = plan.querySelector ('.pl-mko').getBBox(), shell = plan.querySelector ('.pl-w').getBBox();
        return { broken, bad: /NaN|undefined|Infinity/.test (plan.outerHTML), numbers: inside.length, drawing: plan.innerHTML, words: plan.textContent,
                 round: +(plan.querySelector ('rect.pl-w')?.getAttribute ('rx') || 0),
                 out: view === 'section' ? shell.x - (source.x + source.width / 2) : shell.y - (source.y + source.height / 2) };
    }, [id, view]);

    for (const view of ['plan', 'section'])
    {
        const drawn = new Map;

        for (const { id } of cars)
        {
            const seen = await drawing (id, view);
            assert.deepEqual ([seen.broken, seen.bad], [[], false], id + ', ' + view);
            assert.ok (Math.abs (seen.out) <= 1, id + ', ' + view + ': the source is ' + seen.out + ' px in front of the car');
            drawn.set (id, seen);
        }

        // Each way round is a drawing of its own; from the left and from the right the car's cross section is one
        const kinds = new Set ([...drawn.values()].map (d => d.drawing.replace (/<text.*?<\/text>/g, '')));
        assert.equal (kinds.size, view === 'plan' ? 4 : 3, view);

        if (view === 'section')
            assert.deepEqual ([...drawn].map (([id, d]) => /CROSS SECTION, /.test (d.words)), [false, false, true, true]);
        else
            assert.deepEqual ([...drawn].map (([id, d]) => /WINDSCREEN/.test (d.words)), [true, false, false, false]);

        const long = await drawing ('bus', view);
        assert.deepEqual ([long.broken, long.bad], [[], false], view);
        assert.ok (long.round > 10 && long.out < -5, view + ': corners of ' + long.round + ' px, the source ' + -long.out + ' px inside');
    }

    assert.deepEqual (errors, []);
});

test ('Section says what each picture is, and explains the captured places only where it marks some', async () =>
{
    await lookOver ('section');
    const says = (space, changes = {}) => page.evaluate (async ([space, changes]) =>
    {
        await window.__show (typeof space === 'number' ? space : space.endsWith ('.wav') ? space : spaceIndex (space), changes);
        return { picture: document.querySelector ('.se-photo span').textContent, marks: document.querySelectorAll ('.pl-pos').length, legend: /Captured position, click to go/.test (document.querySelector ('.legend').textContent) };
    }, [space, changes]);

    for (const [space, picture] of [['modelled-hall', 'AI ILLUSTRATION'], ['closed-car', 'AI ILLUSTRATION'], ['chatham-ropery', 'SITE PHOTOGRAPH'], ['algorithm-plate', 'DRAWN, NOT A PLACE'], ['My hall.wav', 'AI ILLUSTRATION']])
        assert.equal ((await says (space)).picture, picture, space);

    // The marks are explained where there are some, and only there
    for (const space of ['stpauls-ortf', 'closed-car', 'modelled-hall'])
    {
        const seen = await says (space);
        assert.equal (seen.legend, seen.marks > 0, space + ': ' + seen.marks + ' marks');
    }

    assert.ok ((await says ('stpauls-ortf')).marks > 0);
    assert.deepEqual (errors, []);
});

test ('Nothing on the main screen is cut off, squashed or drawn over its neighbour', async () =>
{
    // Signal: the captured positions fit their panel, and the room's volume stays on one line.
    await open ('signal');
    const sig = await page.evaluate (() =>
    {
        const cp = document.querySelector ('.si-cp'), vol = document.querySelector ('.si-space .meta span:last-child');
        return { over: cp.scrollHeight - cp.clientHeight, lines: Math.round (vol.getBoundingClientRect().height / parseFloat (getComputedStyle (vol).fontSize)) };
    });
    assert.ok (sig.over <= 0, 'positions overflow by ' + sig.over + ' px');
    assert.ok (sig.lines <= 1.5, 'the volume wraps');

    // Anodised: the decay graph fits inside its window.
    await page.goto ('about:blank');
    await open ('anodised');
    const an = await page.evaluate (() => { const w = document.querySelector ('.an-win'); return w.scrollWidth - w.clientWidth; });
    assert.ok (an <= 0, 'the graph is ' + an + ' px wider than its window');

    // Strata: every slider has a track to click.
    await page.goto ('about:blank');
    await open ('strata');
    const flat = await page.evaluate (() => [...document.querySelectorAll ('.st-ctl .sl')].filter (e => e.getBoundingClientRect().height < 10).map (e => e.getAttribute ('data-knob')));
    assert.deepEqual (flat, []);

    // Rotunda: no band value touches a point or a band name.
    await page.goto ('about:blank');
    await open ('rotunda');
    const hits = await page.evaluate (() =>
    {
        const r = e => e.getBoundingClientRect(), meet = (a, b) => a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
        // A point is round, so what lies in a corner of its box is still clear of it
        const onPoint = (a, p) => { const x = (p.left + p.right) / 2, y = (p.top + p.bottom) / 2; return Math.hypot (Math.max (a.left - x, 0, x - a.right), Math.max (a.top - y, 0, y - a.bottom)) < p.width / 2; };
        const values = [...document.querySelectorAll ('.dg text.bv')], others = [...document.querySelectorAll ('.dg .nd, .dg text:not(.bv)')];
        return values.flatMap (v => others.filter (o => (o.matches ('.nd') ? onPoint : meet) (r (v), r (o))).map (o => v.textContent + ' on ' + (o.textContent || 'a point')));
    });
    assert.deepEqual (hits, []);

    // Contact: its seven buttons share one row, also with the wet EQ's lamp lit.
    await page.goto ('about:blank');
    await open ('contact');
    await page.evaluate (() => { Object.assign (st, { eq1o: 1, eq1g: 6 }); window.schedule(); });
    await drawn();
    const rows = await page.evaluate (() => ({ lit: document.querySelectorAll ('.co-acts .ovr').length, tops: [...document.querySelectorAll ('.co-acts button')].map (b => b.getBoundingClientRect().top) }));
    assert.equal (rows.lit, 1);
    assert.equal (rows.tops.length, 7);
    assert.equal (new Set (rows.tops).size, 1, 'the buttons stand at ' + rows.tops.join (', '));
    assert.deepEqual (errors, []);
});

test ('The list of a room\'s recordings shows whole in every look, in Studio and in Stage', async () =>
{
    const cut = [];

    for (const look of everyLook)
    {
        await lookOver (look);

        for (const mode of ['studio', 'stage'])
        {
            // The hall with the most recordings, and the longest name of a place
            await page.evaluate (m => window.__show (SPACES.findIndex (s => s.id === 'stpauls-ortf'), { mode: m }), mode);
            await page.click ('[data-act="posmenu"]');
            await page.evaluate (() => Promise.all (document.querySelector ('.pc-menu').getAnimations().map (a => a.finished)));

            // Each row can be seen, and clicked, at both its ends, and no word runs out of it
            const rows = await page.$$eval ('.pc-menu .pc-i, .pc-menu .pc-gl', all => all.map (row =>
            {
                const r = row.getBoundingClientRect(), y = (r.top + r.bottom) / 2, seen = [r.left + 2, r.right - 2].every (x => row.contains (document.elementFromPoint (x, y)));
                return { words: row.textContent, whole: seen && row.scrollWidth <= row.clientWidth };
            }));

            assert.ok (rows.length > 5, look + ' lists ' + rows.length + ' rows');
            cut.push (...rows.filter (row => ! row.whole).map (row => look + ', ' + mode + ': ' + row.words));
        }
    }

    assert.deepEqual (cut, []);
    assert.deepEqual (errors, []);
});

test ('Decay points take Page Up, Page Down, Home and End, and say which keys they take', async () =>
{
    await open ('aperture');
    const point = (await visible ('[data-fid="nd-3"]'))[0];
    await point.focus();
    const now = async () => +(await page.evaluate (() => document.querySelector ('[data-fid="nd-3"]').getAttribute ('aria-valuenow')));
    await page.keyboard.press ('End');
    await drawn();
    assert.equal (await now(), 20);
    await page.keyboard.press ('PageDown');
    await drawn();
    assert.equal (await now(), 19);
    await page.keyboard.press ('Home');
    await drawn();
    assert.equal (await now(), 0.1);
    await page.keyboard.press ('PageUp');
    await drawn();
    assert.equal (await now(), 1.1);
    const help = await page.evaluate (() => { const n = document.querySelector ('[data-fid="nd-3"]'), d = document.getElementById (n.getAttribute ('aria-describedby')); return d ? d.textContent : ''; });
    assert.match (help, /Page Up/);
    assert.match (help, /Home and End/);
    assert.deepEqual (errors, []);
});

test ('Every look names its space, decay and controls for screen readers, in Studio and Stage', async () =>
{
    for (const look of ['anodised', 'section', 'catalogue', 'field', 'vitrine', 'signal', 'aperture', 'contact', 'strata', 'rotunda', 'material', 'folio'])
    {
        await page.goto ('about:blank');
        await open (look);
        for (const mode of ['studio', 'stage'])
        {
            if (mode === 'stage') { await page.click ('[data-act="mode"][data-v="stage"]'); await drawn(); }
            const areas = await page.evaluate (() => [...document.querySelectorAll ('.screen [role="region"]')].filter (r => r.querySelector ('button, input, [tabindex="0"]')).map (r => r.getAttribute ('aria-label')));
            for (const need of ['Space', 'Decay', 'Controls'])
                assert.ok (areas.includes (need), look + ' ' + mode + ' has no "' + need + '" area: ' + areas.join (', '));
            assert.equal (new Set (areas).size, areas.length, look + ' ' + mode + ' names two areas the same: ' + areas.join (', '));
        }
    }
    assert.deepEqual (errors, []);
});

test ('A toggle that is on shows more than its small lamp', async () =>
{
    await open ('anodised');
    const look = () => page.evaluate (() => { const b = document.querySelector ('.an-btn[data-act="freeze"]'), c = getComputedStyle (b); return [c.backgroundImage, c.color, c.borderColor].join (' | '); });
    const off = await look();
    await page.click ('.an-btn[data-act="freeze"]');
    await drawn();
    assert.notEqual (await look(), off);
    assert.deepEqual (errors, []);
});

test ('Wider text spacing does not push text over its neighbours or controls off the screen', async () =>
{
    const spacing = '*{line-height:1.5!important;letter-spacing:.12em!important;word-spacing:.16em!important}p{margin-bottom:2em!important}';
    const widen = async () => { await page.addStyleTag ({ content: spacing }); await page.evaluate (() => document.fonts.ready); await page.evaluate (() => window.schedule()); await drawn(); };

    // At the designed spacing nothing is set smaller or made to scroll, in a look or on its card in Skins.
    const squeezed = () => page.evaluate (() => [...document.querySelectorAll ('.spill, [data-fitted]')].map (e => e.className));

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => document.fonts.ready);
        assert.deepEqual (await squeezed(), [], look);

        await page.evaluate (() => { st.skins = true; schedule(); });
        await drawn();
        assert.deepEqual (await squeezed(), [], look + '\'s cards in Skins');
    }

    // Signal: the space name stays above the room, and values fit their boxes.
    await page.goto ('about:blank');
    await open ('signal');
    await widen();
    const sig = await page.evaluate (() =>
    {
        const meta = document.querySelector ('.si-space .meta').getBoundingClientRect(), room = document.querySelector ('.si-room').getBoundingClientRect();
        return { gap: room.top - meta.bottom, cut: [...document.querySelectorAll ('.blk input.ro')].filter (e => e.scrollWidth > e.clientWidth + 1).map (e => e.value) };
    });
    assert.ok (sig.gap >= 0, 'the name runs ' + -sig.gap + ' px into the room');
    assert.deepEqual (sig.cut, []);

    // Rotunda and Folio: a column that no longer fits scrolls, so every button can still be reached
    // (at the widened spacing a column may still fit; then it need not scroll).
    for (const [look, column] of [['rotunda', '.rt-side'], ['folio', '.fo-page>.fo-col:last-child']])
    {
        await page.goto ('about:blank');
        await open (look);
        await widen();
        const reach = await page.evaluate ((column) =>
        {
            const c = document.querySelector (column), box = c.getBoundingClientRect(), wf = c.querySelector ('[data-act="wf"]');
            wf.scrollIntoView ({ block: 'nearest' });
            const r = wf.getBoundingClientRect();
            return { scrolls: getComputedStyle (c).overflowY, over: c.scrollHeight > c.clientHeight + 1, inside: r.top >= box.top - 1 && r.bottom <= box.bottom + 1 };
        }, column);
        assert.ok (! reach.over || reach.scrolls === 'auto', look + ': the column overflows without scrolling');
        assert.ok (reach.inside, look + ': Waterfall cannot be scrolled into view');
    }
    assert.deepEqual (errors, []);
});

test ('Signal: a two-line space name is set smaller so the room panel never covers its arrows', async () =>
{
    await open ('signal');
    await page.evaluate (() => { st.sp = 3; window.schedule(); });
    await drawn();
    await page.evaluate (() => document.fonts.ready);
    await drawn();
    const gap = await page.evaluate (() => document.querySelector ('.si-room').getBoundingClientRect().top - document.querySelector ('.si-space .meta').getBoundingClientRect().bottom);
    assert.ok (gap >= 0, 'the room covers the arrows by ' + -gap + ' px');
    assert.deepEqual (errors, []);
});

test ('Vitrine: the buttons under a space\'s name stay clear of its text, whatever the space', async () =>
{
    await lookOver ('vitrine');
    const close = await page.evaluate (async () =>
    {
        const box = selector => document.querySelector (selector)?.getBoundingClientRect(), out = [];

        for (let i = 0; i < SPACES.length; ++i)
        {
            await window.__show (i);
            const text = box ('.vi-name'), buttons = box ('.vi-nav'), place = box ('.vi-cp');

            if (text.bottom > buttons.top || (place && place.top < buttons.bottom))
                out.push (SPACES[i].name + ': text to ' + text.bottom + ', buttons from ' + buttons.top + ' to ' + buttons.bottom + (place ? ', positions from ' + place.top : ''));
        }

        return out;
    });
    assert.deepEqual (close, []);
    assert.deepEqual (errors, []);
});

test ('The wet EQ on the main display: the graph switch, and adding, soloing and removing a band, in every look', async () =>
{
    await open ('aperture');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    // A spot on the plot with no point on it: 35% along, 9 dB down (the points start at 0 dB).
    const emptySpot = () => page.evaluate (() =>
    {
        const es = document.querySelector ('svg[data-eqg].main'), r = es.getBoundingClientRect(), k = r.width / +es.getAttribute ('data-w');
        let x, y;
        if (es.getAttribute ('data-polar') === '1')
        {
            const a = (EQ_POL_A0 + 0.35 * EQ_POL_SPAN) * Math.PI / 180, rad = +es.getAttribute ('data-r0') + 0.25 * (+es.getAttribute ('data-r1') - +es.getAttribute ('data-r0'));
            x = +es.getAttribute ('data-cx') + rad * Math.cos (a); y = +es.getAttribute ('data-cy') + rad * Math.sin (a);
        }
        else { x = +es.getAttribute ('data-l') + 0.35 * +es.getAttribute ('data-pw'); y = +es.getAttribute ('data-t') + 0.75 * +es.getAttribute ('data-ph'); }
        return [r.left + x * k, r.top + y * k];
    });
    const bands = () => page.$$eval ('svg[data-eqg].main [data-eqn]', ns => ns.map (n => +n.getAttribute ('data-eqn')));
    const solos = () => page.evaluate (() => window.__sent.filter (([m]) => m === 'eqSolo').map (([, p]) => p.band));
    const centre = async (sel) => { const b = await (await page.$ (sel)).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; };

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { window.__sent.length = 0; });

        // EQ beside the graph puts the EQ on the display, and the plugin keeps the choice.
        await page.click ('[data-act="graph"][data-v="eq"]');
        await drawn();
        const ui = await sentWith ('ui', 'graph');
        assert.equal (ui[ui.length - 1].graph, 'eq', look);
        assert.ok (await page.$ ('svg[data-eqg].main'), look + ': no EQ graph on the display');
        assert.deepEqual (await bands(), [0, 1, 2, 3, 4, 5], look + ': the six bands to start');

        // A double click on an empty spot adds a band there, and the keyboard lands on it.
        const [x, y] = await emptySpot();
        await page.mouse.dblclick (x, y);
        await drawn();
        assert.deepEqual ((await bands()).sort ((a, b) => a - b), [0, 1, 2, 3, 4, 5, 6], look + ': double-click added no band');
        assert.ok (await page.evaluate (() => !!st.eq7o), look + ': band 7 is not on');
        const added = await page.evaluate (() => ({ f: st.eq7f, g: st.eq7g }));
        assert.ok (added.f > 100 && added.f < 3000 && added.g < -3 && added.g > -15, look + ': band 7 at ' + JSON.stringify (added));
        // The mouse added it, so the host keeps its keys (the keyboard reaches the band by Tab).
        assert.equal (await page.evaluate (() => document.activeElement === document.body), true, look + ': a double-click held the keyboard');
        const sentF = await sentWith ('params', 'eq7Freq');
        assert.equal (sentF.length > 0 && sentF[sentF.length - 1].eq7On, 1, look + ': the plugin was not told band 7 is on');

        // Solo tells the plugin which band, and only that; S from the keyboard toggles it.
        await page.click ('[data-act="eqsolo"]');
        await drawn();
        assert.deepEqual (await solos(), [6], look + ': Solo');
        assert.ok (await page.$ ('svg[data-eqg].main [data-eqn="6"].solo'), look + ': the soloed point is not marked');
        await page.focus ('[data-eqn="6"]');
        await page.keyboard.press ('s');
        await drawn();
        assert.deepEqual (await solos(), [6, -1], look + ': S again');

        // Delete removes it, which ends a solo on it, and the keyboard moves to a band left.
        await page.keyboard.press ('s');
        await page.keyboard.press ('Delete');
        await drawn();
        assert.deepEqual (await bands(), [0, 1, 2, 3, 4, 5], look + ': Delete left the band');
        assert.equal ((await solos()).slice (-1)[0], -1, look + ': removing a soloed band left it soloed');
        assert.equal (await page.evaluate (() => (st.eq7o ? 'on' : 'off') + ' ' + st.eq7g), 'off 0', look + ': the removed band');
        const next = await page.evaluate (() => document.activeElement.getAttribute ('data-eqn'));
        assert.ok (next !== null && next !== '6', look + ': the keyboard is on ' + next + ' after Delete');

        // Remove on the pills works the same, and Decay brings the graph back with no solo left.
        await page.click ('[data-act="eqadd"]');
        await drawn();
        assert.equal ((await bands()).length, 7, look + ': Add band');
        await page.click ('[data-act="eqremove"]');
        await drawn();
        assert.equal ((await bands()).length, 6, look + ': Remove');
        await page.mouse.click (...await centre ('svg[data-eqg].main [data-eqn="3"] circle'));
        await drawn();
        await page.click ('[data-act="eqsolo"]');
        await drawn();
        assert.equal ((await solos()).slice (-1)[0], 3, look + ': Solo on band 4');
        await page.click ('[data-act="graph"][data-v="decay"]');
        await drawn();
        assert.equal (await page.$ ('svg[data-eqg].main'), null, look + ': the EQ stayed on the display');
        assert.equal ((await solos()).slice (-1)[0], -1, look + ': a solo outlived the display');
        assert.deepEqual (errors, [], look);
    }
});

test ('Tame ringing sets a narrow cut where the plugin says the room rings on, once', async () =>
{
    await page.goto ('about:blank');
    await open ('field');
    await page.evaluate (() => { st.eq = true; window.schedule(); });
    await drawn();
    const on = () => page.evaluate (() => [6, 7, 8, 9, 10, 11].filter (i => st['eq' + (i + 1) + 'o']).map (i => ['f', 'g', 'q', 's'].map (c => st['eq' + (i + 1) + c])));
    const said = () => page.$eval ('.eqd .cft .ct', e => e.textContent);

    /** Asks, and answers as the plugin does. */
    const tame = async (list) => { await page.click ('[data-act="eqtame"]'); await fromPlugin ('ringing', { list }); await drawn(); };

    await page.click ('[data-act="eqtame"]');
    await sentAs ('eqRinging', 1);
    assert.match (await said(), /Listening/);
    await page.click ('[data-act="eqtame"]');
    await sentAs ('eqRinging', 1); // it is listening already

    const list = [{ f: 1130, g: -6.5, q: 10 }, { f: 203, g: -9, q: 8 }, { f: 'x', g: -3, q: 2 }, null];
    await fromPlugin ('ringing', { list });
    await drawn();
    assert.deepEqual (await on(), [[1130, -6.5, 10, 1], [203, -9, 8, 1]]);
    assert.match (await said(), /203 Hz, 1\.1 kHz/);
    const sent = (await sentWith ('params', 'eq7Freq')).at (-1);
    assert.deepEqual ([sent.eq7Freq, sent.eq7Gain, sent.eq7On, sent.eq8Freq], [1130, -6.5, 1, 203], 'told in one go, so one Undo takes it back');

    await tame (list);
    assert.equal ((await on()).length, 2, 'asked twice, cut once');
    assert.match (await said(), /already cut/);
    await tame ([]);
    assert.match (await said(), /Nothing/);
    await tame (null);
    assert.match (await said(), /Try again/);

    // No more bands than there are.
    await tame ([100, 300, 500, 900, 3000, 6000].map (f => ({ f, g: -6, q: 5 })));
    assert.equal ((await on()).length, 6);
    assert.match (await said(), /All twelve/);

    // What it says of the cuts goes with them.
    await page.click ('[data-act="eqremove"][data-i="6"]');
    await drawn();
    assert.match (await said(), /^Drag a point/);
    await tame ([]);
    await fromPlugin ('history', { undo: '', redo: 'Wet EQ', done: 'Undone: Wet EQ' });
    await drawn();
    assert.match (await said(), /^Drag a point/);
    assert.deepEqual (errors, []);
});

test ('Tame ringing changes nothing once its window has closed or the other snapshot is in use', async () =>
{
    await page.goto ('about:blank');
    await open ('field');
    const show = async () => { await page.evaluate (() => { st.eq = true; window.schedule(); }); await drawn(); };
    const on = () => page.evaluate (() => [6, 7, 8, 9, 10, 11].filter (i => st['eq' + (i + 1) + 'o']).length);
    const said = () => page.$eval ('.eqd .cft .ct', e => e.textContent);
    const list = [{ f: 203, g: -9, q: 8 }];

    await show();
    await page.click ('[data-act="eqtame"]');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await page.$ ('.eqd'), null);
    await fromPlugin ('ringing', { list });
    assert.equal (await on(), 0, 'closed');
    await show();
    assert.match (await said(), /^Drag a point/);

    // Nor does an answer to a question asked before it closed, once it is open again.
    await page.click ('[data-act="eqtame"]');
    await page.evaluate (() => document.querySelector ('.eqd [data-act="eq"]').click());
    await show();
    await fromPlugin ('ringing', { list });
    assert.equal (await on(), 0, 'opened again');

    await page.click ('[data-act="eqtame"]');
    await page.evaluate (() => { st.slot = 'B'; });
    await fromPlugin ('ringing', { list });
    await drawn();
    assert.equal (await on(), 0, 'the other snapshot');
    assert.match (await said(), /^Drag a point/);

    await page.click ('[data-act="eqtame"]');
    await fromPlugin ('ringing', { list });
    assert.equal (await on(), 1, 'asked again');
    assert.deepEqual (errors, []);
});

test ('The tips light a control in every look, Studio and Stage, and are offered once', async (t) =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    /** Where the tour is: its spot and card on the 1200x760 screen, and the control the tip names. */
    const tour = () => page.evaluate (() =>
    {
        const screen = document.querySelector ('#live .screen'), d = screen.querySelector ('.tour');
        if (! d) return null;
        const k = screen.getBoundingClientRect().width / 1200;
        const box = (e) => { const r = e.getBoundingClientRect(), s = screen.getBoundingClientRect(); return { l: (r.left - s.left) / k, t: (r.top - s.top) / k, r: (r.right - s.left) / k, b: (r.bottom - s.top) / k }; };
        const step = st.tour >= 0 ? st.tourList[st.tour] : null, tip = step ? Object.assign ({}, TIPS[step.i], step.alt ? TIPS[step.i].alt : {}) : null;
        let target = tip ? [...screen.querySelectorAll (tip.sel)].find (e => ! e.closest ('.tour')) : null;
        if (target && tip.up) target = target.parentElement;
        return { step: st.tour, count: st.tourList ? st.tourList.length : 0, lit: d.classList.contains ('lit'), welcome: d.classList.contains ('welcome'),
                 spot: box (d.querySelector ('.tour-spot')), card: box (d.querySelector ('.tour-card')), target: target ? box (target) : null,
                 title: d.querySelector ('h2').textContent, counter: (d.querySelector ('.tour-hd em') || {}).textContent || '',
                 behindInert: [...screen.children].every (c => c === d || c.hasAttribute ('inert')), focusIn: d.contains (document.activeElement) };
    });
    const inside = (a, b) => a.l >= b.l - 0.5 && a.t >= b.t - 0.5 && a.r <= b.r + 0.5 && a.b <= b.b + 0.5;
    const apart = (a, b) => a.r <= b.l || a.l >= b.r || a.b <= b.t || a.t >= b.b;
    const screenBox = { l: 0, t: 0, r: 1200, b: 760 };

    for (const look of looks)
        for (const mode of ['studio', 'stage'])
            await t.test (look + ', ' + mode, async () =>
            {
                await open (look);
                if (mode === 'stage') { await page.click ('[data-act="mode"][data-v="stage"]'); await drawn(); }
                // ? opens the tips at the first one (the welcome is for the first opening only)
                await page.keyboard.press ('?');
                await drawn();
                let at = await tour();
                assert.ok (at && at.step === 0 && ! at.welcome && at.behindInert && at.focusIn, look + ': ? opened ' + JSON.stringify (at));
                assert.ok (at.count >= (mode === 'stage' ? 5 : 9), look + ': ' + at.count + ' tips');
                const titles = [];

                for (let i = 0; ; ++i)
                {
                    at = await tour();
                    if (! at) break;
                    assert.equal (at.step, i);
                    assert.equal (at.counter, (i + 1) + ' of ' + at.count);
                    titles.push (at.title);
                    // the control is lit whole, the card is on the screen and off the control
                    assert.ok (at.lit && at.target, look + ' ' + at.title + ': no control lit ' + JSON.stringify (at));
                    assert.ok (inside (at.target, at.spot), look + ' ' + at.title + ': the spot misses its control ' + JSON.stringify (at));
                    assert.ok (inside (at.card, screenBox), look + ' ' + at.title + ': card off the screen ' + JSON.stringify (at.card));
                    assert.ok (apart (at.card, at.target) || inside (at.card, at.spot), look + ' ' + at.title + ': the card covers its control ' + JSON.stringify (at));
                    assert.ok (at.focusIn && at.behindInert, look + ' ' + at.title + ': keyboard ' + JSON.stringify (at));
                    await page.keyboard.press (i % 2 ? 'ArrowRight' : 'Enter'); // Enter on Next, or the arrow key
                    await drawn();
                }

                assert.equal (titles.length, titles[0] ? new Set (titles).size : 0, 'each tip once: ' + titles);
                assert.ok (titles.includes ('The look') && titles.includes ('The strip') && titles.includes ('The decay graph'), look + ': ' + titles);
                assert.equal (await page.evaluate (() => !! document.querySelector ('#live [inert]')), false, 'nothing left inert');
                assert.deepEqual (errors, []);
            });

    // Back, Escape and Skip; the first opening is the welcome, and closing it tells the plugin
    // once, so it is not offered again. Opened on purpose, nothing is told.
    await page.goto ('about:blank');
    await page.goto (page0 + '?k=aperture&tips=1#aperture');
    await page.waitForTimeout (100);
    let at = await tour();
    assert.ok (at && at.welcome && at.step === -1 && ! at.lit && inside (at.card, screenBox), 'welcome: ' + JSON.stringify (at));
    for (let i = 0; i < 3; ++i) await page.click ('.tour [data-act="tournext"]');
    assert.equal ((await tour()).step, 2, 'Show me, then Next twice');
    await page.keyboard.press ('ArrowLeft');
    await drawn();
    assert.equal ((await tour()).step, 1, 'ArrowLeft went back');
    await page.click ('.tour [data-act="tourback"]');
    assert.equal ((await tour()).step, 0, 'Back went back');
    await page.keyboard.press ('ArrowLeft');
    assert.equal ((await tour()).step, 0, 'the first tip has no back');
    const sentBefore = await page.evaluate (() => window.__sent.filter (s => s[0] === 'tipsSeen').length);
    assert.equal (sentBefore, 0);
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await tour(), null, 'Escape closed the tips');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (s => s[0] === 'tipsSeen')), [['tipsSeen', {}]], 'the plugin is told once');

    await page.click ('[data-act="browse"]');
    await page.click ('.brw [data-act="tips"]');
    await drawn();
    at = await tour();
    assert.ok (at && at.step === 0 && ! at.welcome, 'Tips in the Spaces window: ' + JSON.stringify (at));
    assert.equal (await page.evaluate (() => !! document.querySelector ('.brw')), false, 'the Spaces window closed');
    await page.click ('.tour [data-act="tourskip"]');
    await drawn();
    assert.equal (await tour(), null, 'Skip closed the tips');
    assert.equal (await page.evaluate (() => window.__sent.filter (s => s[0] === 'tipsSeen').length), 1, 'opened on purpose, nothing more is told');
    assert.deepEqual (errors, []);
});

test ('A help tag names the control under the pointer or the keyboard in every look, says the same in the strip, and turns off', async (t) =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    /** The tag on the 1200x760 screen, its words, and the box of the control it is for. */
    const tag = (sel) => page.evaluate ((sel) =>
    {
        const screen = document.querySelector ('#live .screen'), d = screen.querySelector ('.tip'), k = screen.getBoundingClientRect().width / 1200;
        const box = (e) => { const r = e.getBoundingClientRect(), s = screen.getBoundingClientRect(); return { l: (r.left - s.left) / k, t: (r.top - s.top) / k, r: (r.right - s.left) / k, b: (r.bottom - s.top) / k }; };
        const ctl = [...screen.querySelectorAll (sel)].find (e => e.getBoundingClientRect().width > 0);
        return { tag: d ? box (d) : null, cls: d ? d.className : '', name: d ? d.querySelector ('.tn').textContent : '', value: d ? (d.querySelector ('.tv') || {}).textContent || '' : '',
                 words: d ? d.querySelector ('.t2').textContent : '', strip: screen.querySelector ('.hint').textContent, ctl: ctl ? box (ctl) : null,
                 described: ctl ? (document.getElementById (ctl.getAttribute ('aria-describedby') || (ctl.querySelector ('[aria-describedby]') || {}).getAttribute?.('aria-describedby') || '') || {}).textContent || '' : '' };
    }, sel);
    const apart = (a, b) => a.r <= b.l || a.l >= b.r || a.b <= b.t || a.t >= b.b;
    const onScreen = (a) => a.l >= 0 && a.t >= 0 && a.r <= 1200 && a.b <= 760;
    const mixTip = await page.evaluate (() => HELP.mix.tip), freezeTip = await page.evaluate (() => HELP['act:freeze'].tip);

    for (const look of looks)
        for (const mode of ['studio', 'stage'])
            await t.test (look + ', ' + mode, async () =>
            {
                await open (look);
                if (mode === 'stage') { await page.click ('[data-act="mode"][data-v="stage"]'); await page.waitForTimeout (600); }
                // the pointer rests somewhere else first (Escape puts away a tag that spot may have), and
                // past the warm 1.5 s, so the first tag waits its full 0.7 s
                await page.mouse.move (600, 2);
                await page.waitForTimeout (900);
                await page.keyboard.press ('Escape');
                await page.waitForTimeout (1600);
                const sel = mode === 'stage' ? '[data-act="freeze"]' : '[data-knob="mix"]', words = mode === 'stage' ? freezeTip : mixTip;
                await page.locator (sel).first().hover();
                await page.waitForTimeout (400);
                assert.equal ((await tag (sel)).tag, null, look + ': no tag yet at 0.4 s');
                await page.waitForTimeout (500);
                let at = await tag (sel);
                assert.ok (at.tag, look + ': a tag at 0.9 s');
                assert.equal (at.words, words, look + ': the catalogue sentence');
                assert.ok (at.strip.includes (words), look + ': the strip says the same: ' + at.strip);
                assert.equal (at.described, words, look + ': aria-describedby says the same');
                assert.ok (onScreen (at.tag) && apart (at.tag, at.ctl), look + ': the tag is on the screen and off its control: ' + JSON.stringify (at));
                if (mode === 'studio')
                {
                    assert.equal (at.name, 'Mix');
                    assert.equal (at.value, '30%', look + ': the live value');
                    // moving on to another control, the next tag comes after 0.1 s
                    await page.locator ('[data-act="freeze"]').first().hover();
                    await page.waitForTimeout (250);
                    at = await tag ('[data-act="freeze"]');
                    assert.equal (at.words, freezeTip, look + ': the next tag within 0.25 s');
                    assert.equal (at.value, 'Off', look + ': a button says whether it is on');
                }
                // Escape hides the tag and nothing else; the strip keeps the words
                await page.keyboard.press ('Escape');
                await drawn();
                at = await tag (sel);
                assert.equal (at.tag, null, look + ': Escape hid the tag');
                assert.ok (at.strip.includes (mode === 'stage' ? freezeTip : freezeTip), look + ': the strip still describes the control');
                assert.equal (await page.evaluate (() => !! document.querySelector ('#live [role="dialog"]')), false, look + ': nothing else closed');
            });

    // Dragging shrinks the tag to the name and value, which follows the drag
    await open ('aperture');
    const hit = await page.locator ('[data-knob="size"] .kn-hit').first().boundingBox();
    await page.mouse.move (hit.x + hit.width / 2, hit.y + hit.height - 6);
    await page.waitForTimeout (900);
    await page.mouse.down();
    for (let i = 1; i <= 6; i++) { await page.mouse.move (hit.x + hit.width / 2 + i * 10, hit.y + hit.height - 6 - i * 10); await page.waitForTimeout (20); }
    let at = await tag ('[data-knob="size"]');
    assert.ok (/\bval\b/.test (at.cls) && at.name === 'Size' && at.value !== '100%', 'while dragging, only the name and the live value: ' + JSON.stringify (at));
    await page.mouse.up();

    // The keyboard gets a tag too, once the pointer is out of the way
    await open ('aperture');
    await page.mouse.move (1199, 759);
    await page.waitForTimeout (100);
    let knob = null;
    for (let i = 0; i < 60 && ! knob; i++) { await page.keyboard.press ('Tab'); knob = await page.evaluate (() => (document.activeElement.closest ('[data-knob]') || {}).getAttribute?.('data-knob') || null); }
    assert.ok (knob, 'Tab reaches a knob');
    await page.waitForTimeout (900);
    at = await tag ('[data-knob="' + knob + '"]');
    assert.ok (at.tag && at.words === await page.evaluate (k => HELP[k].tip, knob), 'a tag for the focused knob ' + knob + ': ' + JSON.stringify (at));

    // It goes when the window loses the keyboard, of which WebKit tells the window alone
    await page.evaluate (() => window.dispatchEvent (new Event ('blur')));
    await page.waitForTimeout (300);
    assert.equal ((await tag ('[data-knob="' + knob + '"]')).tag, null, 'a tag left behind when the keyboard went to another window');

    // Help tags in the Spaces window turns the tags off, tells the plugin, and leaves the strip
    await page.click ('[data-act="browse"]');
    await page.waitForTimeout (100);
    await page.click ('.brw [data-act="helptags"]');
    assert.equal (await page.getAttribute ('.brw [data-act="helptags"]', 'aria-pressed'), 'false');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (s => s[0] === 'prefs')), [['prefs', { helpTags: false }]], 'the plugin keeps the choice');
    await page.keyboard.press ('Escape');
    await page.waitForTimeout (1600); // the note about the change has been read
    await page.locator ('[data-knob="mix"]').first().hover();
    await page.waitForTimeout (1000);
    at = await tag ('[data-knob="mix"]');
    assert.equal (at.tag, null, 'no tag with Help tags off');
    assert.ok (at.strip.includes (mixTip), 'the strip still explains: ' + at.strip);
    assert.equal (at.described, mixTip, 'aria-describedby stays');

    // and the plugin's saved choice arrives with the first message
    await page.goto ('about:blank');
    await page.addInitScript (() => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: false }, tipsSeen: true, library: [] }] }; });
    await open ('aperture');
    assert.equal (await page.evaluate (() => st.helpTags), false, 'tags off from the initialisation data');
    await page.locator ('[data-knob="mix"]').first().hover();
    await page.waitForTimeout (1000);
    assert.equal ((await tag ('[data-knob="mix"]')).tag, null, 'no tag after the plugin said so');
    assert.deepEqual (errors, []);
});

test ('Each help tag can be hidden on its own or with all the others, and brought back, in every look', async (t) =>
{
    await page.goto ('about:blank');
    await page.addInitScript (() => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: true, hiddenTips: [] }, tipsSeen: true, library: [] }] }; });
    await open ('aperture');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const box = (sel) => page.evaluate ((sel) =>
    {
        const screen = document.querySelector ('#live .screen'), e = screen.querySelector (sel), k = screen.getBoundingClientRect().width / 1200;
        if (! e) return null;
        const r = e.getBoundingClientRect(), s = screen.getBoundingClientRect(), c = getComputedStyle (e);
        return { l: (r.left - s.left) / k, t: (r.top - s.top) / k, r: (r.right - s.left) / k, b: (r.bottom - s.top) / k, text: e.textContent, opacity: +c.opacity, color: c.color, bg: getComputedStyle (e.closest ('.tip')).backgroundColor };
    }, sel);
    const rest = async (sel) =>
    {
        await page.mouse.move (600, 2);
        await page.keyboard.press ('Escape');
        await page.waitForTimeout (1600);
        await page.locator (sel).first().hover();
        await page.waitForTimeout (900);
    };
    const prefs = () => page.evaluate (() => window.__sent.filter (s => s[0] === 'prefs').map (s => s[1]));

    // every look: the two buttons are on the tag, readable, and inside the screen
    for (const look of looks)
        await t.test (look, async () =>
        {
            await open (look);
            await rest ('[data-knob="mix"]');
            for (const v of ['one', 'all'])
            {
                const b = await box ('.tip [data-act="taghide"][data-v="' + v + '"]');
                assert.ok (b && b.r - b.l > 20 && b.l >= 0 && b.r <= 1200 && b.t >= 0 && b.b <= 760, look + ': ' + v + ' on screen: ' + JSON.stringify (b));
                assert.ok (b.opacity >= 0.6 && b.color !== b.bg, look + ': ' + v + ' readable: ' + JSON.stringify (b));
            }
            assert.equal ((await box ('.tip .t3')).text, 'Hide this tipHide all tips');
        });

    // Hide this tip: that tag goes, the plugin keeps the list, the strip still explains
    await open ('aperture');
    await page.evaluate (() => { window.__sent.length = 0; });
    const mixTip = await page.evaluate (() => HELP.mix.tip);
    await rest ('[data-knob="mix"]');
    await page.click ('.tip [data-act="taghide"][data-v="one"]');
    await drawn();
    assert.equal (await box ('.tip'), null, 'the tag went at once');
    assert.deepEqual (await prefs(), [{ hiddenTips: ['mix'] }], 'the plugin keeps the hidden tag');
    assert.ok ((await page.textContent ('#live .hint')).includes ('Show tip'), 'the note says how to bring it back');

    // back on the control: only a small Show tip marker; other controls keep their tags
    await rest ('[data-knob="mix"]');
    assert.equal ((await box ('.tip')).text, 'Show tip', 'a marker in place of the hidden tag');
    await rest ('[data-knob="mix"]');
    assert.equal ((await box ('.tip')).text, 'Show tip', 'there again, though Escape was pressed as the pointer left');
    assert.ok ((await page.textContent ('#live .hint')).includes (mixTip), 'the strip still explains');
    await rest ('[data-act="freeze"]');
    assert.ok ((await box ('.tip .t2')), 'other tags still show');

    // Show tip brings that one back at once
    await rest ('[data-knob="mix"]');
    await page.click ('.tip [data-act="tagshow"]');
    await drawn();
    assert.equal ((await box ('.tip .t2')).text, mixTip, 'the full tag is back');
    assert.deepEqual ((await prefs()).at (-1), { hiddenTips: [] });

    // Hide all tips turns Help tags off; the Spaces window says so and Show hidden tips appears once one is hidden
    await page.click ('.tip [data-act="taghide"][data-v="one"]');
    await rest ('[data-act="freeze"]');
    await page.click ('.tip [data-act="taghide"][data-v="all"]');
    await drawn();
    assert.deepEqual ((await prefs()).at (-1), { helpTags: false });
    assert.equal (await page.evaluate (() => st.helpTags), false);
    assert.ok ((await page.textContent ('#live .hint')).includes ('Help tags'), 'the note says where to turn them back on');
    await rest ('[data-knob="mix"]');
    assert.equal (await box ('.tip'), null, 'no tags, not even a marker');
    await page.click ('[data-act="browse"]');
    await page.waitForTimeout (100);
    assert.equal (await page.getAttribute ('.brw [data-act="helptags"]', 'aria-pressed'), 'false');
    assert.ok ((await page.textContent ('.brw [data-act="tipsshow"]')).includes ('the one you hid'));
    await page.click ('.brw [data-act="tipsshow"]');
    await drawn();
    assert.ok (await page.$ ('.brw'), 'the Spaces window stays open');
    assert.equal (await page.getAttribute ('.brw [data-act="helptags"]', 'aria-pressed'), 'true', 'Help tags back on');
    assert.equal (await page.$ ('.brw [data-act="tipsshow"]'), null, 'nothing left hidden');
    assert.deepEqual ((await prefs()).slice (-2), [{ hiddenTips: [] }, { helpTags: true }]);
    await page.keyboard.press ('Escape');
    await rest ('[data-knob="mix"]');
    assert.equal ((await box ('.tip .t2')).text, mixTip, 'tags show again');

    // the plugin's saved list arrives with the first message; unknown keys are dropped
    await page.goto ('about:blank');
    await page.addInitScript (() => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: true, hiddenTips: ['mix', 'nonsense', 3] }, tipsSeen: true, library: [] }] }; });
    await open ('aperture');
    assert.deepEqual (await page.evaluate (() => st.tipsHidden), ['mix']);
    await rest ('[data-knob="mix"]');
    assert.equal ((await box ('.tip')).text, 'Show tip');
    assert.deepEqual (errors, []);
    // later tests open as the one before this left them: tags off
    await page.addInitScript (() => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: false }, tipsSeen: true, library: [] }] }; });
});

test ('Tips opened from the Spaces window light only controls on the screen, as ? does, in every look', async () =>
{
    // The tips are listed while the Spaces window is still drawn; a control only that window
    // has (Wet EQ, when All parameters takes its place on the screen) must not become a tip.
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const titles = () => page.evaluate (() => st.tourList.map (e => TIPS[e.i].t));

    for (const look of looks)
        for (const adv of [false, true])
        {
            await page.goto ('about:blank');
            await open (look);

            if (adv)
            {
                await page.click ('[data-act="adv"]');
                await drawn();
            }

            await page.keyboard.press ('?');
            await drawn();
            const byKey = await titles();
            await page.keyboard.press ('Escape');
            await drawn();

            // (Rotunda's All parameters covers its Spaces button; there Tips is reached by ? alone.)
            const browse = await page.evaluate (() => { const b = [...document.querySelectorAll ('#live [data-act="browse"]')].find (e => e.getBoundingClientRect().width > 0); if (b) b.click(); return !! b; });
            if (! browse)
                continue;
            await drawn();
            await page.click ('.brw [data-act="tips"]');
            await drawn();
            assert.deepEqual (await titles(), byKey, look + (adv ? ', All parameters' : '') + ': the same tips as ?');

            for (let i = 0; i < byKey.length; ++i)
            {
                const lit = await page.evaluate (() => document.querySelector ('.tour').classList.contains ('lit'));
                assert.ok (lit, look + ': ' + byKey[i] + ' lights its control');
                await page.keyboard.press ('ArrowRight');
                await drawn();
            }

            assert.equal (await page.evaluate (() => st.tour), null, look + ': the tips ended');
        }

    assert.deepEqual (errors, []);
});

test ('A band soloed in the EQ window stops with it, however it is closed', async () =>
{
    const solos = () => page.evaluate (() => window.__sent.filter (([m]) => m === 'eqSolo').map (([, p]) => p.band));

    for (const close of [() => page.keyboard.press ('Escape'), () => page.click ('.eqd .cx')])
    {
        await page.goto ('about:blank');
        await open ('anodised');
        await page.evaluate (() => { st.graph = 'decay'; st.eq = true; window.schedule(); });
        await drawn();
        await page.click ('.eqd [data-act="eqsolo"]');
        await drawn();
        assert.deepEqual (await solos(), [0]);
        await close();
        await drawn();
        assert.equal (await page.locator ('.eqd').count(), 0);
        assert.deepEqual (await solos(), [0, -1]);
        assert.deepEqual (errors, []);
    }
});

test ('The EQ is described as up to twelve bands, wherever its size is said', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.click ('[data-act="browse"]');
    await drawn();
    const said = await page.evaluate (() => ({ tool: document.querySelector ('.brw [data-act="eq"]').textContent,
                                               tips: TIPS.map (t => t.b + (t.alt ? ' ' + t.alt.b : '')).join (' ') }));
    assert.match (said.tool, /twelve bands/i);
    assert.doesNotMatch (said.tool + ' ' + said.tips, /\bsix bands\b/i);
    assert.deepEqual (errors, []);
});

test ('The report window\'s email field survives a redraw that replaces it', async () =>
{
    // A host recalling a session can change the look while the email is being typed; the
    // field is drawn anew and given the keyboard back, which an email-type field refuses.
    await page.goto ('about:blank');
    await open ('aperture');
    await page.click ('[data-act="browse"]');
    await drawn();
    await page.click ('.brw [data-act="report"]');
    await drawn();
    await page.click ('#rep-mail');
    await page.keyboard.type ('me@example.com');

    for (const ui of [{ skin: 'field' }, { skin: 'signal' }, { mode: 'stage' }, { view: 'section' }])
    {
        await page.focus ('#rep-mail');
        await fromPlugin ('state', { ui });
        await drawn();
        const field = await page.evaluate (() => { const f = document.getElementById ('rep-mail'); return { value: f.value, focused: document.activeElement === f, mode: f.inputMode }; });
        assert.deepEqual (field, { value: 'me@example.com', focused: true, mode: 'email' }, JSON.stringify (ui));
    }

    await page.keyboard.type ('!');
    assert.equal (await page.evaluate (() => st.repMail), 'me@example.com!');
    assert.deepEqual (errors, []);
});

test ('The tips\' spot keeps its veil and ring in a web view without color-mix()', async () =>
{
    // A declaration with var() is accepted when read and dropped whole when used if a function
    // in it is unknown, so a color-mix() outside @supports would take the veil with it.
    const css = fs.readFileSync (path.resolve (here, '../../source/ui/css/skins.css'), 'utf8').replace (/\/\*[\s\S]*?\*\//g, '');
    let bare = '';

    for (let at = 0; at < css.length;)
    {
        const found = css.indexOf ('@supports', at);
        const open = found < 0 ? -1 : css.indexOf ('{', found);

        if (found < 0 || ! /color-mix/.test (css.slice (found, open)))
        {
            bare += css.slice (at, found < 0 ? css.length : open + 1);
            at = found < 0 ? css.length : open + 1;
            continue;
        }

        bare += css.slice (at, found);
        let depth = 0, end = open;
        do depth += css[end] === '{' ? 1 : css[end] === '}' ? -1 : 0; while (depth > 0 && ++end < css.length);
        at = end + 1;
    }

    assert.doesNotMatch (bare, /color-mix\(/, 'color-mix() outside @supports');

    // The sheet as such a web view reads it: the spot still has its veil and ring.
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate ((text) =>
    {
        document.querySelector ('link[rel="stylesheet"]').remove();
        const style = document.createElement ('style');
        style.textContent = text.replace (/url\((?!['"]?(?:data:|https?:|\/))(['"]?)/g, 'url($1css/'); // the sheet's own paths, from the page
        document.head.appendChild (style);
    }, bare);
    await page.keyboard.press ('?');
    await drawn();
    const shadow = await page.evaluate (() => getComputedStyle (document.querySelector ('.tour-spot')).boxShadow);
    assert.match (shadow, /2000px.*1\.5px/, shadow);
    assert.deepEqual (errors, []);
});

/** Turns the wheel this many times, and waits for the page to have had it all: Playwright returns before
    WebKit has told the page, which may be told of several small turns as one. */
async function turn (dx, dy, times = 1)
{
    await page.evaluate ((all) =>
    {
        window.__turned = new Promise (done =>
        {
            let had = 0;
            const count = e => { had += Math.abs (e.deltaX) + Math.abs (e.deltaY); if (had > all - 0.5) { removeEventListener ('wheel', count, true); done (true); } };
            addEventListener ('wheel', count, true);
        });
    }, times * (Math.abs (dx) + Math.abs (dy)));

    for (let i = 0; i < times; ++i)
        await page.mouse.wheel (dx, dy);

    assert.ok (await page.evaluate (() => Promise.race ([window.__turned, new Promise (r => setTimeout (r, 5000))])), 'the page never had the wheel');
}

/** Points on screen over each visible control of kind sel (one per key), clear of any field inside it. */
const controlPoints = (sel, keyAttr) => page.evaluate (([sel, keyAttr]) =>
{
    const out = {};

    for (const el of document.querySelectorAll (sel))
    {
        const key = el.getAttribute (keyAttr), r = el.getBoundingClientRect();

        if (key in out || r.width === 0 || el.closest ('[role="dialog"],[inert]'))
            continue;

        // the first point, scanning from the middle out, where the control itself is hit
        for (let i = 0; i < 64 && ! (key in out); ++i)
        {
            const x = r.left + r.width * (0.5 + ((i % 8) - 3.5) / 9), y = r.top + r.height * (0.5 + (Math.floor (i / 8) - 3.5) / 9);
            const hit = document.elementFromPoint (x, y);

            if (hit && hit.closest (sel) === el && ! hit.closest ('input,button'))
                out[key] = { x, y };
        }
    }

    return out;
}, [sel, keyAttr]);

/** Taken minus let go, for each control the page has told the plugin about. */
const heldCount = () => page.evaluate (() =>
{
    const count = {};

    for (const [name, payload] of window.__sent)
        if (name === 'gesture')
            for (const id of payload.ids)
                count[id] = (count[id] || 0) + (payload.begin ? 1 : -1);

    return count;
});

test ('The mouse wheel or a trackpad changes every knob and slider, finely with Shift, in every look', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        const points = await controlPoints ('[data-knob]', 'data-knob');
        assert.equal (Object.keys (points).length, 7, look + ': the seven main controls, found ' + Object.keys (points));

        for (const [k, at] of Object.entries (points))
        {
            const value = () => page.evaluate (k => getV (st, k), k);
            await page.mouse.move (at.x, at.y);
            await page.evaluate (() => { window.__sent = []; });

            const v0 = await value();
            await turn (0, -100);
            await drawn();
            const v1 = await value();
            assert.ok (v1 > v0, look + ' ' + k + ': a wheel turned up raises it, ' + v0 + ' to ' + v1);

            await turn (0, 100);
            await drawn();
            const v2 = await value();
            assert.ok (v2 < v1, look + ' ' + k + ': a wheel turned down lowers it, ' + v1 + ' to ' + v2);

            // Shift: a finer step, but each notch still moves it
            await page.keyboard.down ('Shift');
            await turn (0, -100);
            await page.keyboard.up ('Shift');
            await drawn();
            const v3 = await value();
            assert.ok (v3 > v2 && v3 - v2 <= (v1 - v0) + 1e-9, look + ' ' + k + ': Shift turns it finely, ' + (v3 - v2) + ' against ' + (v1 - v0));

            // a trackpad's many small turns add up to a move
            const v4 = await value();
            await turn (0, -12, 10);
            await drawn();
            assert.ok (await value() > v4, look + ' ' + k + ': small trackpad turns add up');

            // the plugin heard the change, inside one gesture that ends once the wheel is still
            const sent = await page.evaluate (() => window.__sent.filter (([n]) => n === 'params').length);
            assert.ok (sent > 0, look + ' ' + k + ': the change reached the plugin');
            await page.waitForTimeout (450);
            const held = await heldCount();
            assert.ok (Object.keys (held).length > 0 && Object.values (held).every (n => n === 0), look + ' ' + k + ': held until the wheel stopped, then let go ' + JSON.stringify (held));
        }
    }

    assert.deepEqual (errors, []);
});

test ('The wheel changes a decay point and a value field, and leaves a list that scrolls to scroll', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');

    // the middle of the point: hovering a point redraws it
    const node = await page.evaluate (() => { const r = document.querySelector ('[data-node="2"]').getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; });
    const band = () => page.evaluate (() => curBands (st)[2]);
    const b0 = await band();
    await page.mouse.move (node.x, node.y);
    await turn (0, -100);
    await drawn();
    assert.ok (Math.abs ((await band()) - b0 - 0.1) < 1e-6, 'a notch raises the band by 0.1 s: ' + b0 + ' to ' + (await band()));

    // Stage shows values as fields only: the wheel changes them too
    await page.click ('[data-act="mode"][data-v="stage"]');
    await drawn();
    const field = await page.evaluate (() =>
    {
        const f = [...document.querySelectorAll ('input[data-type="pre"]')].find (e => e.getBoundingClientRect().width > 0);
        const r = f.getBoundingClientRect();
        return { x: r.left + r.width / 2, y: r.top + r.height / 2 };
    });
    const pre0 = await page.evaluate (() => st.pre);
    await page.mouse.move (field.x, field.y);
    await turn (0, -100);
    await drawn();
    assert.ok ((await page.evaluate (() => st.pre)) > pre0, 'the pre-delay field in Stage takes the wheel');

    // a field in a list that scrolls takes the wheel only once it has the keyboard
    const listed = await page.evaluate (() =>
    {
        const f = [...document.querySelectorAll ('input[data-type="size"]')].find (e => e.getBoundingClientRect().width > 0);
        const box = f.parentElement;
        box.style.overflowY = 'auto';
        box.style.maxHeight = '10px';
        box.style.height = '10px';
        box.insertAdjacentHTML ('beforeend', '<div style="height:200px"></div>');
        const r = f.getBoundingClientRect();
        return { x: r.left + r.width / 2, y: r.top + Math.min (r.height, 8) / 2 };
    });
    const size0 = await page.evaluate (() => st.size);
    await page.mouse.move (listed.x, listed.y);
    await turn (0, -100);
    assert.equal (await page.evaluate (() => st.size), size0, 'a field in a scrolling list leaves the wheel to the list');
    await page.waitForTimeout (450);
    assert.deepEqual (errors, []);
});

test ('Double-clicking a knob or slider opens its value to type, in every look', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        const points = await controlPoints ('[data-knob]', 'data-knob');

        for (const [k, at] of Object.entries (points))
        {
            await page.mouse.dblclick (at.x, at.y);
            await drawn();
            const typing = await page.evaluate (() =>
            {
                const a = document.activeElement;
                return a && a.matches ('input[data-type]') ? { type: a.getAttribute ('data-type'), all: a.selectionStart === 0 && a.selectionEnd === a.value.length } : null;
            });
            assert.deepEqual (typing, { type: k, all: true }, look + ' ' + k + ': its value takes the keyboard, selected');
            await page.keyboard.press ('Escape');
            await page.evaluate (() => document.activeElement && document.activeElement.blur());
        }
    }

    assert.deepEqual (errors, []);
});

test ('Bypass is beside A and B in every look, Studio and Stage, and is the plugin\'s bypass', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
        for (const mode of ['studio', 'stage'])
        {
            await page.goto ('about:blank');
            await open (look);

            if (mode === 'stage')
            {
                await page.click ('[data-act="mode"][data-v="stage"]');
                await drawn();
            }

            const where = look + ' ' + mode;
            const button = page.locator ('[data-act="bypass"]');
            assert.equal (await button.count(), 1, where + ': one Bypass button');
            const box = await page.evaluate (() =>
            {
                const b = document.querySelector ('[data-act="bypass"]'), r = b.getBoundingClientRect(), sc = document.querySelector ('.screen').getBoundingClientRect();
                return { inside: r.width > 0 && r.left >= sc.left && r.right <= sc.right + 0.5 && r.top >= sc.top && r.bottom <= sc.bottom + 0.5, text: b.textContent.trim() };
            });
            assert.ok (box.inside, where + ': the button is on the screen');
            assert.match (box.text, /^bypass$/i, where + ': it says Bypass');

            await page.evaluate (() => { window.__sent = []; });
            await button.click();
            await drawn();
            assert.equal (await button.getAttribute ('aria-pressed'), 'true', where + ': pressed');
            assert.ok (await page.evaluate (() => document.querySelector ('.screen').classList.contains ('bypassed')), where + ': the screen shows it');
            const sent = await sentWith ('params', 'bypass');
            assert.equal (sent.at (-1).bypass, 1, where + ': the plugin is told');

            // A and B leave it as it is, as they do Freeze
            await page.click ('[data-act="slot"][data-v="B"]');
            await drawn();
            assert.equal (await page.evaluate (() => st.bypass), true, where + ': B keeps Bypass on');

            // the host's own bypass switch is the same parameter
            await fromPlugin ('state', { params: { bypass: 0 }, ui: {} });
            await drawn();
            assert.equal (await page.locator ('[data-act="bypass"]').getAttribute ('aria-pressed'), 'false', where + ': the host turned it off');
        }

    assert.deepEqual (errors, []);
});

test ('Pre-delay syncs to the host tempo from the note button beside it, in every look, Studio and Stage', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        for (const mode of ['studio', 'stage'])
        {
            await open (look);
            await fromPlugin ('state', { params: { predelay: 140, predelaySync: 0, predelayNote: 0 }, ui: { bpm: 120 } });
            await drawn();

            if (mode === 'stage')
            {
                await page.click ('[data-act="mode"][data-v="stage"]');
                await drawn();
            }

            const where = look + ' ' + mode;
            const button = page.locator ('.psy').first();
            assert.ok (await button.isVisible(), where + ': no note button beside Pre-delay');
            await page.evaluate (() => { window.__sent = []; });
            await button.click();
            await drawn();

            // Of the notes at 120 BPM, a 1/16 (125 ms) is nearest 140 ms, by ratio (a 1/8T is 167 ms).
            const sent = await page.evaluate (() => Object.assign ({}, ...window.__sent.filter (m => m[0] === 'params').map (m => m[1])));
            assert.equal (sent.predelaySync, 1, where + ': sync not sent');
            assert.equal (sent.predelayNote, 6, where + ': sync should start on 1/16, the note nearest 140 ms');
            assert.equal (await page.locator ('input[data-type="pre"]').first().inputValue(), '1/16', where);
            assert.equal (await button.getAttribute ('aria-pressed'), 'true', where);

            // A note typed into the value, and milliseconds as the note nearest them
            for (const [typed, wanted] of [['1/8 dotted', 11], ['1/4T', 10], ['1/16.', 8], ['500 ms', 12], ['1/2', 15]])
            {
                const got = await page.evaluate (text =>
                {
                    const field = document.querySelector ('input[data-type="pre"]');
                    field.value = text;
                    field.dispatchEvent (new Event ('change', { bubbles: true }));
                    return st.preNote;
                }, typed);
                assert.equal (got, wanted, where + ': ' + JSON.stringify (typed));
            }

            // The host's tempo changes what the note lasts, which the control tells a screen reader
            await fromPlugin ('tempo', { bpm: 90 });
            await drawn();
            const valued = page.locator ('[data-knob="pre"][aria-valuetext], [data-knob="pre"] [aria-valuetext]');
            if (await valued.count() > 0)
                assert.match (await valued.first().getAttribute ('aria-valuetext'), /^1\/2, 1333 ms at 90 BPM$/, where);

            // Off again, it plays the milliseconds it had
            await button.click();
            await drawn();
            assert.match (await page.locator ('input[data-type="pre"]').first().inputValue(), /^140\sms$/, where);
            assert.deepEqual (errors, [], where);
        }
    }
});

test ('Your own IRs: a folder of files is searched, played from the list and shown whole in every look', async () =>
{
    const list = Array.from ({ length: 400 }, (_, i) => ({ id: 'f' + i, name: 'Hall ' + (i + 1) + '.wav', group: i < 5 ? 'Mine' : 'Mine/Long <b>folder</b> name ' + 'x'.repeat (90) }));
    const irs = (extra = {}) => fromPlugin ('irs', { list, folder: '/Volumes/Audio/' + 'deep/'.repeat (40), missing: false, reading: false, more: false, current: '', ...extra });

    await open ('anodised');
    for (const look of await page.evaluate (() => SKINS.map (s => s.id)))
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { window.__sent = []; });
        await page.$eval ('[data-act="browse"]', e => e.click());
        await page.click ('[data-act="irs"]');
        const sent = (name) => page.evaluate (n => window.__sent.filter (([m]) => m === n).map (([, p]) => p), name);
        assert.equal ((await sent ('irsOpen')).length, 1, look);
        assert.match (await page.textContent ('.irs .sce'), /Looking through/, look);
        await irs();
        await drawn();
        assert.equal (await page.locator ('.irr').count(), 300, look);
        assert.match (await page.textContent ('.irs .ct'), /first 300 of 400/, look);
        assert.equal (await page.locator ('.irs h3 b').count(), 0, 'a folder name is text');

        // What each shown file is, asked for once per list.
        const asked = await sent ('irsMeasure');
        assert.equal (asked.length, 1, look);
        assert.deepEqual ([asked[0].ids.length, asked[0].ids[0]], [300, 'f0'], look);
        await fromPlugin ('irsDetails', { list: [{ id: 'f0', decay: 2.34, kind: 'True surround' }, { id: 'f1', decay: 0, kind: 'SOFA' }, { id: 'f2', decay: 0, kind: '' }] });
        await drawn();
        assert.deepEqual (await page.$$eval ('.ird', l => l.slice (0, 4).map (e => e.textContent)), ['2.3 s, True surround', 'SOFA', 'Can\u2019t be read', ''], look);

        // Starred with the mouse, shown alone, and taken off with the keyboard.
        await page.click ('.irv[data-v="f1"]');
        await page.click ('[data-act="irsfavs"]');
        assert.deepEqual (await page.$$eval ('.irr', l => l.map (e => e.textContent)), ['Hall 2.wav'], look);
        assert.deepEqual ((await sent ('irsMeasure')).at (-1), { ids: ['f1'] }, look);
        await page.focus ('.irr');
        await page.keyboard.press ('Control+d');
        assert.deepEqual ((await sent ('prefs')).map (p => p.favourite), [{ id: 'ir-f1', on: true }, { id: 'ir-f1', on: false }], look);
        assert.match (await page.textContent ('.irs .sce'), /No favourites here yet/, look);
        await page.click ('[data-act="irsfavs"]');
        assert.equal (await page.locator ('.irr').count(), 300, look);

        // By length: every file is measured, and nothing moves until all of them are known.
        await page.click ('[data-act="irssort"]');
        assert.equal ((await sent ('irsMeasure')).at (-1).ids.length, 400, look);
        const first = () => page.$$eval ('.irr', l => l.slice (0, 3).map (e => e.textContent));
        await fromPlugin ('irsDetails', { list: [{ id: 'f9', decay: 0.4, kind: 'Mono' }] });
        await drawn();
        assert.deepEqual (await first(), ['Hall 1.wav', 'Hall 2.wav', 'Hall 3.wav'], look);
        assert.match (await page.textContent ('.irs .ct'), /Measuring to sort them: 4 of 400/, look);
        await fromPlugin ('irsDetails', { list: list.slice (3).map ((x, i) => ({ id: x.id, decay: x.id === 'f9' ? 0.4 : 9 - i / 100, kind: 'Mono' })) });
        await drawn();
        assert.deepEqual (await first(), ['Hall 10.wav', 'Hall 1.wav', 'Hall 400.wav'], look);
        assert.equal (await page.locator ('.irs h3').count(), 0, look + ': in order of length, not by folder');
        assert.match (await page.getAttribute ('.irr', 'title'), /^Hall 10\.wav, in Mine/, look);
        assert.match (await page.textContent ('.irs .ct'), /shortest 300 of 400/, look);
        await page.click ('[data-act="irssort"]');
        assert.deepEqual (await first(), ['Hall 1.wav', 'Hall 2.wav', 'Hall 3.wav'], look);
        await page.focus ('#irs-q');
        const box = await page.$eval ('.irs .cbox', e => { const r = e.getBoundingClientRect(); return { top: r.top, bottom: r.bottom, over: e.scrollWidth - e.clientWidth }; });
        assert.ok (box.top >= 0 && box.bottom <= 760 && box.over <= 0, look + JSON.stringify (box));

        // Typed into the field that has the keyboard; the arrows go on to the files.
        await page.keyboard.type ('hall 39');
        assert.deepEqual (await page.$$eval ('.irr', l => l.map (e => e.textContent)), ['Hall 39.wav', 'Hall 139.wav', 'Hall 239.wav', 'Hall 339.wav', ...Array.from ({ length: 10 }, (_, i) => 'Hall 39' + i + '.wav')], look);
        await page.keyboard.press ('ArrowDown');
        await page.keyboard.press ('ArrowDown');
        await page.keyboard.press ('Enter');
        assert.deepEqual (await sent ('irsLoad'), [{ id: 'f138' }], look);
        assert.equal (await page.evaluate (() => document.activeElement.textContent), 'Hall 139.wav', 'the keyboard stays on it');
        await page.keyboard.press ('ArrowUp');
        await page.keyboard.press ('ArrowUp');
        assert.equal (await page.evaluate (() => document.activeElement.id), 'irs-q');
        await page.keyboard.type ('zz');
        assert.match (await page.textContent ('.irs .sce'), /Nothing matches/, look);

        // Saving what is heard: one at a time, and the plugin says how it went.
        await page.click ('.irs [data-act="irssave"][data-v="true"]');
        assert.deepEqual (await sent ('irsSave'), [{ trueStereo: true }], look);
        assert.equal (await page.locator ('.irs [data-act="irssave"]:disabled').count(), 2, look);
        await irs ({ saving: false, said: 'Saved in /Exports.', failed: false });
        await drawn();
        assert.equal (await page.locator ('.irs [data-act="irssave"]:disabled').count(), 0, look);
        assert.match (await page.textContent ('.irs [role="status"]'), /Saved in/, look);

        await irs ({ list: [], missing: true });
        await drawn();
        assert.match (await page.textContent ('.irs .ct'), /Saved in|isn.t there now/);

        // A split one is a row like any other, and starred, measured and played as one.
        await page.evaluate (() => { st.irsQ = ''; st.irsMsg = ''; });
        await irs ({ list: [{ id: 'f0', name: 'Barn.wav', group: 'Mine' }, { id: 'f1', name: 'Hall L+R.wav', group: 'Mine' }], current: 'f1' });
        await drawn();
        assert.equal (await page.textContent ('.irs .ct'), '2 IRs', look);
        await page.click ('.irr[data-v="f1"]');
        assert.deepEqual ((await sent ('irsLoad')).at (-1), { id: 'f1' }, look);
        await page.keyboard.press ('Escape');
        assert.equal (await page.locator ('.irs').count(), 0);
        assert.deepEqual (errors, [], look);
    }
});

/* An impulse response of the person's own plays: what the plugin says of it, and of its picture. */
const playOwn = (ir = {}) => fromPlugin ('state', { ui: { spaceId: 'user', ir: { id: 'f1', name: 'Hall far', ch: 2, rate: 48000, W: 20, D: 30, H: 10, bands: [2, 2, 2, 2, 2, 2, 2, 2], ...ir } } });

/* Drops files on the window, of these sizes in bytes, or pictures of these sizes in pixels; the
   left half of a picture is red and the right half blue. */
const dropOn = (files) => page.evaluate (async files =>
{
    const data = new DataTransfer();

    for (const { name, bytes, width, height } of files)
    {
        let content = new Uint8Array (bytes ?? 0);

        if (width)
        {
            const canvas = Object.assign (document.createElement ('canvas'), { width, height }), g = canvas.getContext ('2d');
            g.fillStyle = '#c02020';
            g.fillRect (0, 0, width / 2, height);
            g.fillStyle = '#2020c0';
            g.fillRect (width / 2, 0, width / 2, height);
            content = await new Promise (r => canvas.toBlob (r, 'image/png'));
        }

        data.items.add (new File ([content], name));
    }

    for (const type of ['dragenter', 'drop'])
    {
        document.querySelector ('#live .screen').dispatchEvent (new DragEvent (type, { bubbles: true, cancelable: true, dataTransfer: data }));
        window.__veil = type === 'dragenter' ? document.getElementById ('drop').textContent.trim() : window.__veil;
    }
}, files);

/* The pictures the page has sent the plugin for an impulse response: whose, how large, and the
   colours a quarter from their left and right. */
const picturesSent = () => page.evaluate (async () => Promise.all (window.__sent.filter (([n, p]) => n === 'irsPicture' && p.jpeg).map (async ([, p]) =>
{
    const image = new Image();
    image.src = 'data:image/jpeg;base64,' + p.jpeg;
    await image.decode();
    const canvas = Object.assign (document.createElement ('canvas'), { width: image.width, height: image.height }), g = canvas.getContext ('2d');
    g.drawImage (image, 0, 0);
    const at = x => { const [r, , b] = g.getImageData (image.width * x | 0, image.height / 2 | 0, 1, 1).data; return r > 2 * b ? 'red' : b > 2 * r ? 'blue' : 'neither'; };
    return { id: p.id, width: image.width, height: image.height, colours: [at (0.25), at (0.75)] };
})));

test ('An impulse response of your own shows the picture beside it, and its window changes or removes that', async () =>
{
    const src = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==';
    const long = 'Westwerk of the abbey church ' + 'with every door open '.repeat (6);
    await open ('anodised');

    for (const look of await page.evaluate (() => SKINS.map (s => s.id)))
        for (const mode of ['studio', 'stage'])
        {
            const where = look + ' ' + mode;
            await page.goto ('about:blank');
            await open (look);
            await page.evaluate (m => { st.mode = m; window.schedule(); window.__sent = []; }, mode);
            const drawnAs = () => page.$$eval ('#live .phi:not(.ph-old)', l => l.map (e => getComputedStyle (e).backgroundImage).filter (b => b.includes ('user.jpg') || b.includes ('data:')).map (b => b.includes ('data:') ? 'own' : 'none'));
            const row = () => page.$eval ('.irp', e => [e.querySelector ('b').textContent, e.querySelector ('small').textContent, ...Array.from (e.querySelectorAll ('button'), b => b.textContent)]);
            const asked = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'irsPicture').map (([, p]) => p));

            // Without a picture it has the one every such file has.
            await playOwn();
            await drawn();
            const none = await drawnAs();
            assert.ok ((none.length > 0 || /^(section|signal) stage$/.test (where)) && none.every (x => x === 'none'), where + ': ' + none); // these two draw none

            await playOwn ({ picture: { src, name: 'Hall far.jpg', own: true } });
            await drawn();
            const own = await drawnAs();
            assert.ok (own.length === none.length && own.every (x => x === 'own'), where + ': ' + own);

            // An address that isn't the plugin's own draws nothing.
            await playOwn ({ picture: { src: 'https://example.com/x.jpg', name: 'x.jpg', own: true } });
            await drawn();
            assert.ok ((await drawnAs()).every (x => x === 'none'), where);

            if (mode === 'stage')
                continue;

            // Its window says what it has, whole on the screen with the longest names.
            await playOwn();
            await page.$eval ('[data-act="browse"]', e => e.click());
            await page.click ('[data-act="irs"]');
            await fromPlugin ('irs', { list: Array.from ({ length: 40 }, (_, i) => ({ id: 'f' + i, name: 'Hall ' + i + '.wav', group: 'Mine' })), folder: '/Volumes/Audio', missing: false, reading: false, more: false, current: 'f1' });
            await drawn();
            assert.deepEqual (await row(), ['Picture of Hall far', 'None of its own yet. You can drop one here.', 'Add a picture\u2026'], where);
            await page.click ('.irs [data-act="irspic"]');
            assert.deepEqual (await asked(), [{ id: 'f1', choose: true }], where);

            await playOwn ({ picture: { src, name: 'the nave.jpg', own: false } });
            await drawn();
            assert.deepEqual (await row(), ['Picture of Hall far', 'the nave.jpg, from its folder', 'Change picture\u2026'], where);

            await playOwn ({ name: long, picture: { src, name: long + '.jpg', own: true } });
            await drawn();
            assert.deepEqual ((await row()).slice (1), [long + '.jpg', 'Change picture\u2026', 'Remove'], where);
            const fits = await page.$eval ('.irs .cbox', e =>
            {
                const box = e.getBoundingClientRect(), inside = Array.from (e.querySelectorAll ('.irp *'), x => x.getBoundingClientRect());
                return box.top >= 0 && box.bottom <= 760 && e.scrollWidth <= e.clientWidth && inside.every (r => r.left >= box.left && r.right <= box.right && r.width > 20)
                    && Array.from (e.querySelectorAll ('.irp button')).every (b => b.scrollWidth <= b.clientWidth) && e.querySelector ('.scl').clientHeight > 180;
            });
            assert.ok (fits, where);

            // Removed with the keyboard, which stays in the window, and what became of it is said.
            await page.focus ('.irs [data-act="irspicoff"]');
            await page.keyboard.press ('Enter');
            assert.deepEqual ((await asked()).at (-1), { id: 'f1', remove: true }, where);
            await fromPlugin ('irs', { list: [], folder: '', missing: false, reading: false, more: false, current: 'f1', said: 'Hall far.jpg is in the bin.', failed: false });
            await playOwn();
            await drawn();
            assert.equal (await page.textContent ('.irs [role="status"]'), 'Hall far.jpg is in the bin.', where);
            assert.ok (await page.evaluate (() => !! document.activeElement.closest ('.irs')), where);

            // A missing one has no picture to ask for, nor has another space.
            await playOwn ({ missing: true });
            await drawn();
            assert.equal (await page.locator ('.irp').count(), 0, where);
            await fromPlugin ('state', { ui: { spaceId: 'modelled-hall' } });
            await drawn();
            assert.equal (await page.locator ('.irp').count(), 0, where);
            assert.deepEqual (errors, [], where);
        }
});

test ('A photograph dropped on the window of your own IRs, or with one, becomes its picture', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const sent = (name) => page.evaluate (n => window.__sent.filter (([m]) => m === n).map (([, p]) => p), name);
    const until = async (check, what) => { for (let i = 0; i < 200; ++i) { if (await check()) return; await page.waitForTimeout (20); } assert.fail (what); };
    await page.evaluate (() => { window.__sent = []; });

    // With the window closed it describes a room, as ever.
    await playOwn();
    await dropOn ([{ name: 'nave.png', width: 300, height: 200 }]);
    assert.equal (await page.evaluate (() => window.__veil), 'Drop an impulse response or a preset to load it');
    await until (async () => (await sent ('describePhoto')).length === 1, 'described');
    assert.deepEqual (await picturesSent(), []);

    // On the window it is the picture of the one that plays: as it is, or no larger than needed.
    await page.$eval ('[data-act="browse"]', e => e.click());
    await page.click ('[data-act="irs"]');
    await dropOn ([{ name: 'nave.PNG', width: 300, height: 200 }]);
    assert.match (await page.evaluate (() => window.__veil), /^Drop a picture for the space that plays/);
    await until (async () => (await sent ('irsPicture')).length === 1, 'sent');
    await dropOn ([{ name: 'wide.png', width: 4000, height: 1000 }]);
    await until (async () => (await sent ('irsPicture')).length === 2, 'the wide one');
    assert.deepEqual (await picturesSent(), [{ id: 'f1', width: 300, height: 200, colours: ['red', 'blue'] }, { id: 'f1', width: 1920, height: 480, colours: ['red', 'blue'] }]);
    assert.equal ((await sent ('describePhoto')).length, 1);

    // One that is no picture is said there.
    await dropOn ([{ name: 'broken.jpg', bytes: 50 }]);
    await until (async () => /broken\.jpg couldn.t be read as a picture/.test (await page.textContent ('.irs [role="status"]')), 'said');
    assert.equal (await page.locator ('.irs .ct.err').count(), 1);

    // Dropped with an impulse response, it is for that one, once it plays.
    const together = [{ name: 'Barn.wav', bytes: 5000 }, { name: 'barn door.png', width: 200, height: 300 }];
    await page.evaluate (() => { st.irs = false; window.__sent = []; window.schedule(); });
    await dropOn (together);
    await until (async () => (await sent ('dropIr')).some (p => p.stage === 'end'), 'the file');
    const drop = (await sent ('dropIr'))[0].id;
    await fromPlugin ('dropRead', { drop: drop + 1, name: 'Other.wav', error: '', plays: true, id: 'f8' }); // of an earlier drop
    await page.waitForTimeout (100);
    assert.deepEqual (await picturesSent(), []);
    await fromPlugin ('dropRead', { drop, name: 'Barn.wav', error: '', plays: true, id: 'f9' });
    await until (async () => (await sent ('irsPicture')).length === 1, 'its picture');
    assert.deepEqual (await picturesSent(), [{ id: 'f9', width: 200, height: 300, colours: ['red', 'blue'] }]);
    await fromPlugin ('dropRead', { drop, name: 'Barn.wav', error: '', plays: true, id: 'f9' });
    await page.waitForTimeout (100);
    assert.equal ((await sent ('irsPicture')).length, 1, 'once');

    // Not for one that can't be read, or that something chosen since has left without a use.
    for (const read of [{ error: 'Barn.wav is empty.', plays: false, id: '' }, { error: '', plays: false, id: '' }])
    {
        await page.evaluate (() => { window.__sent = []; });
        await dropOn (together);
        await until (async () => (await sent ('dropIr')).some (p => p.stage === 'end'), 'the file');
        await fromPlugin ('dropRead', { drop: (await sent ('dropIr'))[0].id, name: 'Barn.wav', ...read });
        await page.waitForTimeout (100);
        assert.deepEqual (await sent ('irsPicture'), []);
    }

    // With the window closed, a picture that couldn't be kept is said on the main display.
    await fromPlugin ('irs', { list: [], folder: '', missing: false, reading: false, more: false, current: 'f9', said: '<Barn>.jpg couldn\'t be saved.', failed: true });
    await drawn();
    assert.match (await page.textContent ('#live .screen'), /<Barn>\.jpg couldn't be saved\./);

    // A web view without createImageBitmap reads them too.
    await page.evaluate (() => { window.createImageBitmap = undefined; window.__sent = []; st.irs = true; window.schedule(); });
    await playOwn();
    await dropOn ([{ name: 'nave.png', width: 300, height: 200 }]);
    await until (async () => (await sent ('irsPicture')).length === 1, 'the old way');
    assert.deepEqual (await picturesSent(), [{ id: 'f1', width: 300, height: 200, colours: ['red', 'blue'] }]);
    await page.evaluate (() => { st.irs = false; window.schedule(); });
    await dropOn ([{ name: 'nave.png', width: 300, height: 200 }]);
    await until (async () => (await sent ('describePhoto')).length === 1, 'described');
    assert.equal ((await sent ('describePhoto'))[0].rgb.length, 224 * 224 * 4);
    assert.deepEqual (errors, []);
});

test ('Favourites: a starred space is kept by the plugin, filtered to, and starred from the keyboard', async () =>
{
    for (const look of ['aperture', 'folio', 'signal', 'contact'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.favs = ['modelled-hall', 'gone-since']; window.__sent = []; });
        await page.$eval ('[data-act="browse"]', e => e.click());
        const names = () => page.$$eval ('[data-act="pick"] b', els => els.map (e => e.textContent));
        const sent = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'prefs').map (([, p]) => p.favourite));
        const hall = await page.evaluate (() => SPACES.find (s => s.id === 'modelled-hall').name);
        assert.equal (await page.textContent ('[data-act="brwkind"][data-v="fav"] em'), '1', look);

        // Star another, then show only the stars.
        const other = await page.evaluate (() => SPACES.findIndex (s => s.id === 'modelled-chapel'));
        await page.click ('[data-act="brwfav"][data-v="' + other + '"]');
        assert.equal (await page.getAttribute ('[data-act="brwfav"][data-v="' + other + '"]', 'aria-pressed'), 'true');
        assert.deepEqual (await sent(), [{ id: 'modelled-chapel', on: true }]);
        await page.click ('[data-act="brwkind"][data-v="fav"]');
        assert.equal ((await names()).length, 2, look);

        // The keyboard takes the highlighted one off, from the search field.
        await page.focus ('#brw-q');
        await page.keyboard.press ('Control+d');
        assert.deepEqual ((await sent()).at (-1), { id: 'modelled-hall', on: false });
        assert.ok (! (await names()).includes (hall));
        await page.keyboard.press ('Control+d');
        assert.match (await page.textContent ('.brw-empty'), /Nothing of this kind|No favourites yet/, 'the last star gone');
        await page.keyboard.press ('Control+d'); // nothing highlighted
        await page.evaluate (() => { st.favs = []; window.schedule(); });
        await drawn();
        assert.match (await page.textContent ('.brw-empty'), /No favourites yet/, look);
        assert.equal (await page.$$eval ('.brw-kinds:not(.brw-words) button', l => new Set (l.map (e => e.getBoundingClientRect().top)).size), 1, look + ': the kinds on one line');
        assert.equal ((await sent()).length, 3);

        const box = await page.$eval ('.brw .cbox', e => { const r = e.getBoundingClientRect(); return { top: r.top, bottom: r.bottom, over: e.scrollWidth - e.clientWidth }; });
        assert.ok (box.top >= 0 && box.bottom <= 760 && box.over <= 0, look + JSON.stringify (box));
        assert.deepEqual (errors, [], look);
    }
});

test ('Recent: the spaces used lately, asked of the plugin each time Spaces opens, the latest first', async () =>
{
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        // With a file of their own loaded there is one kind more.
        await fromPlugin ('state', { ui: { ir: { name: 'Barn', W: 14, D: 22, H: 9, ch: 2, rate: 48000, bands: [2, 2, 2, 2, 2, 2, 2, 2] }, spaceId: 'modelled-hall' } });
        await drawn();
        const names = () => page.$$eval ('[data-act="pick"] b', els => els.map (e => e.textContent));
        const asked = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'recent').length);
        const nameOf = id => page.evaluate (i => SPACES.find (s => s.id === i).name, id);
        const chip = '[data-act="brwkind"][data-v="recent"]';
        const [hall, chapel, plate] = [await nameOf ('modelled-hall'), await nameOf ('modelled-chapel'), await nameOf ('algorithm-plate')];

        await page.evaluate (() => { window.__sent = []; });
        await page.$eval ('[data-act="browse"]', e => e.click());
        assert.equal (await asked(), 1, look);
        await page.click (chip);
        assert.match (await page.textContent ('.brw-empty'), /^No recent spaces yet\. The ones you use are listed here/, look);

        // One this copy doesn't have is left out. The keyboard starts on the space that plays.
        await fromPlugin ('recent', ['modelled-chapel', 'gone-since', 'algorithm-plate', 'modelled-hall', 7, 'user']);
        await drawn();
        assert.deepEqual (await names(), [chapel, plate, hall], look);
        assert.equal (await page.textContent (chip + ' em'), '3', look);
        assert.equal (await page.textContent ('.brw-row.key [data-act="pick"] b'), hall, look);
        assert.equal (await page.textContent ('.brw-hd span'), 'Latest first', look);

        // A heading orders them as it does the rest, and then lets go.
        await page.click ('[data-act="brwsort"][data-v="rt"]');
        assert.deepEqual (await names(), [plate, hall, chapel], look);
        assert.equal (await page.textContent ('.brw-hd span'), 'Space', look);
        await page.click ('[data-act="brwsort"][data-v="rt"]');
        await page.click ('[data-act="brwsort"][data-v="rt"]');
        assert.deepEqual (await names(), [chapel, plate, hall], look);

        // The search looks through them.
        await page.fill ('#brw-q', 'plate');
        await drawn();
        assert.deepEqual (await names(), [plate], look);

        // Picked, it plays; opened again, the browser asks again, as another window may have added one.
        await page.focus ('#brw-q');
        await page.keyboard.press ('Enter');
        assert.equal (await page.evaluate (() => SPACES[st.sp].id), 'algorithm-plate', look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        assert.equal (await asked(), 2, look);
        await fromPlugin ('recent', ['algorithm-plate', 'modelled-chapel']);
        await drawn();
        assert.deepEqual (await names(), [plate, chapel], look);

        // Anything but a list changes nothing.
        await fromPlugin ('recent', { list: [] });
        await drawn();
        assert.equal ((await names()).length, 2, look);

        // With the whole library, a full list and every space starred, the kinds are on one line.
        await page.evaluate (ids => { st.favs = ids; }, library.map (s => s.id));
        await fromPlugin ('library', library);
        await fromPlugin ('recent', library.slice (0, 20).map (s => s.id));
        await drawn();
        assert.equal (await page.textContent (chip + ' em'), '20', look);
        const kinds = await page.$$eval ('.brw-kinds:not(.brw-words) button', l => l.map (e => ({ kind: e.dataset.v, top: e.getBoundingClientRect().top })));
        assert.equal (kinds.length, 12, look);
        assert.equal (new Set (kinds.map (k => k.top)).size, 1, look + ': the kinds on one line');

        // Another kind's list starts at its first row, however far down the last one was.
        await page.$eval ('.brw-list', l => { l.scrollTop = l.scrollHeight; });
        await page.click ('[data-act="brwkind"][data-v="hall"]');
        assert.equal (await page.$eval ('.brw-list', l => l.scrollTop), 0, look);
        assert.deepEqual (errors, [], look);
    }
});

test ('A word that describes a space lists the others it fits, in every look', async () =>
{
    const library = ['library.json', 'newer.json'].flatMap (name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8')));
    const word = id => '[data-act="brwword"][data-v="' + id + '"]';
    const listed = () => page.evaluate (() => browseResults (st).rows.map (r => r.sp.id));
    const pressed = () => page.$$eval ('.brw-words [aria-pressed="true"]', l => l.map (e => e.dataset.v));
    const count = async id => Number (await page.textContent (word (id) + ' em'));

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('library', library);
        await page.evaluate (() => { st.sp = SPACES.findIndex (x => x.id === 'york-minster'); window.schedule(); });
        await drawn();
        await page.$eval ('[data-act="browse"]', e => e.click());
        await drawn();
        const all = (await listed()).length;

        // They fit on one line, each says what it means, and those of the space that plays are marked.
        const words = await page.$$eval ('.brw-words button', l => l.map (e => ({ id: e.dataset.v, top: e.getBoundingClientRect().top, says: e.title, dot: e.classList.contains ('me') })));
        assert.equal (words.length, 13, look);
        assert.equal (new Set (words.map (w => w.top)).size, 1, look + ': the words on one line');
        assert.deepEqual (words.filter (w => w.dot).map (w => w.id), ['long', 'dark', 'big', 'stone'], look);
        assert.ok (words.every (w => w.says.length > 10 && w.says.includes ('York Minster') === w.dot), look);

        // The search says what it takes, whole, in the widest letters too.
        assert.ok (await page.$eval ('#brw-q', e => { const c = document.createElement ('canvas').getContext ('2d'), s = getComputedStyle (e); c.font = s.fontSize + ' ' + s.fontFamily;
                                                      return c.measureText (e.placeholder).width <= e.clientWidth - 24; }), look + ': the hint in the search is cut off');

        // A click lists as many as the word said, all of them so; a second word narrows them.
        const stone = await count ('stone');
        await page.click (word ('stone'));
        await drawn();
        assert.equal ((await listed()).length, stone, look);
        assert.ok (stone > 5 && stone < all && (await listed()).includes ('york-minster'), look);
        const both = await count ('dark');
        await page.click (word ('dark'));
        await drawn();
        assert.equal ((await listed()).length, both, look);
        assert.ok (both > 0 && both < stone, look);

        // Bright takes the place of Dark, as nothing is both.
        await page.click (word ('bright'));
        await drawn();
        assert.deepEqual (await pressed(), ['bright', 'stone'], look);

        // With a kind and typing they narrow together, and a word that would leave nothing can't be clicked.
        await page.click (word ('bright'));
        await page.click ('[data-act="brwkind"][data-v="chapel"]');
        await drawn();
        assert.deepEqual (await page.evaluate (() => [...new Set (browseResults (st).rows.map (r => r.sp.kind))]), ['chapel'], look);
        assert.equal (await count ('metal'), 0, look);
        assert.ok (await page.$eval (word ('metal'), e => e.disabled), look);

        // Show every space, from an empty list, takes them all off.
        await page.fill ('#brw-q', 'nowhere at all');
        await drawn();
        await page.click ('[data-act="brwclear"]');
        await drawn();
        assert.deepEqual (await pressed(), [], look);
        assert.equal ((await listed()).length, all, look);
        assert.deepEqual (errors, [], look);
    }

    // Typed, they do the same, and a space published later or a file of your own has them too.
    const by = (q, w) => page.evaluate (([a, b]) => browseResults ({ brwQ: a, brwWords: b }).rows.map (r => r.sp.id), [q, w]);
    assert.deepEqual (await by ('dark stone', []), await by ('', ['dark', 'stone']));
    assert.deepEqual (await page.evaluate (() => ['York Minster', 'Plate'].map (n => wordsOf (SPACES.find (s => s.name === n)))), [['long', 'dark', 'big', 'stone'], ['bright', 'metal']]);
    assert.deepEqual (await page.evaluate (() => wordsOf ({ name: 'My oak room', place: '', mat: '', bands: [0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.45], W: 5, D: 6, H: 3 })), ['short', 'bright', 'small', 'wood']);
    assert.deepEqual (await page.evaluate (() => wordsOf ({ name: 'Ironstone Boardsley', place: '', mat: '', bands: [20, 2, 1.5, 1.5, 1.5, 1.2, 1, 0.8], W: 10, D: 10, H: 10 })), []);
});

/** What the plugin has been asked for since window.__sent was emptied, in order: a space, or the test sound. */
const listenedFor = () => page.evaluate (() => window.__sent.flatMap (([n, p]) => n === 'ui' && p.spaceId ? [p.spaceId]
                                                                                 : n === 'listen' ? [p.sound ? p.sound + (p.again ? ', on and on' : '') : 'stop'] : []));

/** The button that plays the test sound through a space, in the list of the Spaces window. */
const playOf = async id => '.brw [data-act="brwplay"][data-v="' + await page.evaluate (i => SPACES.findIndex (s => s.id === i), id) + '"]';

test ('A space is heard from its row in Spaces, or from the button beside the arrows, in every look', async () =>
{
    const forget = () => page.evaluate (() => { window.__sent = []; }), pressed = selector => page.getAttribute (selector, 'aria-pressed');
    const says = async state => { await fromPlugin ('listening', state); await drawn(); };
    const main = '#live [data-act="listen"]';

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        const hall = await playOf ('modelled-hall'), chapel = await playOf ('modelled-chapel');

        // The space goes first, so the plugin knows which one the sound waits for. The window
        // stays, and the keyboard goes back to its search.
        await forget();
        await page.click (chapel);
        assert.deepEqual (await listenedFor(), ['modelled-chapel', 'drums'], look);
        assert.equal (await page.evaluate (() => SPACES[st.sp].id), 'modelled-chapel', look);
        assert.equal (await pressed (chapel), 'true', look);
        await drawn();
        assert.equal (await page.evaluate (() => document.activeElement.id), 'brw-q', look);
        assert.equal (await page.$eval ('.brw-row.key [data-act="brwplay"]', e => e.dataset.v), await page.$eval (chapel, e => e.dataset.v), look);

        // Heard once, it's offered again when the plugin says it has ended.
        await says ({ state: 'playing', again: false });
        assert.equal (await pressed (chapel), 'true', look);
        await says ({ state: 'off', again: false });
        assert.equal (await pressed (chapel), 'false', look);

        // The space that plays already is heard as it has been set.
        await page.evaluate (() => { st.size = 130; window.schedule(); });
        await drawn();
        await forget();
        await page.click (chapel);
        assert.deepEqual (await listenedFor(), ['drums'], look);
        assert.equal (await page.evaluate (() => st.size), 130, look);

        // Pressed while it sounds, it stops.
        await says ({ state: 'playing', again: false });
        await forget();
        await page.click (chapel);
        assert.deepEqual (await listenedFor(), ['stop'], look);
        assert.equal (await pressed (chapel), 'false', look);
        await page.keyboard.press ('Escape');
        await drawn();

        // The button beside the arrows goes on until it's stopped, in both views, and is as large as they are.
        for (const mode of ['stage', 'studio'])
        {
            await page.evaluate (m => { st.mode = m; window.schedule(); }, mode);
            await drawn();
            const sizes = await page.evaluate (() => ['prev', 'listen', 'next'].map (a => { const r = document.querySelector ('#live [data-act="' + a + '"]').getBoundingClientRect(); return Math.round (r.width) + ' x ' + Math.round (r.height); }));
            assert.equal (new Set (sizes).size, 1, look + ', ' + mode + ': ' + sizes.join (', '));
            assert.ok (sizes[0].split (' x ').every (v => +v >= 22), look + ', ' + mode + ': ' + sizes[0]);

            await forget();
            await page.click (main);
            assert.deepEqual (await listenedFor(), ['drums, on and on'], look + ', ' + mode);
            assert.equal (await pressed (main), 'true', look + ', ' + mode);
            await says ({ state: 'playing', again: true });
            await page.click (main);
            assert.deepEqual ((await listenedFor()).slice (1), ['stop'], look + ', ' + mode);
            assert.equal (await pressed (main), 'false', look + ', ' + mode);
        }

        // While it goes on, going through the rows goes on too.
        await page.click (main);
        await says ({ state: 'playing', again: true });
        await page.$eval ('[data-act="browse"]', e => e.click());
        await forget();
        await page.click (hall);
        assert.deepEqual (await listenedFor(), ['modelled-hall', 'drums, on and on'], look);
        assert.deepEqual ([await pressed (hall), await pressed (chapel)], ['true', 'false'], look);

        // The DAW starting to play ends it.
        await says ({ state: 'off', again: true });
        assert.equal (await pressed (hall), 'false', look);
        assert.deepEqual (errors, [], look);
    }
});

test ('A file of your own is heard from its row, and presets while they are gone through, in every look', async () =>
{
    const asked = () => page.evaluate (() => window.__sent.flatMap (([n, p]) => n === 'irsLoad' ? [p.id] : n === 'listen' ? [p.sound ? p.sound + (p.again ? ', on and on' : '') : 'stop'] : []));
    const forget = () => page.evaluate (() => { window.__sent = []; });
    const says = async state => { await fromPlugin ('listening', state); await drawn(); };
    const row = id => '.irs [data-act="irsplay"][data-v="' + id + '"]', pressed = selector => page.getAttribute (selector, 'aria-pressed');
    const list = ['Hall.wav', 'Barn.wav', 'Attic <b>.wav'].map ((name, i) => ({ id: 'f' + i, name, group: 'Mine' }));
    let event = 100;
    const loaded = async (id, error = '') =>
    {
        await fromPlugin ('state', { ui: { ...(error ? {} : { spaceId: 'user', ir: { id, name: id, ch: 2, rate: 48000, W: 20, D: 30, H: 10, bands: [2, 2, 2, 2, 2, 2, 2, 2] } }), irEvent: ++event, irError: error } });
        await drawn();
    };

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('state', { ui: { irEvent: event } });
        await page.evaluate (() => { st.irs = true; window.schedule(); });
        await fromPlugin ('irs', { list, folder: '/IRs', missing: false, reading: false, more: false, current: '' });
        await drawn();

        // The file goes first, so the plugin knows what the sound waits for.
        await forget();
        await page.click (row ('f1'));
        assert.deepEqual (await asked(), ['f1', 'drums'], look);
        assert.deepEqual ([await pressed (row ('f0')), await pressed (row ('f1'))], ['false', 'true'], look);
        await loaded ('f1');
        await says ({ state: 'playing', again: false });
        assert.equal (await pressed (row ('f1')), 'true', look);

        // Pressed while it sounds, it stops; pressed again, the file needn't be read again.
        await forget();
        await page.click (row ('f1'));
        assert.equal (await pressed (row ('f1')), 'false', look);
        await page.click (row ('f1'));
        assert.deepEqual (await asked(), ['stop', 'drums'], look);

        // The keyboard does the same. A file that can't be read isn't the one that plays.
        await page.focus ('.irr[data-v="f1"]');
        await page.keyboard.press ('ArrowDown');
        await forget();
        await page.keyboard.press ('Control+Enter');
        assert.equal (await page.evaluate (() => document.activeElement.textContent), 'Attic <b>.wav', look);
        assert.deepEqual (await asked(), ['f2', 'drums'], look);
        await loaded ('f2', 'It isn\u2019t a sound file.');
        await says ({ state: 'off', again: false });
        assert.deepEqual ([await pressed (row ('f1')), await pressed (row ('f2'))], ['false', 'false'], look);
        assert.match (await page.textContent ('.irs [role="status"]'), /isn.t a sound file/, look);

        // Why nothing is heard is said here, and forgotten at the next try.
        await page.click (row ('f1'));
        await says ({ state: 'stopped', again: false });
        assert.match (await page.textContent ('.irs [role="status"]'), /^Your DAW is resting\./, look);
        await page.click (row ('f1'));
        assert.doesNotMatch (await page.textContent ('.irs [role="status"]'), /resting/, look);

        const place = await page.evaluate (() => { const b = document.querySelector ('.irs .irl').getBoundingClientRect(), n = document.querySelector ('.irs .irr').getBoundingClientRect(), l = document.querySelector ('.irs .scl');
                                                   return { w: b.width, h: b.height, over: b.right - n.left, wide: l.scrollWidth - l.clientWidth }; });
        assert.ok (place.w >= 24 && place.h >= 24 && place.over <= 0.5 && place.wide <= 0, look + JSON.stringify (place));
        await says ({ state: 'off', again: false });

        // In Presets it goes on until it's stopped, whichever is loaded meanwhile.
        await page.evaluate (() => { st.irs = false; st.prs = true; window.schedule(); });
        await fromPlugin ('presets', { list: [{ name: 'One', space: 'Hall' }, { name: 'Two', space: 'Plate' }], ready: [] });
        await drawn();
        const play = '.prs [data-act="listen"]';
        await forget();
        await page.click (play);
        await says ({ state: 'playing', again: true });
        await page.click ('.prs [data-act="prsload"][data-v="Two"]');
        assert.deepEqual (await asked(), ['drums, on and on'], look);
        assert.equal (await pressed (play), 'true', look);
        const [b, q] = await page.evaluate (() => ['.prs .prl', '#prs-q', '.prs .cbox'].map (s => { const r = document.querySelector (s).getBoundingClientRect(); return [r.left, r.right, r.width, r.height]; }));
        assert.ok (b[2] >= 24 && b[3] >= 24 && b[0] >= q[1], look + JSON.stringify ([b, q]));
        await page.click (play);
        assert.deepEqual ((await asked()).at (-1), 'stop', look);
        await page.click (play);
        await says ({ state: 'stopped', again: true });
        assert.match (await page.textContent ('.prs [role="status"]'), /^Your DAW is resting\./, look);
        assert.deepEqual (errors, [], look);
    }
});

test ('The test sound says why it can\'t be heard, and the one chosen is kept', async () =>
{
    const kept = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'prefs').map (([, p]) => p));
    const forget = () => page.evaluate (() => { window.__sent = []; });
    const says = async state => { await fromPlugin ('listening', state); await drawn(); };
    const head = () => page.textContent ('.brw .brw-n');
    const resting = 'Your DAW is resting. It runs no audio through Drenched while it\u2019s stopped. Press play in it, then try again.';

    for (const look of ['aperture', 'signal', 'folio'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        const chapel = await playOf ('modelled-chapel');

        // A host that runs no audio while it's stopped: said in the window, where the button is, and aloud.
        await page.click (chapel);
        await says ({ state: 'stopped', again: false });
        assert.equal (await head(), resting, look);
        assert.equal (await page.textContent ('#say-err'), resting, look);
        assert.equal (await page.getAttribute (chapel, 'aria-pressed'), 'false', look);
        const fits = await page.$eval ('.brw .brw-n', e => e.scrollHeight <= e.clientHeight + 1 && e.getBoundingClientRect().right <= document.querySelector ('.brw .cx').getBoundingClientRect().left);
        assert.ok (fits, look);

        // Asked for again, that is forgotten; closed and opened, so it is too.
        await page.click (chapel);
        assert.match (await head(), /^\d+ to choose from\./, look);
        await says ({ state: 'stopped', again: false });
        await page.keyboard.press ('Escape');
        await drawn();
        assert.ok ((await page.textContent ('#live .screen')).includes ('Your DAW is resting.'), look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        assert.match (await head(), /^\d+ to choose from\./, look);

        // Another sound is kept for the next window, and plays at once only if one is sounding.
        await forget();
        await page.selectOption ('.brw [data-snd]', 'voice');
        assert.deepEqual (await kept(), [{ sound: 'voice' }], look);
        assert.deepEqual (await listenedFor(), [], look);
        await page.click (chapel);
        await says ({ state: 'playing', again: false });
        await page.selectOption ('.brw [data-snd]', 'orchestra');
        assert.deepEqual (await listenedFor(), ['voice', 'orchestra'], look);
        assert.equal (await page.$eval ('.brw [data-snd]', e => e.value), 'orchestra', look);
        await says ({ state: 'off', again: false });

        // Bypassed, the reverb isn't in what is heard.
        await page.evaluate (() => { st.bypass = true; window.schedule(); });
        await drawn();
        await page.click (chapel);
        assert.equal (await head(), 'Bypass is on, so only the dry sound is heard.', look);
        assert.deepEqual (errors, [], look);
    }

    // The choice comes back with the next window; one this version doesn't have is the first.
    for (const [sound, shown] of [['guitar', 'guitar'], ['cowbell', 'drums'], [7, 'drums']])
    {
        const other = await browser.newPage ({ viewport: { width: 1200, height: 760 } });
        await other.addInitScript (fakePlugin);
        await other.addInitScript (s => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { sound: s }, tipsSeen: true, library: [] }] }; }, sound);
        await other.goto (page0 + '#aperture');
        await other.$eval ('[data-act="browse"]', e => e.click());
        assert.equal (await other.$eval ('.brw [data-snd]', e => e.value), shown, String (sound));
        await other.close();
    }
});

test ('With some of its files missing, Drenched says so at the start and in the Spaces window', async (t) =>
{
    const words = 'Some of Drenched\u2019s recordings and pictures are missing from this computer. Install Drenched again to get them back.';
    const usual = page, other = page = await pageFor (760);
    t.after (async () => { page = usual; await other.close(); });
    const start = also => page.addInitScript (x => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: false }, tipsSeen: true, library: [], ...x }] }; }, also);
    const line = () => page.$eval ('.brw .brw-n', e => [e.textContent, e.scrollHeight <= e.clientHeight + 1 && e.getBoundingClientRect().right <= document.querySelector ('.brw .cx').getBoundingClientRect().left]);

    await start ({ missing: 3 });

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        assert.ok ((await page.textContent ('#live .screen')).includes (words), look);
        assert.equal (await page.textContent ('#say-err'), words, look);
        assert.deepEqual (await page.evaluate (brokenOnScreen), [], look);

        // The note goes after a while; where the spaces are looked for, it stays.
        await page.evaluate (() => { st.note = null; window.schedule(); });
        await drawn();
        await page.$eval ('[data-act="browse"]', e => e.click());
        assert.deepEqual (await line(), [words, true], look);
        assert.deepEqual (errors, [], look);
    }

    await start ({});
    await page.goto ('about:blank');
    await open ('aperture');
    assert.equal (await page.evaluate (() => st.note || ''), '');
    await page.$eval ('[data-act="browse"]', e => e.click());
    assert.match ((await line())[0], /^\d+ to choose from\./);
    assert.deepEqual (errors, []);
});

test ('Ctrl with Enter plays the highlighted space and leaves the search as it is', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.$eval ('[data-act="browse"]', e => e.click());
    await page.focus ('#brw-q');
    await page.keyboard.type ('chapel');
    await drawn();
    await page.evaluate (() => { window.__sent = []; });
    const first = await page.$eval ('.brw-row.key [data-act="pick"]', e => SPACES[+e.dataset.v].id);
    await page.keyboard.press ('Control+Enter');
    assert.deepEqual (await listenedFor(), [first, 'drums']);
    assert.equal (await page.inputValue ('#brw-q'), 'chapel');
    assert.equal (await page.evaluate (() => document.activeElement.id), 'brw-q');
    await page.keyboard.press ('Control+Enter');
    assert.deepEqual ((await listenedFor()).slice (2), ['stop']);

    // Nothing highlighted, nothing heard.
    await page.fill ('#brw-q', 'no such space');
    await drawn();
    await page.evaluate (() => { window.__sent = []; });
    await page.keyboard.press ('Control+Enter');
    assert.deepEqual (await listenedFor(), []);

    assert.deepEqual (errors, []);
});

test ('Tab reaches every control of every window, there and back', async () =>
{
    const windows = [{ browse: true }, { mics: true }, { eq: true }, { wf: true }, { prs: true, prsTab: 'own' }, { prs: true, prsTab: 'ready' }, { irs: true }, { scn: true }, { spk: true },
                     { capture: true }, { desc: true }, { rep: true }, { credits: true }, { news: true }, { skins: true }, { lic: true }, { look: true }, { thru: true, thing: 19 }];
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));

    for (const shown of windows)
    {
        const what = Object.keys (shown).join (' ');
        await page.goto ('about:blank');
        await open ('aperture');
        await fromPlugin ('newer', { list: [{ id: 'later-hall', name: 'Later Hall', place: 'Somewhere', bytes: 2e6 }] });
        await fromPlugin ('state', { ui: { scenes: Array.from ({ length: 12 }, (_, i) => ({ number: i + 1, name: 'Scene ' + i, space: 'Hall' })) } });
        await fromPlugin ('presets', { list: Array.from ({ length: 20 }, (_, i) => ({ name: 'Mine ' + i, space: 'Hall', problem: '' })), ready: Array.from ({ length: 20 }, (_, i) => ({ name: 'Ready ' + i, group: 'Vocals', space: 'Plate' })), back: true, start: '' });
        await page.evaluate (s => { Object.assign (st, { sp: SPACES.findIndex (x => x.id === 'modelled-hall') }, s.look ? {} : s); window.schedule(); }, shown);
        await drawn();

        if (shown.mics)
            await page.$eval ('.rmd [data-act="micadd"]', e => e.click());

        if (shown.look)
        {
            await page.evaluate (l => { setLibrary (l); lookOpen (st.sp); window.schedule(); }, library);
            // its picture brings an element of its own, before which the controls can't be counted
            await page.waitForFunction (() => lookPic && lookPic.state !== 'loading', null, { timeout: 10000 });
        }

        await drawn();

        // Which controls there are, by their place in the window, and which one has the keyboard
        const all = await page.evaluate (() =>
        {
            const inside = [...document.querySelectorAll ('#live [role="dialog"] *')];
            return inside.flatMap ((e, i) => e.matches ('button, input, select, textarea, [tabindex]') && ! e.disabled && e.tabIndex >= 0 && ! e.closest ('[inert]') && e.getClientRects().length > 0 ? [i] : []);
        });
        const here = () => page.evaluate (() => [...document.querySelectorAll ('#live [role="dialog"] *')].indexOf (document.activeElement));
        assert.ok (all.length > 0, what + ' has no controls');

        for (const key of ['Tab', 'Shift+Tab'])
        {
            const missed = new Set (all);

            // A list the web view lets the keyboard scroll is a stop of its own
            for (let i = 0; i < all.length + 4; ++i)
            {
                await page.keyboard.press (key);
                missed.delete (await here());
            }

            const names = await page.evaluate (l => l.map (i => { const e = document.querySelectorAll ('#live [role="dialog"] *')[i]; return e.dataset.act || e.dataset.fid || e.id || e.tagName; }), [...missed]);
            assert.deepEqual (names, [], what + ', never reached with ' + key);
        }
    }

    assert.deepEqual (errors, []);
});

test ('An algorithm picked in Spaces asks the plugin for it, with its own diffusion and density', async () =>
{
    for (const look of ['aperture', 'folio', 'signal'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { window.__sent = []; });
        await page.$eval ('[data-act="browse"]', e => e.click());
        await page.$eval ('[data-act="brwkind"][data-v="algorithm"]', e => e.click());
        const shown = await page.$$eval ('[data-act="pick"]', els => els.map (e => e.textContent));
        assert.equal (shown.length, 5, look + ': ' + JSON.stringify (shown));
        await page.$$eval ('[data-act="pick"]', els => els.find (e => /Plate/.test (e.textContent)).click());

        const ui = await sentWith ('ui', 'spaceId');
        assert.equal (ui.at (-1).spaceId, 'algorithm-plate', look);
        const params = await sentWith ('params', 'diffusion');
        assert.equal (params.at (-1).diffusion, 90, look);
        assert.equal (params.at (-1).density, 90, look);

        // All parameters shows the algorithm's own controls in place of the early pattern.
        await page.$eval ('[data-act="adv"]', e => e.click());
        await drawn();
        const text = await page.$eval ('.adv', e => e.textContent);
        assert.match (text, /Diffusion/, look);
        assert.match (text, /Density/, look);
        assert.doesNotMatch (text, /Early pattern/, look);
        assert.deepEqual (errors, [], look);
    }
});

test ('The CPU readout says what this Drenched costs, warns near the limit and keeps a late block until cleared', async () =>
{
    for (const look of ['aperture', 'folio', 'signal', 'catalogue'])
    {
        await page.goto ('about:blank');
        await open (look);
        const chip = () => page.$eval ('[data-ld]', e => ({ text: e.textContent, cls: e.className, tag: e.tagName }));
        const cpu = (c) => fromPlugin ('meters', { cpu: { mean: 3, worst: 6, overruns: 0, paused: false, valid: true, ...c } });

        assert.match ((await chip()).text, /CPU/, look);
        await cpu ({});
        await drawn();
        assert.equal ((await chip()).text, 'CPU 3%', look);

        // A CPU-only message leaves the level meters alone.
        assert.ok (await page.evaluate (() => [...document.querySelectorAll ('[data-mt]')].every (e => !/NaN/.test (e.textContent))), look);

        await cpu ({ worst: 62 });
        await drawn();
        assert.deepEqual (await chip(), { text: 'Near limit, 62%', cls: 'ld ld-near', tag: 'SPAN' }, look);

        await cpu ({ worst: 20, overruns: 3 });
        await drawn();
        let c = await chip();
        assert.equal (c.tag, 'BUTTON', look);
        assert.match (c.text, /Ran late 3 times/, look);

        // It stays after the load falls, until cleared, and clearing changes nothing else.
        await cpu ({ worst: 5, overruns: 3 });
        await drawn();
        assert.match ((await chip()).text, /Ran late/, look);
        await page.evaluate (() => { window.__sent = []; });
        await page.$eval ('[data-act="loadclear"]', e => e.click());
        await drawn();
        assert.equal ((await chip()).tag, 'SPAN', look);
        assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n]) => n === 'params')), [], look);

        await cpu ({ paused: true });
        await drawn();
        assert.equal ((await chip()).text, 'Paused for bounce', look);
        assert.deepEqual (errors, [], look);
    }

    // The solid late-block warning must read in every look (its text once took the
    // background's colour from a look's button rule).
    for (const look of await page.evaluate (() => SKINS.map (x => x.id)))
    {
        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('meters', { cpu: { mean: 3, worst: 6, overruns: 0, paused: false, valid: true } });
        await fromPlugin ('meters', { cpu: { mean: 3, worst: 6, overruns: 3, paused: false, valid: true } });
        await drawn();
        const ratio = await page.$eval ('[data-ld]', e =>
        {
            const rgb = (v) => v.match (/[\d.]+/g).slice (0, 3).map (Number);
            const lum = (c) => { const [r, g, b] = c.map (x => { x /= 255; return x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4; }); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
            const s = getComputedStyle (e);
            const [a, b] = [lum (rgb (s.color)), lum (rgb (s.backgroundColor))];
            return (Math.max (a, b) + 0.05) / (Math.min (a, b) + 0.05);
        });
        assert.ok (ratio >= 4.5, look + ': ' + ratio.toFixed (2) + ':1');
    }
});

test ('Mics: placed, dragged, turned and removed in a modelled room, each change sent as one rig message', async () =>
{
    for (const look of ['aperture', 'folio', 'signal'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); window.__sent = []; });
        await page.$eval ('[data-act="mics"]', e => e.click());
        await drawn();
        assert.ok (await page.$ ('.rmd svg[data-rp]'), look + ': the plan');
        assert.equal (await page.$ ('.rg-plan.off'), null, look + ': mics play in a modelled room');

        for (let i = 0; i < 2; i++)
            await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
        await page.$eval ('.rmd [data-act="grpadd"]', e => e.click());
        await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
        await drawn();

        const rig = () => page.evaluate (() => JSON.parse (JSON.stringify (st.rig)));
        let r = await rig();
        assert.equal (r.mics.length, 3, look);
        assert.equal (r.groups.length, 2, look);
        assert.deepEqual (r.groups.map (g => g.slot).filter (s => s != null), [1], look + ': the first group plays in Main mix, the new one takes the first free lane');
        assert.equal (r.mics[2].group, r.groups[1].id, look + ': a mic added after a group goes in it');

        const sent = () => page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').map (([, p]) => p));
        let msgs = await sent();
        assert.equal (msgs.length, 4, look);
        assert.deepEqual (msgs.map (m => m.seq), [1, 2, 3, 4].map (n => msgs[0].seq + n - 1), look + ': numbered in order');
        assert.deepEqual (msgs[0].ops.map (o => o.op), ['add', 'add'], look + ': the first mic brings its group');

        // Dragging the selected mic moves it and brackets the moves for the host's undo.
        const sel = await page.evaluate (() => st.micSel);
        const before = r.mics.find (m => m.id === sel).anchor.free;
        await page.evaluate (() => { window.__sent = []; });
        const bb = await (await page.$ ('.rmd .mg.sel .mg-hit')).boundingBox();
        await page.mouse.move (bb.x + bb.width / 2, bb.y + bb.height / 2);
        await page.mouse.down();
        await page.mouse.move (bb.x + bb.width / 2 + 90, bb.y + bb.height / 2 + 40, { steps: 5 });
        await page.mouse.up();
        msgs = await sent();
        const ops = msgs.flatMap (m => m.ops.map (o => o.op));
        assert.equal (ops[0], 'dragBegin', look + ': ' + ops);
        assert.equal (ops.at (-1), 'dragEnd', look + ': ' + ops);
        assert.ok (ops.includes ('move'), look + ': ' + ops);
        r = await rig();
        const after = r.mics.find (m => m.id === sel).anchor.free;
        assert.ok (after.y > before.y + 0.5, look + ': right on the plan is away from the stage');
        assert.ok (after.x < before.x - 0.2, look + ': down on the plan is across the room');

        // The keyboard: ] turns it, arrows move it, Delete removes it. (A click leaves the host
        // its keys, so the mic is focused as Tab would, once the click has settled.)
        await drawn();
        await page.focus ('.rmd .mg.sel');
        await page.keyboard.press (']');
        await page.keyboard.press ('ArrowRight');
        r = await rig();
        const m = r.mics.find (x => x.id === sel);
        assert.equal (m.aim.az, 15, look);
        assert.ok (Math.abs (m.anchor.free.y - after.y - 0.5) < 1e-6, look + ': ' + JSON.stringify ([after, m.anchor]));
        await page.keyboard.press ('Delete');
        r = await rig();
        assert.equal (r.mics.length, 2, look);
        assert.ok (! r.mics.some (x => x.id === sel), look);
        assert.deepEqual (errors, [], look);
    }
});

test ('Mics: a lane\'s Across, Along and Turn are host parameters, and the plan shows where they take the group', async () =>
{
    const rig = { version: 1, rev: 3, arrays: [],
                  groups: [{ id: 'room', name: 'Room', role: 'room', slot: 1, closeFar: 'far', output: 'main' },
                           { id: 'main', name: 'Main', role: 'custom', slot: null, closeFar: 'neutral', output: 'main' }],
                  mics: [{ id: 'a', group: 'room', anchor: { free: { x: 4, y: 9, z: 3 } }, aim: { az: 0, el: 0 }, pattern: 0.5, pan: 0 },
                         { id: 'b', group: 'room', anchor: { free: { x: 6, y: 9, z: 3 } }, aim: { az: 0, el: 0 }, pattern: 0.5, pan: 0 },
                         { id: 'c', group: 'main', anchor: { free: { x: 5, y: 5, z: 3 } }, aim: { az: 0, el: 0 }, pattern: 0.5, pan: 0 }] };

    for (const look of ['aperture', 'folio', 'signal'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
        await fromPlugin ('state', { ui: { rig } });
        await page.$eval ('[data-act="mics"]', e => e.click());
        await drawn();

        // Only the group in a lane has them, and at 0 the plan shows no moved mics.
        assert.equal (await page.$$eval ('.rmd .rg-mv', e => e.length), 1, look + ': one lane, one row');
        assert.deepEqual (await page.$$eval ('.rmd .rg-mv input', e => e.map (x => x.getAttribute ('data-type'))), ['g1x', 'g1y', 'g1t'], look);
        assert.equal (await page.$ ('.rmd .mg-mv'), null, look + ': nothing moved yet');

        // Typed with a word for the side, each sends its parameter.
        await page.evaluate (() => { window.__sent = []; });
        for (const [k, typed, id, want] of [['g1x', '2 left', 'micGroup1Across', -2], ['g1y', '3 back', 'micGroup1Along', 3], ['g1t', '90 right', 'micGroup1Turn', 90]])
        {
            await page.fill ('.rmd input[data-type="' + k + '"]', typed);
            await page.press ('.rmd input[data-type="' + k + '"]', 'Enter');
            const sent = await sentWith ('params', id);
            assert.equal (sent.at (-1)[id], want, look + ': ' + typed);
        }

        // Automation from the host moves the group's mics on the plan, the others stay.
        await fromPlugin ('state', { params: { micGroup1Across: -2, micGroup1Along: 3, micGroup1Turn: 90 } });
        await drawn();
        assert.equal (await page.$$eval ('.rmd .mg-mv', e => e.length), 2, look + ': both mics of the lane drawn where they now are');
        assert.match (await page.$eval ('.rmd input[data-type="g1y"]', e => e.value), /^3\.0\s?m back$/, look);
        const moved = await page.evaluate (() => movedMics (st, st.rig, roomGeom (st)));
        assert.deepEqual (Object.keys (moved).sort(), ['a', 'b'], look);
        // Turned right a quarter about their middle (5, 9): the pair now runs along the room, aimed at the right wall.
        assert.ok (Math.abs (moved.a[0] - 3) < 1e-6 && Math.abs (moved.a[1] - 11) < 1e-6, look + ': ' + moved.a);
        assert.ok (Math.abs (moved.b[0] - 3) < 1e-6 && Math.abs (moved.b[1] - 13) < 1e-6, look + ': ' + moved.b);
        assert.equal (moved.a[3], 90, look);
        assert.deepEqual (errors, [], look);
    }
});

test ('Mics: the plugin\'s refusal is shown once, its rig wins once nothing is pending, and a room mics can\'t play in says why', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
    await page.$eval ('[data-act="mics"]', e => e.click());
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    const seq = await page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').at (-1)[1].seq);

    // While the message is pending, a snapshot from the plugin doesn't undo the mic.
    const empty = { version: 1, rev: 0, groups: [], mics: [], arrays: [] };
    await fromPlugin ('state', { ui: { rig: empty } });
    await drawn();
    assert.equal (await page.evaluate (() => st.rig.mics.length), 1);

    await fromPlugin ('state', { ui: { rigAck: { seq, ok: false, code: 'LIMIT', message: 'Too many mics.', fix: 'Remove one first.' }, rig: empty } });
    await drawn();
    assert.equal (await page.evaluate (() => st.rig.mics.length), 0, 'the plugin\'s rig wins');
    assert.match (await page.evaluate (() => st.note), /Too many mics\. Remove one first\./);
    await page.evaluate (() => { st.note = null; });
    await fromPlugin ('state', { ui: { rigAck: { seq, ok: false, code: 'LIMIT', message: 'Too many mics.' } } });
    assert.equal (await page.evaluate (() => st.note), null, 'shown once');

    // A room mics can't play in (an algorithm here: always present, where the recorded
    // rooms wait for the library) keeps the rig but greys the plan and says why.
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => x.algorithm); window.schedule(); });
    await page.waitForSelector ('.rg-plan.off', { timeout: 2000 });
    assert.match (await page.$eval ('.rmd', e => e.textContent), /Algorithms have no room to place mics in/);
    assert.deepEqual (errors, []);
});

test ('Mics: what the next mic costs is shown before it is added, with a warning near the limit, and it is never refused', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); st.load = { mean: 10, worst: 20, overruns: 0, paused: false, valid: true }; });
    await page.$eval ('[data-act="mics"]', e => e.click());
    await drawn();
    const line = () => page.$eval ('.rmd #rg-cost', e => e.textContent);
    const redraw = async (f) => { await page.evaluate (f); await page.evaluate (() => window.schedule()); await drawn(); };
    assert.match (await line(), /no extra CPU while playing\. It shares the main reverb/);
    assert.equal (await page.$eval ('.rmd [data-act="micadd"]', e => e.getAttribute ('aria-describedby')), 'rg-cost');

    // Main mix: mics share the main reverb.
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    assert.match (await line(), /shares the main reverb/);

    // A new group takes Group 1, which runs a reverb of its own once a mic is in it.
    await page.$eval ('.rmd [data-act="grpadd"]', e => e.click());
    await drawn();
    assert.match (await line(), /^Next mic starts Group 1\u2019s own reverb: about \+10% CPU while it plays\.$/);
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    assert.match (await page.evaluate (() => st.note), /It starts Group 1\u2019s own reverb/);
    assert.match (await line(), /shares Group 1\u2019s reverb/);

    // Group 2 near the limit: the worst block would pass half the deadline.
    await redraw (() => { st.load.worst = 40; });
    await page.$eval ('.rmd [data-act="grpadd"]', e => e.click());
    await drawn();
    assert.match (await line(), /Group 2\u2019s own reverb: about \+5% CPU while it plays\. That takes this Drenched near its limit; you can still add it/);

    // Once blocks ran late, the warning is stronger, and the mic is still added.
    await redraw (() => { st.loadOver = 1; });
    assert.match (await line(), /likely to make audio run late on this computer; you can still add it/);
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    assert.equal (await page.evaluate (() => st.rig.mics.length), 3, 'never refused');

    // With no timing yet, it says what the reverb costs in words.
    await redraw (() => { st.load = null; st.loadOver = 0; st.micGroup = null; st.micSel = null; });
    await page.$eval ('.rmd [data-act="grpadd"]', e => e.click());
    await drawn();
    assert.match (await line(), /Group 3\u2019s own reverb, about as much CPU again as the main reverb\.$/);

    // Moving a group with mics onto a lane says what it costs.
    await redraw (() => { st.load = { mean: 12, worst: 20, overruns: 0, paused: false, valid: true }; });
    const main = await page.evaluate (() => st.rig.groups[0].id);
    await page.$eval ('.rmd select[data-rig="slot"][data-g="' + main + '"]', e => { e.value = '4'; e.dispatchEvent (new Event ('change', { bubbles: true })); });
    await drawn();
    assert.match (await page.evaluate (() => st.note), /Group 4 now plays this group\.<\/b> It starts Group 4\u2019s own reverb: about \+4% CPU/);
    assert.deepEqual (errors, []);
});

test ('Mics: a removed mic or group comes back as it was with Undo, until the rig changes another way', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
    await page.$eval ('[data-act="mics"]', e => e.click());
    for (let i = 0; i < 2; i++)
        await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    const rig = () => page.evaluate (() => JSON.parse (JSON.stringify (st.rig)));
    const click = async (sel) => { await page.$eval (sel, e => e.click()); await drawn(); };
    const remove = async (m) => { await page.evaluate ((x) => { st.micSel = x; window.schedule(); }, m); await drawn(); await click ('.rmd [data-act="micremove"][data-v="' + m + '"]'); };

    // Mic 1, turned and made a figure-eight, inverted, with a delay.
    const id = (await rig()).mics[0].id;
    await page.evaluate ((m) => { rigSend ([{ op: 'set', id: m, fields: { pattern: 1, pan: -0.4, delayMs: 7, polarity: true } }, { op: 'move', id: m, aim: { az: 40, el: -10 } }]); window.schedule(); }, id);
    await drawn();
    const before = (await rig()).mics[0];
    assert.equal (await page.$ ('.rmd .rg-undo'), null, 'nothing to undo yet');

    await remove (id);
    assert.equal ((await rig()).mics.length, 1);
    assert.match (await page.$eval ('.rmd .rg-undo', e => e.textContent), /^Mic 1 removed\.Undo$/);
    await click ('.rmd [data-act="rigundo"]');
    let r = await rig();
    assert.equal (r.mics.length, 2);
    assert.deepEqual (r.mics.find (m => m.id === id), before, 'back as it was');
    assert.equal (await page.$ ('.rmd .rg-undo'), null);
    assert.match (await page.evaluate (() => st.note), /Mic 1 is back/);
    const last = await page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').at (-1)[1].ops);
    assert.deepEqual (last.map (o => o.op), ['add'], 'one message to the plugin');

    // A group on a lane, with its mics.
    await click ('.rmd [data-act="grpadd"]');
    for (let i = 0; i < 2; i++)
        await click ('.rmd [data-act="micadd"]');
    r = await rig();
    const g = r.groups[1];
    assert.equal (g.slot, 1);
    const kept = r.mics.filter (m => m.group === g.id);
    await click ('.rmd [data-act="grpremove"][data-v="' + g.id + '"]');
    assert.match (await page.$eval ('.rmd .rg-undo', e => e.textContent), /Group 1 removed, with 2 mics\./);
    await click ('.rmd [data-act="rigundo"]');
    r = await rig();
    assert.equal (r.groups.find (x => x.id === g.id).slot, 1, 'its lane back');
    assert.deepEqual (r.mics.filter (m => m.group === g.id), kept);

    // Any other change, or closing the window, forgets it.
    await remove (kept[0].id);
    assert.ok (await page.$ ('.rmd .rg-undo'));
    await click ('.rmd [data-act="micadd"]');
    assert.equal (await page.$ ('.rmd .rg-undo'), null);
    await remove (kept[1].id);
    await click ('.rmd [data-act="mics"]');
    await click ('[data-act="mics"]');
    assert.equal (await page.$ ('.rmd .rg-undo'), null);
    assert.deepEqual (errors, []);
});

test ('Mics: a group on a lane can play on its own output, and says whether the DAW has turned it on', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
    await page.$eval ('[data-act="mics"]', e => e.click());
    await page.$eval ('.rmd [data-act="grpadd"]', e => e.click());
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    const g = await page.evaluate (() => st.rig.groups.find (x => x.slot === 1));
    assert.ok (g, 'a group on lane 1');
    const out = '.rmd [data-act="grpout"][data-v="' + g.id + '"]';

    // A format without group outputs (an Audio Unit) offers none.
    await fromPlugin ('state', { ui: { groupOuts: [] } });
    await drawn();
    assert.equal (await page.$ (out), null);
    await fromPlugin ('state', { ui: { groupOuts: ['', '', '', ''] } });
    await drawn();
    assert.equal (await page.$eval (out, e => e.getAttribute ('aria-pressed')), 'false');
    assert.match (await page.$eval (out, e => e.getAttribute ('aria-label')), /own output, Mic group 1$/);

    // Turned on while the DAW gives the output no channels: it says so, and stays in the mix.
    await page.$eval (out, e => e.click());
    await drawn();
    const sent = await page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').at (-1)[1].ops);
    assert.deepEqual (sent, [{ op: 'set', id: g.id, fields: { output: 'own' } }], 'one op to the plugin');
    assert.equal (await page.evaluate ((id) => st.rig.groups.find (x => x.id === id).output, g.id), 'own');
    assert.equal (await page.$eval (out, e => e.getAttribute ('aria-pressed')), 'true');
    assert.match (await page.evaluate (() => st.note), /once your DAW turns on Drenched.s Mic group 1 output/);
    assert.match (await page.$eval ('.rmd .rg-o small.rg-warn', e => e.textContent), /Mic group 1 output is off in your DAW, so it plays in the main mix/);

    // The DAW turns it on: the header names its channels.
    await fromPlugin ('state', { ui: { groupOuts: ['3-4', '', '', ''] } });
    await drawn();
    assert.equal (await page.$ ('.rmd .rg-o small.rg-warn'), null);
    assert.match (await page.$eval ('.rmd .rg-o', e => e.textContent), /Plays on channels 3-4/);

    // And back to the main mix.
    await page.$eval (out, e => e.click());
    await drawn();
    assert.equal (await page.evaluate ((id) => st.rig.groups.find (x => x.id === id).output, g.id), 'main');
    assert.match (await page.evaluate (() => st.note), /plays in the main mix again/);

    // A group in Main mix has no lane, so no output of its own to offer.
    const main = await page.evaluate (() => st.rig.groups.find (x => x.slot == null));
    if (main)
        assert.equal (await page.$ ('.rmd [data-act="grpout"][data-v="' + main.id + '"]'), null);
    assert.deepEqual (errors, []);
});

test ('Mics: a ready-made array adds its mics in a group of its own, in Main mix, centred on the main pair', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); window.__sent = []; });
    await page.$eval ('[data-act="mics"]', e => e.click());
    await drawn();
    const pick = async (v) => { await page.$eval ('.rmd select[data-rig="array"]', (e, x) => { e.value = x; e.dispatchEvent (new Event ('change', { bubbles: true })); }, v); await drawn(); };
    const rig = () => page.evaluate (() => JSON.parse (JSON.stringify (st.rig)));
    const names = await page.$$eval ('.rmd select[data-rig="array"] option', o => o.map (x => x.textContent));
    assert.deepEqual (names, ['Add array\u2026', 'Spaced pair', 'Near-coincident pair', 'Coincident pair', 'Crossed figure-eights', 'Tree', 'Room four']);

    await pick ('near');
    let r = await rig();
    assert.equal (r.groups.length, 1);
    assert.equal (r.groups[0].name, 'Near-coincident pair');
    assert.equal (r.groups[0].slot, null, 'Main mix: no CPU until given a lane');
    assert.deepEqual (r.mics.map (m => [m.name, m.aim.az, m.pattern, m.pan]), [['Near-coincident pair L', -55, 0.5, -1], ['Near-coincident pair R', 55, 0.5, 1]]);
    const g = await page.evaluate (() => roomGeom (st));
    assert.ok (Math.abs ((r.mics[0].anchor.free.x + r.mics[1].anchor.free.x) / 2 - g.main[0]) < 0.02, 'centred on the main pair');
    assert.ok (Math.abs (r.mics[1].anchor.free.x - r.mics[0].anchor.free.x - 0.17) < 0.02, '17 cm apart');
    assert.equal (await page.$eval ('.rmd select[data-rig="array"]', e => e.value), '', 'the menu goes back to its title');
    const msgs = await page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').map (([, p]) => p));
    assert.equal (msgs.length, 1, 'one message');

    for (const v of ['spaced', 'xy', 'eights', 'tree', 'room4'])
        await pick (v);
    r = await rig();
    assert.equal (r.groups.length, 6);
    assert.equal (r.mics.length, 2 + 2 + 2 + 2 + 3 + 4);
    assert.equal (new Set (r.mics.map (m => m.id)).size, r.mics.length, 'every id its own');
    const tree = r.mics.filter (m => m.group === r.groups[4].id);
    assert.deepEqual (tree.map (m => m.pattern), [0, 0, 0]);
    assert.ok (tree[1].anchor.free.y < tree[0].anchor.free.y, 'the centre omni nearer the stage');
    assert.match (await page.evaluate (() => st.note), /Room four added/);
    assert.deepEqual (errors, []);
});

test ('Mics: in a recorded room captured in B-format every mic stands at the spot, and only turns', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    // A room as the plugin passes it (earlier tests leave the page an empty library).
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));
    const tunnel = { ...library.find (x => x.id === 'edinburgh-tunnel'), spatial: true };
    await page.evaluate ((room) => { setLibrary ([room]); st.sp = SPACES.findIndex (x => x.spatial); window.__sent = []; }, tunnel);
    await page.$eval ('[data-act="mics"]', e => e.click());
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    assert.equal (await page.$ ('.rg-plan.off'), null, 'the mics play there');
    assert.match (await page.$eval ('.rmd', e => e.textContent), /captured in B-format at one spot/);
    assert.match (await page.$eval ('.rmd .rp', e => e.textContent), /Captured spot/);
    assert.match (await page.evaluate (() => st.note), /at the captured spot/);

    // It is set by where it points: it has no place of its own to type, and the window makes none up.
    // An array of omnis would be one mic there, so those wait for a modelled room.
    assert.deepEqual (await page.$$eval ('.rmd .rg-fs input', l => l.map (e => e.dataset.rig)), ['az', 'el', 'pan', 'delay']);
    assert.match (await page.$eval ('.rmd .mg.sel', e => e.getAttribute ('aria-label')), /at the captured spot, aimed 0 degrees/);
    assert.deepEqual (await page.$$eval ('.rmd .rg-arr option:disabled', l => l.map (o => o.value)), ['spaced', 'tree']);

    // An arrow key says why the mic stays put; ] still turns it. A drag doesn't move it.
    const sel = await page.evaluate (() => st.micSel);
    const where = () => page.evaluate ((id) => JSON.stringify (st.rig.mics.find (m => m.id === id).anchor), sel);
    const before = await where();
    await page.focus ('.rmd .mg.sel');
    await page.keyboard.press ('ArrowRight');
    assert.match (await page.evaluate (() => st.note), /captured spot/);
    await page.keyboard.press (']');
    const bb = await (await page.$ ('.rmd .mg.sel .mg-hit')).boundingBox();
    await page.mouse.move (bb.x + bb.width / 2, bb.y + bb.height / 2);
    await page.mouse.down();
    await page.mouse.move (bb.x + bb.width / 2 + 90, bb.y + bb.height / 2 + 40, { steps: 5 });
    await page.mouse.up();
    assert.equal (await where(), before);
    assert.equal (await page.evaluate ((id) => st.rig.mics.find (m => m.id === id).aim.az, sel), 15);
    const ops = await page.evaluate (() => window.__sent.filter (([n]) => n === 'rig').flatMap (([, p]) => p.ops.map (o => o.op)));
    assert.ok (! ops.includes ('dragBegin'), ops.join());

    // In a lane, the group's automation can only turn it there: Across and Along are greyed.
    await page.evaluate (() => { st.rig.groups[0].slot = 1; st.g1x = 3; st.g1t = 90; rigEnv.render(); });
    await drawn();
    assert.deepEqual (await page.$$eval ('.rmd .rg-mv input', l => l.map (e => e.disabled)), [true, true, false]);
    const turned = await page.evaluate ((id) => { const g = roomGeom (st), m = st.rig.mics.find (x => x.id === id); return [micWhere (m, g), movedMics (st, st.rig, g)[id]]; }, sel);
    assert.deepEqual (turned[1].slice (0, 3), turned[0], 'it stays at the spot');
    assert.equal (turned[1][3], 105, 'and turns');

    // A build that lets groups move at the spot (held from release until a patent attorney clears it)
    // says so: Across and Along open, and the group goes at most a metre and a half.
    await fromPlugin ('state', { ui: { spotMoves: true } });
    await page.evaluate (() => { st.rig.groups[0].slot = 1; st.g1x = 3; st.g1y = 4; st.g1t = 90; rigEnv.render(); });
    await drawn();
    assert.deepEqual (await page.$$eval ('.rmd .rg-mv input', l => l.map (e => e.disabled)), [false, false, false]);
    assert.match (await page.$eval ('.rmd .rg-mv small', e => e.textContent), /up to 1\.5 m/);
    const moved = await page.evaluate ((id) => { const g = roomGeom (st), m = st.rig.mics.find (x => x.id === id); return [micWhere (m, g), movedMics (st, st.rig, g)[id]]; }, sel);
    assert.ok (Math.abs (moved[1][0] - moved[0][0] - 0.9) < 1e-9 && Math.abs (moved[1][1] - moved[0][1] - 1.2) < 1e-9, JSON.stringify (moved));
    await fromPlugin ('state', { ui: { spotMoves: false } });
    await page.evaluate (() => { st.rig.groups[0].slot = null; st.g1x = 0; st.g1y = 0; st.g1t = 0; });

    // The Spaces window marks such rooms, and finds them.
    assert.deepEqual (await page.evaluate (() => browseResults ({ brwQ: 'spot mics', brwKind: 'all' }).rows.map (r => r.sp.id)), ['edinburgh-tunnel']);
    assert.deepEqual (errors, []);
});

test ('Mics: a stereo recording leads to the same room\'s recording with spot mics', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8')).filter (x => x.room === 'stpauls');
    const spotMics = library.map (x => ({ ...x, spatial: x.id === 'stpauls-pair' }));
    const openMics = async (spaces) =>
    {
        await page.evaluate ((l) => { setLibrary (l); st.sp = SPACES.findIndex (x => x.id === 'stpauls-ortf'); st.mics = false; window.__sent = []; }, spaces);
        await page.$eval ('[data-act="mics"]', e => e.click());
        await drawn();
    };

    // The opening hall in stereo: the plan is greyed, and one button goes to where mics play.
    await openMics (spotMics);
    assert.notEqual (await page.$ ('.rg-plan.off'), null, 'the mics are silent there');
    assert.match (await page.$eval ('.rmd p', e => e.textContent), /Another recording of the same room has Spot mics/);
    assert.equal (await page.$eval ('.rmd [data-act="pos"]', e => e.textContent), 'Switch to St Paul\'s Hall, Coincident pair');
    await page.focus ('.rmd [data-act="pos"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await page.evaluate (() => spOf (st).id), 'stpauls-pair');
    assert.equal (await page.$ ('.rg-plan.off'), null, 'the mics play there');
    assert.equal (await page.$ ('.rmd [data-act="pos"]'), null, 'nowhere better to go');
    assert.equal (await page.evaluate (() => document.activeElement.dataset.act), 'micadd', 'the keyboard goes to the next thing to do');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n]) => n === 'spots').map (([, p]) => p.room).filter (Boolean)), ['stpauls-pair'], 'and the window asks for its spots');

    // With mics already placed, the keyboard goes to the chosen one
    await page.keyboard.press ('Enter');
    await openMics (spotMics);
    await page.focus ('.rmd [data-act="pos"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.dataset.mic === st.micSel && st.rig.mics.length), 1);

    // A room with no such recording says where mics do play, and has no button.
    await openMics (library.filter (x => x.id !== 'stpauls-pair'));
    assert.equal (await page.$ ('.rmd [data-act="pos"]'), null);
    assert.match (await page.$eval ('.rmd p', e => e.textContent), /in recorded rooms marked Spot mics/);

    // The list of the room's recordings marks it too.
    await page.goto ('about:blank');
    await open ('aperture');
    await page.evaluate ((l) => { setLibrary (l); st.sp = SPACES.findIndex (x => x.id === 'stpauls-ortf'); window.schedule(); }, spotMics);
    await drawn();
    await page.click ('[data-act="posmenu"]');
    assert.deepEqual (await page.$$eval ('.pc-menu .pc-i', l => l.map (e => e.textContent).filter (t => /Spot mics/.test (t))), ['Coincident pair \u00b7 Spot mics']);
    assert.deepEqual (errors, []);
});

test ('A loaded impulse response says what it is, and whether it has a source on each side', async () =>
{
    const longest = { ch: 32, layout: '9.1.6', trueSurround: true, rate: 192000 };

    // The two looks that show it have room for the longest.
    for (const [look, where] of [['contact', '.co-meta b'], ['folio', '.fo-col p']])
    {
        await page.goto ('about:blank');
        await open (look);
        const says = ir => page.evaluate (x => { setUserSpace ({ name: 'Hall', rate: 48000, ...x }); return SPACES[USER].rec; }, ir);
        assert.equal (await says ({ ch: 1 }), 'Mono file, 48000 Hz');
        assert.equal (await says ({ ch: 2 }), 'Stereo file, 48000 Hz');
        assert.equal (await says ({ ch: 4 }), 'True-stereo file, 48000 Hz');
        assert.equal (await says ({ ch: 4, bformat: true }), 'B-format file, 48000 Hz');
        assert.equal (await says ({ ch: 8, bformat: true, trueSurround: true }), 'True-stereo B-format file, 48000 Hz');
        assert.equal (await says ({ ch: 6, layout: '5.1' }), '5.1 surround file, 48000 Hz');
        assert.equal (await says ({ ch: 12, layout: '5.1', trueSurround: true }), 'True 5.1 surround file, 48000 Hz');
        assert.equal (await says (longest), 'True 9.1.6 surround file, 192000 Hz');

        await page.evaluate (() => { st.sp = USER; window.schedule(); });
        await drawn();
        const shown = await page.$$eval (where, l => l.map (e => ({ text: e.textContent.toLowerCase(), whole: e.scrollWidth <= e.clientWidth + 1 && e.scrollHeight <= e.clientHeight + 1 })).find (x => x.text.includes ('surround file')));
        assert.ok (shown !== undefined && shown.text.includes ('true 9.1.6 surround file, 192000 hz') && shown.whole, look + ': ' + JSON.stringify (shown));
        assert.deepEqual (errors, [], look);
    }
});

test ('Mics: your own B-format file is a captured spot; your stereo file keeps its main pair', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const ir = { name: 'Hall', ch: 4, rate: 48000, bands: [2, 2, 2, 2, 2, 2, 2, 2], W: 20, D: 30, H: 10 };
    await page.evaluate ((x) => { setUserSpace (x); st.sp = USER; }, { ...ir, bformat: true });
    await page.$eval ('[data-act="mics"]', e => e.click());
    await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
    await drawn();
    assert.equal (await page.$ ('.rg-plan.off'), null, 'the mics play there');
    assert.match (await page.$eval ('.rmd', e => e.textContent), /Your file was captured in B-format at one spot/);
    assert.match (await page.$eval ('.rmd .rp', e => e.textContent), /Captured spot/);

    // A true-stereo file: the rig is kept but says why it is silent.
    await page.evaluate ((x) => { setUserSpace (x); st.sp = USER; rigEnv.render(); }, ir);
    await drawn();
    assert.notEqual (await page.$ ('.rg-plan.off'), null, 'the mics are silent there');
    assert.match (await page.$eval ('.rmd', e => e.textContent), /A B-format file gets mics at its captured spot/);
    assert.deepEqual (errors, []);
});

test ('Mics: a room captured at more spots lists them, and choosing one asks the plugin for it', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));
    const room = { ...library.find (x => x.id === 'york-dixon'), spatial: true };
    await page.evaluate ((x) => { setLibrary ([x]); st.sp = SPACES.findIndex (s => s.spatial); window.__sent = []; }, room);
    await page.$eval ('[data-act="mics"]', e => e.click());
    await drawn();
    const sent = (name) => page.evaluate ((n) => window.__sent.filter (([e]) => e === n).map (([, p]) => p), name);
    assert.deepEqual (await sent ('spots'), [{ room: 'york-dixon' }], 'the window asks for the room\'s spots');

    const info = { room: 'york-dixon', bundled: 'Spot 3', chosen: '', playing: '', canDownload: true,
                   spots: [{ id: 'r1', name: 'Spot 1', bytes: 473215, have: false }, { id: 'r2', name: 'Spot 2', bytes: 488322, have: true }] };
    await page.evaluate ((x) => onSpots (x), info);
    await drawn();
    assert.deepEqual (await page.$$eval ('.rmd select[data-rig="spot"] option', l => l.map (o => o.textContent)),
                      ['Spot 3 (built in)', 'Spot 1 (0.5 MB download)', 'Spot 2']);

    // Choosing one asks for it; while it downloads, the window says how far it has got.
    await page.selectOption ('.rmd select[data-rig="spot"]', 'r1');
    assert.deepEqual (await sent ('spotChoose'), [{ room: 'york-dixon', spot: 'r1' }]);
    await page.evaluate ((x) => onSpots ({ ...x, chosen: 'r1', spots: [{ ...x.spots[0], going: true, done: 236608 }, x.spots[1]] }), info);
    await drawn();
    assert.match (await page.$eval ('.rmd .rg-spot small', e => e.textContent), /Downloading Spot 1: 50%/);

    // A failed download says why and offers to try again.
    await page.evaluate ((x) => onSpots ({ ...x, chosen: 'r1', spots: [{ ...x.spots[0], error: 'Check your internet connection.' }, x.spots[1]] }), info);
    await drawn();
    await page.$eval ('.rmd [data-act="spotget"]', e => e.click());
    assert.deepEqual (await sent ('spotDownload'), [{ room: 'york-dixon', spot: 'r1' }]);

    // With nowhere to download from yet, it says so; the built-in spot plays.
    await page.evaluate ((x) => onSpots ({ ...x, chosen: 'r1', canDownload: false }), info);
    await drawn();
    assert.match (await page.$eval ('.rmd .rg-spot small', e => e.textContent), /later update/);

    // Closing the window stops the updates.
    await page.$eval ('.rmd [data-act="mics"]', e => e.click());
    assert.deepEqual ((await sent ('spots')).at (-1), { room: '' });
    assert.deepEqual (errors, []);
});

test ('Spaces: spaces published since this build are offered for download, and join the list when they arrive', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));
    const first = library[0], newer = { ...library[1], id: 'newer-hall', name: 'Newer Hall', place: 'Recorded after this build' };
    await page.evaluate ((x) => { setLibrary ([x]); st.sp = 0; window.__sent = []; }, first);
    const sent = (name) => page.evaluate ((n) => window.__sent.filter (([e]) => e === n).map (([, p]) => p), name);

    // Opening the browser asks for them; with none, nothing more shows.
    await page.$eval ('[data-act="browse"]', e => e.click());
    await drawn();
    assert.deepEqual (await sent ('newer'), [{ open: true }]);
    assert.equal (await page.$ ('.brw .brw-new'), null);

    // One offered: its row, its size and a Download button, searched with the list.
    await page.evaluate ((x) => window.__fromPlugin ('newer', { canDownload: true, spaces: [{ ...x, bytes: 2400000 }] }), newer);
    await drawn();
    assert.match (await page.$eval ('.brw .brw-new', e => e.textContent), /1 space published since this version.*Newer Hall.*2\.4 MB.*Download/);
    await page.$eval ('.brw [data-act="brwget"]', e => e.click());
    assert.deepEqual (await sent ('spaceGet'), [{ id: 'newer-hall' }]);
    assert.notEqual (await page.$ ('.brw'), null, 'the browser stays open');

    // A picture of its own, where this build has it. What comes from the network never writes markup.
    const picture = () => page.$eval ('.brw .brw-new .brw-ph i', e => ({ kind: e.className, parts: e.attributes.length }));
    assert.deepEqual (await picture(), { kind: 'ph-' + newer.img + ' pp-' + newer.pic, parts: 1 });
    await page.evaluate ((x) => window.__fromPlugin ('newer', { canDownload: true, spaces: [{ ...x, pic: 'x" onclick="y', bytes: 2400000 }] }), newer);
    await drawn();
    assert.deepEqual (await picture(), { kind: 'ph-' + newer.img, parts: 1 });

    // While it downloads, how far; a failed one says why and offers to try again.
    await page.evaluate ((x) => window.__fromPlugin ('newer', { canDownload: true, spaces: [{ ...x, bytes: 2400000, going: true, done: 1200000 }] }), newer);
    await drawn();
    assert.match (await page.$eval ('.brw .brw-dlst', e => e.textContent), /50%/);
    await page.evaluate ((x) => window.__fromPlugin ('newer', { canDownload: true, spaces: [{ ...x, bytes: 2400000, error: 'Check your internet connection.' }] }), newer);
    await drawn();
    assert.match (await page.$eval ('.brw .brw-new', e => e.textContent), /Check your internet connection.*Try again/);

    // The plugin saying how things stand, as it does after any change of its own, leaves the offer
    // there, and a session saved by a newer Drenched is still said to be one.
    for (const newer of [false, true])
    {
        await page.evaluate (() => { st.note = null; });
        await fromPlugin ('state', { ui: { newer } });
        await drawn();
        assert.match (await page.$eval ('.brw .brw-new', e => e.textContent), /Newer Hall/);
        assert.equal (/Saved by a newer Drenched/.test (await page.evaluate (() => st.note)), newer);
    }

    // Arrived: the library comes again with it, the chosen space stays chosen, and the offer goes.
    const chosen = await page.evaluate (() => SPACES[st.sp].id);
    await page.evaluate ((l) => { window.__fromPlugin ('library', l); window.__fromPlugin ('newer', { canDownload: true, spaces: [] }); }, [first, newer]);
    await drawn();
    assert.equal (await page.evaluate (() => SPACES[st.sp].id), chosen);
    assert.ok (await page.evaluate (() => spaceIndex ('newer-hall') >= 0));
    assert.equal (await page.$ ('.brw .brw-new'), null);

    // A session that named it before it arrived plays it once it is here.
    await page.evaluate ((x) => { setLibrary ([x]); window.__fromPlugin ('state', { ui: { spaceId: 'newer-hall' } }); }, first);
    await page.evaluate ((l) => window.__fromPlugin ('library', l), [first, newer]);
    await drawn();
    assert.equal (await page.evaluate (() => SPACES[st.sp].id), 'newer-hall');
    assert.deepEqual (errors, []);
});

test ('Vehicles are downloaded from a button of their own, which says how many there are, in every look', async () =>
{
    const read = name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8'));
    const library = read ('library.json'), later = read ('newer.json');
    const cars = later.filter (s => s.room === 'closed-car').map (s => ({ ...s, bytes: 500000 })), hall = { ...later.find (s => s.kind === 'hall'), bytes: 900000 };
    const button = () => page.evaluate (() => { const e = document.querySelector ('.brw [data-act="brwkind"][data-v="vehicle"]'); return e && { says: e.textContent, name: e.getAttribute ('aria-label') }; });
    const names = within => page.$$eval ('.brw ' + within + ' .brw-nm b', l => l.map (e => e.textContent));
    const size = () => page.$eval ('.brw .cbox', e => { const r = e.getBoundingClientRect(); return Math.round (r.top) + ' to ' + Math.round (r.bottom); });
    const kind = async v => { await page.$eval ('.brw [data-act="brwkind"][data-v="' + v + '"]', e => e.click()); await drawn(); };

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (l => setLibrary (l), library);
        await page.$eval ('[data-act="browse"]', e => e.click());
        await drawn();
        assert.equal (await button(), null, look + ': none are here, and none can be had');

        await fromPlugin ('newer', { canDownload: true, spaces: [...cars, hall] });
        await drawn();
        assert.deepEqual (await button(), { says: 'Vehicles\u21934', name: 'Vehicles, 4 to download' }, look);
        assert.equal (await page.$$eval ('.brw-kinds:not(.brw-words) button', l => new Set (l.map (e => e.getBoundingClientRect().top)).size), 1, look + ': the kinds on one line');
        assert.equal ((await names ('.brw-new')).length, 5, look);
        const window = await size();

        // Only what is of the kind looked at is offered with it, and the window stays as it was
        await kind ('vehicle');
        assert.deepEqual ([await names ('.brw-list'), await names ('.brw-new')], [[], cars.map (s => s.name)], look);
        assert.match (await page.textContent ('.brw .brw-empty'), /^None of these is installed yet\. The 4 below are free to download\./, look);
        assert.equal (await size(), window, look);

        for (const list of ['fav', 'modelled'])
        {
            await kind (list);
            assert.deepEqual (await names ('.brw-new'), [], look + ', ' + list);
            assert.equal (await size(), window, look + ', ' + list);
        }

        // One arrives: the button counts it, and the rest can still be had
        await kind ('vehicle');
        await fromPlugin ('library', [...library, cars[0]]);
        await fromPlugin ('newer', { canDownload: true, spaces: [...cars.slice (1), hall] });
        await drawn();
        assert.deepEqual (await button(), { says: 'Vehicles1', name: null }, look);
        assert.deepEqual ([await names ('.brw-list'), await names ('.brw-new')], [[cars[0].name], cars.slice (1).map (s => s.name)], look);
        assert.equal (await size(), window, look);
    }

    // A long list of them stays where it was read to while one is on its way
    const many = going => Array.from ({ length: 30 }, (_, i) => ({ ...cars[0], id: 'car-' + i, name: 'Car ' + i, going: i === 20 && going > 0, done: i === 20 ? going : 0 }));
    await fromPlugin ('newer', { canDownload: true, spaces: many (0) });
    await drawn();
    const at = await page.$eval ('.brw .brw-new', e => { e.scrollTop = 400; return e.scrollTop; });
    assert.ok (at > 0);
    await fromPlugin ('newer', { canDownload: true, spaces: many (250000) });
    await drawn();
    assert.equal (await page.textContent ('.brw .brw-dlst'), '50%');
    assert.equal (await page.$eval ('.brw .brw-new', e => e.scrollTop), at);
    assert.deepEqual (errors, []);
});

/** The rooms Look around shows, in the order of their buttons: the view's key, the room's name, and where its space is in the list. */
const roomsAround = () => page.evaluate (() => aroundRooms (st).map (r => ({ key: r.k, room: r.a.room, at: r.i })));

/** What the open Look around window shows, or null. */
const lookShown = () => page.evaluate (() =>
{
    const card = document.querySelector ('.lkd .cbox'), view = document.querySelector ('.lk-v');

    if (! card)
        return null;

    const r = card.getBoundingClientRect(), wide = e => e.scrollWidth > e.clientWidth + 1 || e.getBoundingClientRect().right > r.right - 10;
    return { rooms: [...card.querySelectorAll ('.lk-rooms button')].map (e => e.textContent), room: card.querySelector ('.lk-rooms [aria-pressed="true"]').textContent,
             named: view.getAttribute ('aria-label'), says: view.getAttribute ('aria-valuetext'), credit: card.querySelector ('.ct').textContent, play: card.querySelector ('.cgo').textContent,
             fits: r.left >= 20 && r.top >= 20 && r.right <= 1180 && r.bottom <= 740 && ! [...card.querySelectorAll ('button, .ct')].some (wide) };
});

test ('A recorded room with a view has a button beside its arrows, which opens Look around there, in every look', async () =>
{
    const button = '#live [data-act="look"]';

    for (const look of everyLook)
    {
        await lookOver (look);
        const rooms = await roomsAround(), names = rooms.map (r => r.room);
        assert.equal (new Set (names).size, 6, look);

        for (const space of [...await page.evaluate (() => ['modelled-hall', 'stpauls-ortf', 'algorithm-plate'].map (spaceIndex)), 'mine.wav'])
        {
            await page.evaluate (s => window.__show (s, {}), space);
            assert.equal (await page.$ (button), null, look + ': ' + space + ' has no view');
        }

        for (const [i, { room, at }] of rooms.entries())
        {
            // The mouse is where it last clicked: a control that comes under it would show its tag, over the button
            await page.mouse.move (0, 0);
            await page.evaluate (([space, mode]) => window.__show (space, { mode }), [at, i % 2 ? 'stage' : 'studio']);
            await page.click (button);
            await drawn();
            const { says, credit, ...shown } = await lookShown();
            assert.deepEqual (shown, { rooms: names, room, named: 'View of ' + room, play: 'Hear it', fits: true }, look);
            assert.match (credit, /Photographs? by .+, CC BY 4\.0, .+ toned\.$/, look);

            await page.keyboard.press ('Escape');
            await drawn();
            assert.equal (await lookShown(), null, look);
        }

        // Opened from the keyboard, which is then on the view, and goes back to the button after
        await page.focus (button);
        await page.keyboard.press ('Enter');
        await drawn();
        assert.deepEqual (await whereFocus(), { inDialog: true, body: false, behindInert: true, fid: 'lk-view', act: null }, look);
        await page.keyboard.press ('Escape');
        await drawn();
        assert.equal ((await whereFocus()).act, 'look', look);
        assert.deepEqual (errors, [], look);
    }
});

test ('Look around opens over Spaces, which is as it was after, and shows the other rooms without playing them', async () =>
{
    // Spaces is the same window in every look but for its colours and letters
    for (const look of ['aperture', 'signal', 'vitrine'])
    {
        await lookOver (look);
        const rooms = await roomsAround();
        await page.evaluate (() => window.__show (spaceIndex ('modelled-hall'), { browse: true }));

        // Only the rows of rooms with a view have its button
        const marked = await page.$$eval ('.brw [data-act="look"][data-v]', l => l.map (e => +e.dataset.v));
        assert.deepEqual (marked, await page.evaluate (() => SPACES.flatMap ((s, i) => aroundOf (s) ? [i] : [])), look);

        const last = rooms.at (-1), row = '.brw [data-act="look"][data-v="' + last.at + '"]', list = () => page.$eval ('.brw-list', e => e.scrollTop);
        await page.$eval (row, e => e.scrollIntoView ({ block: 'center' }));
        const at = await list();
        await page.click (row);
        await drawn();
        assert.equal ((await lookShown()).room, last.room, look);
        assert.equal ((await whereFocus()).behindInert, true, look);

        // The buttons of the rooms: another view, and still the space that played
        await page.evaluate (() => { window.__sent = []; });

        for (const { key, room } of rooms)
        {
            await page.click ('.lk-rooms [data-fid="lk-' + key + '"]');
            await drawn();
            const shown = await lookShown();
            assert.deepEqual ([shown.room, shown.play], [room, 'Choose and hear it'], look);
            assert.match (shown.says, /^(Facing the|\d+ degrees (left|right) of the) (stage|loudspeaker)/, look);
        }

        assert.deepEqual (await page.evaluate (() => [SPACES[st.sp].id, window.__sent.filter (([n]) => n !== 'prefs')]), ['modelled-hall', []], look);

        await page.click ('.lkd .cx');
        await drawn();
        assert.equal (await lookShown(), null, look);
        assert.deepEqual ([await list(), await page.evaluate (() => document.activeElement.closest ('.brw') !== null)], [at, true], look);

        // The tool at the bottom of Spaces opens it on the room that plays, or else on the first
        for (const [space, room] of [['modelled-hall', rooms[0].room], ['motus-furnished', 'Motus Room, Furnished']])
        {
            await page.evaluate (id => window.__show (spaceIndex (id), { browse: true }), space);
            await page.click ('.brw [data-act="look"]:not([data-v])');
            await drawn();
            assert.equal ((await lookShown()).room, room, look);
        }

        assert.deepEqual (errors, [], look);
    }
});

test ('Look around reads in every look, over its photographs too', async () =>
{
    const low = [];
    await page.mouse.move (0, 0);

    for (const look of everyLook)
    {
        await lookOver (look);
        await page.evaluate (() => window.__show (spaceIndex ('motus-bare'), {}));

        // The brightest of the views, with the hint over it; a view that didn't come; and why the test sound isn't heard
        for (const [how, act] of [['', () => { lookUsed = false; lookOpen (st.sp); }],
                                  [', not loaded', () => { lookPic.state = 'bad'; }],
                                  [', a message', () => { st.look.msg = 'Your DAW is resting. It runs no audio through Drenched while it\u2019s stopped. Press play in it, then try again.'; }]])
        {
            await page.evaluate (act);
            await page.evaluate (() => window.schedule());
            await page.waitForFunction (() => lookPic && lookPic.state !== 'loading' && ! lookGoal && ! lookRaf, null, { timeout: 10000 });
            await page.waitForTimeout (500);
            assert.ok (await page.evaluate (h => document.querySelector ('.lkd').textContent.includes (h), how ? how[2] === 'n' ? 'This view didn\u2019t load' : 'Your DAW is resting' : 'Drag to look around'), look + how);
            assert.equal ((await lookShown()).fits, true, look + how);
            (await faintWords ('.lkd')).forEach (f => low.push (look + how + ': ' + f));
        }
    }

    assert.deepEqual (low, []);
    assert.deepEqual (errors, []);
});

test ('Look around plays the test sound through the room it shows', async () =>
{
    await lookOver ('aperture');
    await page.evaluate (() => window.__show (spaceIndex ('modelled-hall'), {}));
    await page.evaluate (() => { lookOpen (spaceIndex ('wdr-small-ortf')); window.schedule(); window.__sent = []; });
    await drawn();
    const play = '.lkd [data-act="lookplay"]', says = async state => { await fromPlugin ('listening', state); await drawn(); };

    // Another space: chosen first, and then heard
    await page.click (play);
    assert.deepEqual (await listenedFor(), ['wdr-small-ortf', 'drums']);
    await says ({ state: 'playing', again: false });
    assert.equal ((await lookShown()).play, 'Stop');
    await page.click (play);
    assert.deepEqual ((await listenedFor()).slice (2), ['stop']);
    await says ({ state: 'off', again: false });

    // Now it is the space that plays, as it has been set
    assert.equal ((await lookShown()).play, 'Hear it');
    await page.evaluate (() => { st.size = 130; window.schedule(); window.__sent = []; });
    await drawn();
    await page.click (play);
    assert.deepEqual (await listenedFor(), ['drums']);
    assert.equal (await page.evaluate (() => st.size), 130);

    // Why nothing is heard is said here, where it was asked for
    await says ({ state: 'stopped', again: false });
    assert.match ((await lookShown()).credit, /^Your DAW is resting\./);
    await page.click ('.lk-rooms [data-fid="lk-motus-bare"]');
    await drawn();
    assert.match ((await lookShown()).credit, /^Seen from where the microphone stood\./);
    assert.deepEqual (errors, []);
});

test ('A view turns and zooms by the mouse, the wheel, a pinch and the keys', async t =>
{
    // With motion reduced the view is where it was sent at once
    t.after (() => page.emulateMedia ({ reducedMotion: null }));
    await page.emulateMedia ({ reducedMotion: 'reduce' });
    await lookOver ('aperture');
    await page.evaluate (() => window.__show (spaceIndex ('wdr-small-ortf'), {}));
    await page.click ('#live [data-act="look"]');
    await drawn();

    await page.evaluate (() => { window.__sent = []; });

    const at = () => page.evaluate (() => [st.look.y, st.look.p, st.look.z].map (v => Math.round (v * 10) / 10));
    const near = (got, wanted, what) => assert.ok (got.every ((v, i) => Math.abs (v - wanted[i]) <= 0.2), what + ': ' + got + ', not ' + wanted);
    const middle = await page.$eval ('.lk-v', e => { const r = e.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2, w: r.width }; });
    const front = async () => { await page.click ('.lkd [data-act="lookfront"]'); await page.evaluate (() => { st.look.z = 85; window.schedule(); }); await drawn(); };
    near (await at(), [0, 0, 85], 'as it opens');
    assert.equal (await page.$eval ('.lk-t', e => e.classList.contains ('off')), false, 'the hint is there');

    // The mouse takes hold of the room: what is under it goes with it
    const degrees = px => px * 2 * Math.tan (85 / 2 * Math.PI / 180) / middle.w * 180 / Math.PI;
    await page.mouse.move (middle.x, middle.y);
    await page.mouse.down();
    await page.mouse.move (middle.x - 60, middle.y + 40);
    near (await at(), [degrees (60), degrees (40), 85], 'dragged to the left and down');
    await drawn();
    assert.match ((await lookShown()).says, /^\d degrees right of the stage, \d degrees up$/);
    await page.mouse.up();
    await page.mouse.move (middle.x + 200, middle.y);
    near (await at(), [degrees (60), degrees (40), 85], 'let go, it stays');
    assert.equal (await page.$eval ('.lk-t', e => e.classList.contains ('off')), true, 'the hint has gone');
    await front();

    // The wheel zooms, up for closer, and sideways turns
    await page.mouse.move (middle.x, middle.y);
    await turn (0, -100);
    near (await at(), [0, 0, 85 * Math.exp (-0.12)], 'the wheel up');
    await turn (0, 100);
    near (await at(), [0, 0, 85], 'and down again');
    await turn (118, 0);
    near (await at(), [118 * 85 / 1118, 0, 85], 'the wheel to the right');
    await front();

    // A pinch: a wheel with Ctrl from most trackpads, gestures of its own from a Mac's
    const send = (type, more) => page.evaluate (([n, m]) => { const v = document.querySelector ('.lk-v'), wheel = n === 'wheel', e = wheel ? new WheelEvent (n, { bubbles: true, cancelable: true, ...m }) : Object.assign (new Event (n, { bubbles: true, cancelable: true }), m); v.dispatchEvent (e); return e.defaultPrevented; }, [type, more]);
    assert.ok (await send ('wheel', { ctrlKey: true, deltaY: -10 }), 'the page itself does not zoom');
    near (await at(), [0, 0, 85 * Math.exp (-0.1)], 'pinched open');
    await front();
    assert.ok (await send ('gesturestart', { scale: 1 }));
    assert.ok (await send ('gesturechange', { scale: 1.25 }));
    near (await at(), [0, 0, 68], 'pinched open on a Mac');
    assert.ok (await send ('gesturechange', { scale: 1.7 }));
    assert.ok (await send ('gestureend', { scale: 1.7 }));
    near (await at(), [0, 0, 50], 'and further');
    await front();

    // The keys, wherever in the window the keyboard is; a click leaves it on the window itself
    for (const [key, wanted] of [['ArrowRight', [6, 0, 85]], ['ArrowUp', [6, 6, 85]], ['Shift+ArrowLeft', [5, 6, 85]], ['ArrowDown', [5, 0, 85]], ['+', [5, 0, 74.8]], ['-', [5, 0, 85]], ['Home', [0, 0, 85]]])
    {
        await page.keyboard.press (key);
        near (await at(), wanted, key);
    }

    // The buttons, which say when there is no further to go
    const ends = () => page.$$eval ('.lk-z button', l => l.map (e => e.getAttribute ('aria-disabled')));
    assert.deepEqual (await ends(), ['false', 'false']);

    for (let i = 0; i < 5; ++i)
        await page.click ('.lkd [data-act="lookin"]', { force: true });

    near (await at(), [0, 0, 40], 'as close as it goes');
    assert.deepEqual (await ends(), ['false', 'true']);

    for (let i = 0; i < 6; ++i)
        await page.click ('.lkd [data-act="lookout"]', { force: true });

    near (await at(), [0, 0, 100], 'as wide as it goes');
    assert.deepEqual (await ends(), ['true', 'false']);

    // All the way round, a turn at a time, and back at the front: what is said and drawn keeps to half a turn either way
    await front();
    const said = [];

    for (let i = 0; i < 60; ++i)
    {
        await page.keyboard.press ('ArrowRight');
        said.push (await page.evaluate (() => [+document.querySelector ('.lk-v').getAttribute ('aria-valuenow'), document.querySelector ('.lk-v').getAttribute ('aria-valuetext')]));
    }
    assert.deepEqual ([said[14], said[29], said[44], said[59]], [[90, '90 degrees right of the stage'], [-180, 'Facing away from the stage'], [-90, '90 degrees left of the stage'], [0, 'Facing the stage']]);
    assert.ok (said.every (([v]) => v >= -180 && v <= 180));

    // It only looks: nothing of this is told to the plugin
    assert.deepEqual (await page.evaluate (() => window.__sent), []);
    assert.deepEqual (errors, []);
});

test ('A view comes in with a short turn, glides on when let go, and rests', async () =>
{
    await page.emulateMedia ({ reducedMotion: 'no-preference' });
    await lookOver ('aperture');
    await page.evaluate (() => window.__show (spaceIndex ('motus-bare'), {}));
    await page.click ('#live [data-act="look"]');
    const rests = () => page.waitForFunction (() => ! lookGoal && ! lookRaf && ! lookDrag, null, { timeout: 5000 });
    await page.waitForFunction (() => st.look.y < -1, null, { timeout: 5000 });
    await rests();
    assert.deepEqual (await page.evaluate (() => [st.look.y, st.look.p, st.look.z]), [0, 0, 85]);

    // Thrown to the left it goes on to the right a little after the mouse has let go
    const box = await page.$eval ('.lk-v', e => { const r = e.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; });
    await page.mouse.move (box.x, box.y);
    await page.mouse.down();
    await page.mouse.move (box.x - 150, box.y, { steps: 6 });
    const held = await page.evaluate (() => st.look.y);
    await page.mouse.up();
    await rests();
    const [ended, wide] = await page.evaluate (() => [st.look.y, st.look.z]);
    assert.ok (held > 5 && ended > held + 1 && ended < held + 151, 'let go at ' + held + ', it rests at ' + ended);
    assert.equal (wide, 85);

    // Closed while it turns, nothing is left running
    await page.keyboard.press ('ArrowRight');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.deepEqual (await page.evaluate (() => [st.look, lookGoal, lookRaf, lookPic, lookGl]), [null, null, 0, null, null]);
    assert.deepEqual (errors, []);
});

test ('No view runs past the edges of its photographs, however far it is turned or zoomed', async () =>
{
    await open ('aperture');
    const worst = await page.evaluate (() =>
    {
        // Along the edge of many views: where the ray through each point goes, worked out here by turning the ray itself
        const rad = Math.PI / 180, out = {};
        let seed = 7;
        const rnd = () => (seed = seed * 16807 % 2147483647) / 2147483647;

        for (const [key, a] of Object.entries (AROUND))
        {
            let over = -Infinity;

            for (let i = 0; i < 4000; ++i)
            {
                const v = lookKeep ({ y: rnd() * 800 - 400, p: rnd() * 240 - 120, z: rnd() * 170 }, a), w = Math.tan (v.z * rad / 2), h = w * LOOK_H / LOOK_W;

                for (let k = 0; k < 48; ++k)
                {
                    const side = k >> 2 & 3, t = (k % 12) / 5.5 - 1, x = side > 1 ? t * w : side ? w : -w, y = side < 2 ? t * h : side > 2 ? h : -h;
                    const up = y * Math.cos (v.p * rad) + Math.sin (v.p * rad), ahead = Math.cos (v.p * rad) - y * Math.sin (v.p * rad);
                    const high = Math.atan2 (up, Math.hypot (x, ahead)) / rad, round = v.y + Math.atan2 (x, ahead) / rad;
                    over = Math.max (over, high - a.up, - a.low - high, a.wide < 360 ? Math.abs (round) - a.wide / 2 : -Infinity);
                }
            }

            out[key] = over;
        }

        return out;
    });

    assert.equal (Object.keys (worst).length, 6);
    assert.deepEqual (Object.entries (worst).filter (([, over]) => over > 0.01), []);
});

/** A page of its own that has the interface from an address, as the plugin gives it, and not from a file: only then may a picture be drawn with WebGL. */
async function servedPage()
{
    const files = new Map(), types = { html: 'text/html', css: 'text/css', js: 'text/javascript', woff2: 'font/woff2', jpg: 'image/jpeg', png: 'image/png', svg: 'image/svg+xml', json: 'application/json', webp: 'image/webp' };

    for (const f of fs.readdirSync (path.resolve (here, '../../source/ui'), { recursive: true, withFileTypes: true }))
        if (f.isFile())
            files.set (f.name, path.join (f.parentPath, f.name));

    const served = await browser.newPage ({ viewport: { width: 1200, height: 760 }, reducedMotion: 'reduce' });
    await served.addInitScript (fakePlugin);
    await served.route ('https://juce.backend/**', route =>
    {
        const file = files.get (path.basename (new URL (route.request().url()).pathname));
        return file ? route.fulfill ({ path: file, contentType: types[path.extname (file).slice (1)] }) : route.fulfill ({ status: 404 });
    });
    return served;
}

test ('A view is drawn from its photographs, each point where it belongs, and without a seam', async t =>
{
    const served = await servedPage(), wrong = [];
    t.after (() => served.close());
    served.on ('pageerror', e => wrong.push (String (e)));
    served.on ('console', m => { if (m.type() === 'error') wrong.push (m.text()); });
    await served.goto ('https://juce.backend/index.html#aperture');
    await served.evaluate (l => setLibrary (l), JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8')));

    // Looks from the room that is open, and gives the view as it was drawn and the photographs, as pictures to measure
    await served.evaluate (() =>
    {
        const copy = (from, w, h) => { const c = document.createElement ('canvas'); c.width = w; c.height = h; const x = c.getContext ('2d', { willReadFrequently: true }); x.drawImage (from, 0, 0, w, h); return x.getImageData (0, 0, w, h); };

        window.__view = (y, p, z, w = lookGl.cv.width, h = lookGl.cv.height) =>
        {
            Object.assign (st.look, lookKeep ({ y, p, z }, AROUND[st.look.k]));
            lookGl.drawn = '';
            lookPaint();
            return copy (lookGl.cv, w, h);
        };

        window.__strip = () => copy (lookPic.img, lookPic.img.naturalWidth, lookPic.img.naturalHeight);
        window.__held = () => copy (lookGl.cv, 40, 20).data.reduce ((sum, v, i) => sum + (i % 4 < 3 ? v : 0), 0) / 2400;

        // The colour round a point; past the last column of a strip that goes all the way round comes its first
        window.__colour = (im, x, y) =>
        {
            const sum = [0, 0, 0], r = 3;

            for (let i = -r; i <= r; ++i)
                for (let j = -r; j <= r; ++j)
                    for (let k = 0; k < 3; ++k)
                        sum[k] += im.data[((Math.round (y) + j) * im.width + ((Math.round (x) + i) % im.width + im.width) % im.width) * 4 + k] / (2 * r + 1) ** 2;

            return sum;
        };
    });

    const rooms = await served.evaluate (() => aroundRooms (st).map (r => [r.k, r.i, AROUND[r.k].wide]));
    assert.equal (rooms.length, 6);

    for (const [key, at, wide] of rooms)
    {
        await served.evaluate (i => { lookOpen (i); window.schedule(); }, at);
        await served.waitForFunction (k => lookPic && lookPic.k === k && lookPic.state === 'ready' && lookGl && lookGl.k === k, key, { timeout: 20000 });
        assert.equal (await served.evaluate (() => document.querySelector ('.lk-f') === null && document.querySelector ('.lk-c').classList.contains ('on')), true, key + ' slides');

        // The canvas still holds the view long after it was drawn (see lookBegin)
        await served.waitForTimeout (200);
        assert.ok (await served.evaluate (() => window.__held()) > 10, key + ': the canvas lost its drawing');

        // Against the photographs where each point's ray goes, which is worked out here: the middle one of the differences, and the
        // ninth of ten. As it should be, they are below 2 and 12; a degree off, every room has a view that is over the limits.
        for (const [y, p, z] of [[0, 0, 85], [180, 0, 60], [75, 12, 50], [-110, -10, 70]])
        {
            const off = await served.evaluate (([y, p, z]) =>
            {
                const view = window.__view (y, p, z, LOOK_W, LOOK_H), strip = window.__strip(), a = AROUND[st.look.k], v = st.look, rad = Math.PI / 180, w = Math.tan (v.z * rad / 2), h = w * LOOK_H / LOOK_W, out = [];

                for (let i = -4; i <= 4; ++i)
                    for (let j = -2; j <= 2; ++j)
                    {
                        const x = i / 4.4 * w, up = j / 2.4 * h * Math.cos (v.p * rad) + Math.sin (v.p * rad), ahead = Math.cos (v.p * rad) - j / 2.4 * h * Math.sin (v.p * rad);
                        const round = v.y + a.wide / 2 + Math.atan2 (x, ahead) / rad, high = Math.atan2 (up, Math.hypot (x, ahead)) / rad;
                        const seen = window.__colour (view, (1 + i / 4.4) / 2 * view.width, (1 - j / 2.4) / 2 * view.height);
                        const there = window.__colour (strip, round / a.wide * strip.width, (a.up - high) / (a.up + a.low) * strip.height);
                        out.push (Math.max (...seen.map ((c, k) => Math.abs (c - there[k]))));
                    }

                out.sort ((m, n) => m - n);
                return [out[22], out[40]];
            }, [y, p, z]);
            assert.ok (off[0] < 3 && off[1] < 18, key + ' at ' + [y, p, z] + ': off by ' + off.map (v => v.toFixed (1)));
        }

        if (wide < 360)
            continue;

        // Behind the front the strip's two ends meet: from column to column no more changes there than elsewhere
        const [seam, elsewhere] = await served.evaluate (() =>
        {
            const view = window.__view (180, 0, 50), w = view.width, step = i => { let s = 0; for (let j = 0; j < view.height; ++j) for (let k = 0; k < 3; ++k) s += Math.abs (view.data[(j * w + i) * 4 + k] - view.data[(j * w + i + 1) * 4 + k]); return s / view.height / 3; };
            const steps = Array.from ({ length: 601 }, (_, i) => step ((w >> 1) - 300 + i)), others = [...steps.slice (0, 292), ...steps.slice (309)].sort ((m, n) => m - n);
            return [Math.max (...steps.slice (295, 306)), others[Math.floor (others.length * 0.95)]];
        });
        assert.ok (seam < elsewhere, key + ': a step of ' + seam.toFixed (1) + ' at the seam, ' + elsewhere.toFixed (1) + ' elsewhere');
    }

    assert.deepEqual (wrong, []);
});

/** What the open Through window shows, or null: what is chosen in it, where its one Tab stop is, and what of it doesn't fit. */
const throughShown = () => page.evaluate (() =>
{
    const card = document.querySelector ('.thd .cbox');

    if (! card)
        return null;

    const r = card.getBoundingClientRect(), tiles = [...card.querySelectorAll ('.th')], names = l => l.map (e => e.textContent), text = q => card.querySelector (q)?.textContent ?? '';
    const cut = e => { const b = e.getBoundingClientRect(); return e.scrollWidth > e.clientWidth + 1 || e.scrollHeight > e.clientHeight + 1 || b.left < r.left + 10 || b.right > r.right - 10 || b.top < r.top || b.bottom > r.bottom - 6; };
    return { on: names (tiles.filter (e => e.getAttribute ('aria-pressed') === 'true')), stop: names (tiles.filter (e => e.tabIndex === 0)), says: text ('.ct'),
             ends: names ([...card.querySelectorAll ('.th-a > span')]), amount: card.querySelector ('.th-a .ro')?.value ?? '', play: text ('.cgo'),
             fits: r.left >= 20 && r.top >= 20 && r.right <= 1180 && r.bottom <= 740,
             cut: [...card.querySelectorAll ('.th, .th span, h2, h3, .chd p, .ct, .cft button, .th-a > span')].filter (cut).map (e => e.textContent) };
});

/** The button that opens it, among the actions of a look. */
const throughButton = '#live [data-act="thru"]:not(.shi)';

test ('Through opens from its button in every look, and shows whole what the sound can be played through', async () =>
{
    const faint = [], weak = [];

    for (const look of everyLook)
    {
        await lookOver (look);
        await page.mouse.move (0, 0);
        await page.evaluate (() => window.__show (spaceIndex ('wdr-large-ortf'), {}));
        await page.focus (throughButton);
        await page.keyboard.press ('Enter');
        await drawn();

        // The keyboard is on the first of the pictures, and the window behind can't be reached
        assert.deepEqual (await whereFocus(), { inDialog: true, body: false, behindInert: true, fid: 'thing-1', act: 'thing' }, look);
        const names = await page.$$eval ('.thd .th', l => l.map (e => e.textContent));
        assert.deepEqual (names, await page.evaluate (() => THINGS.slice (1).map (t => t[0])), look);
        assert.deepEqual (await page.$$eval ('.thd .th-w', l => l.map (e => [document.getElementById (e.getAttribute ('aria-labelledby')).textContent, e.children.length])), [['Loudspeakers', 18], ['In the way', 6]], look);

        // Nothing chosen; the longest of what the foot can hold; and why the test sound isn't heard
        const longest = await page.evaluate (() => THINGS.reduce ((best, t, i) => i && t[2].length > THINGS[best][2].length ? i : best, 1));
        const wide = await page.evaluate (() => THINGS.reduce ((best, t, i) => (t[3] || []).join ('').length > (THINGS[best][3] || []).join ('').length ? i : best, 1));

        for (const [how, change] of [['nothing chosen', {}], ['the longest words', { thing: longest }], ['the longest ends', { thing: wide }],
                                     ['a message', { thing: wide, thruMsg: 'Your DAW is resting. It runs no audio through Drenched while it\u2019s stopped. Press play in it, then try again.' }]])
        {
            await page.evaluate (c => { Object.assign (st, c); window.schedule(); }, change);
            await page.waitForTimeout (150);
            const { fits, cut } = await throughShown();
            assert.deepEqual ([fits, cut], [true, []], look + ', ' + how);
            (await faintWords ('.thd')).forEach (f => faint.push (look + ', ' + how + ': ' + f));
        }

        // Where the keyboard is shows round a picture, on the one chosen too
        for (const thing of [2, wide])
        {
            await page.evaluate (t => { st.thing = t; window.schedule(); }, wide);
            await drawn(); // a redraw puts the keyboard back where it was, and would bring the ring back too
            await page.focus ('.thd .th[data-v="' + thing + '"]');
            const ring = await focusRing();

            if (ring.count < 2 * (ring.w + ring.h))
                weak.push (look + ', ' + (thing === wide ? 'chosen' : 'not chosen') + ': ' + ring.count + ' of ' + Math.round (2 * (ring.w + ring.h)));
        }

        await page.keyboard.press ('Escape');
        await drawn();
        assert.equal (await throughShown(), null, look);
        assert.equal ((await whereFocus()).act, 'thru', look);
        assert.deepEqual (errors, [], look); // a picture that isn't there too
    }

    assert.deepEqual ([faint, weak], [[], []]);
});

test ('Through: a thing is chosen, turned up and taken away, with the mouse and with the keys', async () =>
{
    const through = async () => (await sentWith ('params', 'through')).at (-1).through, forget = () => page.evaluate (() => { window.__sent = []; });
    const tile = n => '.thd .th[data-v="' + n + '"]', nothing = 'Nothing: the sound goes into the space as it is.';
    const mark = () => page.evaluate (sel => document.querySelector (sel + ' .ovr')?.title ?? '', throughButton);

    await page.goto ('about:blank');
    await open ('aperture');
    assert.equal (await mark(), '');
    await page.click (throughButton);
    await drawn();
    let shown = await throughShown();
    assert.deepEqual ([shown.on, shown.stop, shown.says, shown.ends, shown.play], [[], ['Telephone'], nothing, [], 'Hear it']);

    // Chosen, it is sent once, and its amount is offered between words of its own
    await forget();
    await page.click (tile (1));
    assert.equal (await through(), 1);
    await drawn();
    shown = await throughShown();
    assert.deepEqual ([shown.on, shown.stop, shown.ends, shown.amount], [['Telephone'], ['Telephone'], ['A touch', 'All the way'], '100%']);
    assert.match (shown.says, /telephone/);
    await page.click (tile (19));
    await drawn();
    assert.equal (await through(), 19);
    assert.deepEqual ((await throughShown()).ends, ['Open', 'Shut']);
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n, p]) => n === 'params' && 'throughAmount' in p)), [], 'its amount was all the way already');

    // Its amount, typed and by the keys
    await page.fill ('.thd input[data-type="thingAmt"]', '40');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'throughAmount')).at (-1).throughAmount, 40);
    await page.focus ('.thd .sl[data-knob="thingAmt"]');
    await forget();
    await page.keyboard.press ('ArrowRight');
    assert.equal ((await sentWith ('params', 'throughAmount')).at (-1).throughAmount, 42);

    // Pressed again it is taken away, and so it is by Off; the amount stays for the next
    await forget();
    await page.click (tile (19));
    assert.equal (await through(), 0);
    await drawn();
    shown = await throughShown();
    assert.deepEqual ([shown.on, shown.says, shown.ends], [[], nothing, []]);
    await page.click (tile (4));
    await drawn();
    assert.equal ((await throughShown()).amount, '42%');
    await page.click ('.thd [data-act="thingoff"]');
    assert.equal (await through(), 0);

    // With the amount at nothing a thing chosen would not be heard, so it comes back up
    await page.evaluate (() => { st.thingAmt = 0; window.schedule(); });
    await forget();
    await page.click (tile (5));
    assert.deepEqual ([await through(), (await sentWith ('params', 'throughAmount')).at (-1).throughAmount], [5, 100]);
    await page.click ('.thd [data-act="thingoff"]');
    await drawn();

    // The keys go among the pictures, as they stand on the screen, and only Enter or Space chooses
    await page.focus (tile (1));
    await forget();
    const at = async () => { const s = await throughShown(); return [await page.evaluate (() => +document.activeElement.dataset.v), s.stop.length]; };

    for (const [key, to] of [['ArrowRight', 2], ['ArrowDown', 8], ['ArrowLeft', 7], ['ArrowUp', 1], ['ArrowUp', 1], ['ArrowLeft', 1], ['End', 24], ['ArrowRight', 24], ['ArrowDown', 24], ['ArrowUp', 18], ['ArrowRight', 19], ['Home', 1], ['ArrowDown', 7]])
    {
        await page.keyboard.press (key);
        await drawn();
        assert.deepEqual (await at(), [to, 1], key);
    }

    const place = await page.$$eval ('.thd .th', l => l.map (e => e.getBoundingClientRect()).map (r => [Math.round (r.left), Math.round (r.top)]));
    assert.deepEqual ([place[0][0] === place[6][0], place[0][1] < place[6][1], place[17][0] === place[23][0], place[17][1] < place[18][1]], [true, true, true, true], 'Down goes to the one below');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n]) => n === 'params')), [], 'the arrow keys choose nothing');
    await page.keyboard.press ('Enter');
    assert.equal (await through(), 7);

    // Tab goes from the pictures to what is under them, and back to the same one
    await drawn();
    await page.keyboard.press ('Tab');
    assert.equal (await page.evaluate (() => document.activeElement.closest ('.th-w')), null);
    await page.keyboard.press ('Shift+Tab');
    assert.deepEqual (await at(), [7, 1]);
    assert.deepEqual (errors, []);
});

test ('Through follows the host, and its button shows that it is in use, in every look', async () =>
{
    const mark = () => page.evaluate (sel => document.querySelector (sel + ' .ovr')?.title ?? '', throughButton);

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        assert.equal (await mark(), '', look);

        // By its place in the list, as the plugin counts; more than there are is the last
        for (const [params, name] of [[{ through: 5 }, 'Pocket radio'], [{ through: 24 }, 'Under water'], [{ through: 60 }, 'Under water'], [{ throughAmount: 0 }, ''], [{ throughAmount: 3, through: 13 }, 'Jukebox'], [{ through: 0 }, '']])
        {
            await fromPlugin ('state', { params });
            await drawn();
            assert.equal (await mark(), name, look + ': ' + JSON.stringify (params));
        }

        assert.deepEqual (errors, [], look);
    }

    // An open window follows as well
    await page.click (throughButton);
    await fromPlugin ('state', { params: { through: 23, throughAmount: 25 } });
    await drawn();
    const { on, ends, amount } = await throughShown();
    assert.deepEqual ([on, ends, amount], [['Parked car'], ['Windows down', 'Windows up'], '25%']);
    assert.deepEqual (errors, []);
});

test ('Through plays the test sound through what is chosen, and says why it can\'t be heard', async () =>
{
    const forget = () => page.evaluate (() => { window.__sent = []; }), says = async state => { await fromPlugin ('listening', state); await drawn(); };
    const play = '.thd [data-act="thingplay"]';

    for (const look of ['aperture', 'signal', 'folio'])
    {
        await page.goto ('about:blank');
        await open (look);
        await page.$eval (throughButton, e => e.click());
        await page.click ('.thd .th[data-v="3"]');
        await forget();
        await page.click (play);
        assert.deepEqual (await listenedFor(), ['drums'], look);
        await says ({ state: 'playing', again: false });
        assert.deepEqual ([(await throughShown()).play, await page.getAttribute (play, 'aria-pressed')], ['Stop', 'true'], look);

        // Another thing chosen while it sounds is heard at once; another sound plays in its place
        await forget();
        await page.click ('.thd .th[data-v="4"]');
        assert.deepEqual (await listenedFor(), [], look);
        await page.selectOption ('.thd [data-snd]', 'voice');
        assert.deepEqual (await listenedFor(), ['voice'], look);
        await forget();
        await page.click (play);
        assert.deepEqual (await listenedFor(), ['stop'], look);
        await drawn();
        assert.equal ((await throughShown()).play, 'Hear it', look);

        // A host at rest: said where the button is, until something is asked for again
        await page.click (play);
        await says ({ state: 'stopped', again: false });
        assert.match ((await throughShown()).says, /^Your DAW is resting\./, look);
        await page.click (play);
        await drawn();
        assert.match ((await throughShown()).says, /hand-held radio/, look);
        await says ({ state: 'stopped', again: false });
        await page.keyboard.press ('Escape');
        await drawn();
        await page.$eval (throughButton, e => e.click());
        await drawn();
        assert.match ((await throughShown()).says, /hand-held radio/, look + ', opened again');
        assert.deepEqual (errors, [], look);
    }
});

test ('Through has a row in All parameters in every look, with a button that names what is chosen', async () =>
{
    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await page.evaluate (() => document.fonts.ready);

        // Whatever it is called, its name is whole and the row keeps its one line
        for (let thing = 0; thing < 25; ++thing)
        {
            await page.evaluate (t => { st.thing = t; window.schedule(); }, thing);
            await drawn();
            const place = await page.evaluate (() =>
            {
                const box = e => e.getBoundingClientRect(), input = document.querySelector ('.adv input[data-fid="ro-thingAmt"]'), row = input.closest ('.row'), chip = row.querySelector ('.thb');
                input.scrollIntoView ({ block: 'nearest' });
                const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
                return { row: inside (box (row), box (row.closest ('.adv'))), chip: inside (box (chip), box (row)) && box (chip).left >= box (input).right - 0.5, whole: chip.scrollWidth <= chip.clientWidth + 1,
                         label: row.firstElementChild.textContent, name: chip.textContent, lit: ! chip.classList.contains ('off'), oneLine: box (row).height <= box (row.nextElementSibling).height + 1 };
            });
            assert.deepEqual (place, { row: true, chip: true, whole: true, label: 'Through', name: await page.evaluate (t => THINGS[t][0], thing), lit: thing > 0, oneLine: true }, look);
        }
    }

    // Its amount can be typed, and the button opens the window, which gives the keyboard back to it
    await page.evaluate (() => { window.__sent = []; });
    assert.equal (await shown ('ro-thingAmt'), '100%');
    await page.fill ('.adv input[data-fid="ro-thingAmt"]', '60');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'throughAmount')).at (-1).throughAmount, 60);
    await page.focus ('.adv .thb');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.deepEqual ((await throughShown()).on, ['Under water']);
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.matches ('.adv .thb')), true);
    assert.deepEqual (errors, []);
});

/** What the standalone app says of itself (AppDesk::state), with some of it changed. */
const appSays = (changes = {}) => ({ input: 'off', heard: '', microphone: 'Desk Microphone', output: 'Desk Speakers', rate: 48000, buffer: 480, session: { back: false }, ...changes });

/** What there is to choose from in Audio settings, which the app says while they are open. */
const appChoices = (changes = {}) => ({ drivers: ['Shared Audio'], driver: 'Shared Audio',
                                        outputs: ['Desk Speakers', 'Headphones', 'Studio Box'], output: '', outputSystem: 'Desk Speakers', outputOptions: [{ v: '0:2', name: '1 + 2' }], outputChannels: '0:2',
                                        inputs: ['Desk Microphone', 'Studio Box'], input: '', inputSystem: 'Desk Microphone', inputOptions: [{ v: '0:1', name: '1' }], inputChannels: '0:1',
                                        rates: [44100, 48000, 96000], rate: 0, buffers: [64, 256, 480, 1024], buffer: 0, ...changes });

/** Opens a look as the standalone app has it on this platform, with its session's tempo (0 for one without). Its page stands in for
    the usual one until the test is over. */
async function openApp (t, look, changes = {}, platform = 'Linux x86_64', tempo = 120)
{
    if (page.appOn !== platform)
    {
        const usual = page.insteadOf ?? page, app = await pageFor (796, platform);
        page = Object.assign (app, { appOn: platform, insteadOf: usual });
        t.after (async () => { await app.close(); page = usual; });
    }

    await page.addInitScript (([app, tempo]) => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: { tempo }, prefs: { helpTags: false }, tipsSeen: true, library: [], app }] }; }, [appSays (changes), tempo]);
    await page.goto ('about:blank');
    await open (look);
}

/** What the page has told the app since this was last asked, but for the colour of its title bar. */
const toldApp = () => page.evaluate (() =>
{
    const told = window.__sent.filter (([name, message]) => name === 'app' && message.do !== 'wear').map (([, message]) => message);
    window.__sent.length = 0;
    return told;
});

const appAnswers = async (changes) => { await fromPlugin ('app', appSays (changes)); await drawn(); };
const noteShown = () => page.evaluate (() => (st.note || '').replace (/<[^>]*>/g, ''));

test ('The standalone app has a strip under the screen, whole in every look and scaled with it; a plugin has none', async (t) =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    assert.equal (await page.$ ('.desk'), null);

    const parts = () => page.evaluate (() => [...document.getElementById ('live').children].map (e => { const r = e.getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom].map (Math.round); }));
    const places = () => page.$$eval ('.desk button, .desk select, .desk input', all => all.map (e => { const r = e.getBoundingClientRect(); return [e.dataset.fid, Math.round (r.left)]; }));
    const names = () => page.$$eval ('.desk em', all => all.map (e => [e.textContent, e.scrollWidth > e.clientWidth]));
    const long = 'A sound device with a name far too long for any strip';
    const weak = [];

    for (const look of everyLook)
    {
        await openApp (t, look, { input: 'on', heard: 'Desk Microphone', session: { back: true } });
        assert.deepEqual (await parts(), [[0, 0, 1200, 760], [0, 760, 1200, 796]], look);
        assert.deepEqual (await names(), [['Desk Microphone', false], ['Desk Speakers', false]], look);
        assert.deepEqual (await page.evaluate (brokenOnScreen, '.desk'), [], look);
        assert.deepEqual (await faintWords ('.desk'), [], look);

        // Tab goes round it as well, and each control shows that it has the keyboard
        const first = await page.$eval ('.desk button', e => { const all = [...document.querySelectorAll ('#live button, #live input, #live select, #live [tabindex]')].filter (x => x.tabIndex >= 0 && ! x.closest ('[inert]') && x.getClientRects().length); all[all.indexOf (e) - 1].focus(); return e.dataset.fid; });
        const reached = [];

        for (let i = 0; i < 10; ++i)
        {
            await page.keyboard.press ('Tab');
            const ring = await focusRing();
            reached.push (ring.id);

            if (ring.count < 2 * (ring.w + ring.h))
                weak.push (look + ' ' + ring.id + ': ' + ring.count + ' of ' + Math.round (2 * (ring.w + ring.h)));
        }

        assert.deepEqual (reached, [first, 'app-play', 'app-snd', 'app-tempo', 'apptap', 'appnew', 'appopen', 'appsave', 'appback', 'audio'], look);

        // Names too long for it end in dots, and move nothing
        const before = await places();
        await appAnswers ({ input: 'on', heard: long, output: long, rate: 44100, session: { back: true } });
        assert.deepEqual (await places(), before, look);
        assert.deepEqual (await names(), [[long, true], [long, true]], look);
        assert.deepEqual (await page.evaluate (brokenOnScreen, '.desk'), [], look + ', long names');
    }

    assert.deepEqual (weak, []);

    // Another size of the window: the two are one picture, in its middle where the window's shape is another
    for (const [width, height, ...wanted] of [[900, 597, [0, 0, 900, 570], [0, 570, 900, 597]], [1200, 996, [0, 100, 1200, 860], [0, 860, 1200, 896]], [2400, 796, [600, 0, 1800, 760], [600, 760, 1800, 796]]])
    {
        await page.setViewportSize ({ width, height });
        await drawn();
        assert.deepEqual (await parts(), wanted, width + ' by ' + height);
        await page.evaluate (() => rigEnv.render());
        assert.deepEqual (await parts(), wanted, width + ' by ' + height + ', drawn again');
    }

    assert.deepEqual (errors, []);
});

test ('The app\'s strip switches the input, plays a test sound and sees to the session', async (t) =>
{
    await openApp (t, 'folio');
    const input = () => page.$eval ('[data-fid="app-in"]', e => [e.getAttribute ('aria-checked'), e.textContent, ! ! document.querySelector ('.dk-m')]);
    const click = async fid => { await page.click ('.desk [data-fid="' + fid + '"]'); await drawn(); };

    // The switch shows what the app answers, not what was asked for
    assert.deepEqual (await input(), ['false', 'InputOff', false]);
    await toldApp();
    await click ('app-in');
    assert.deepEqual (await toldApp(), [{ do: 'input', on: true }]);
    assert.deepEqual (await input(), ['false', 'InputOff', false]);
    await appAnswers ({ input: 'asking' });
    assert.deepEqual (await input(), ['true', 'InputWaiting for macOS', false]);
    await appAnswers ({ input: 'on', heard: 'Desk Microphone' });
    assert.deepEqual (await input(), ['true', 'InputDesk Microphone', true]);
    assert.match (await noteShown(), /^Your input is on\. Use headphones/);

    // Its level, under its name
    const level = () => page.$eval ('.dk-m i', e => e.getBoundingClientRect().width / e.parentNode.getBoundingClientRect().width);
    await fromPlugin ('meters', { inL: -60, inR: -60, outL: -60, outR: -60, mic: -6 });
    const loud = await level();
    await fromPlugin ('meters', { inL: -60, inR: -60, outL: -60, outR: -60, mic: -60 });
    assert.ok (loud > 0.7 && loud < 1 && await level() < 0.01, 'the level: ' + loud + ', then ' + await level());

    await click ('app-in');
    assert.deepEqual (await toldApp(), [{ do: 'input', on: false }]);
    await appAnswers();
    assert.deepEqual ([await input(), await noteShown()], [['false', 'InputOff', false], '']);

    // The test sound, chosen and played here as in Spaces
    await page.selectOption ('.desk [data-snd]', 'voice');
    await page.evaluate (() => { window.__sent = []; });
    await click ('app-play');
    assert.deepEqual (await listenedFor(), ['voice, on and on']);
    await fromPlugin ('listening', { state: 'playing', again: true });
    await drawn();
    assert.equal (await page.getAttribute ('[data-fid="app-play"]', 'aria-pressed'), 'true');
    assert.match (await noteShown(), /^Test sound: voice\. Press Space or the button again to stop\.$/);
    await page.evaluate (() => { window.__sent = []; });
    await click ('app-play');
    assert.deepEqual (await listenedFor(), ['stop']);

    // The session. Go back does nothing until there is one to go back to
    await toldApp();
    await click ('appnew');
    await click ('appopen');
    await click ('appsave');
    await page.click ('.desk [data-fid="appback"]', { force: true });
    assert.deepEqual (await toldApp(), [{ do: 'new' }, { do: 'open' }, { do: 'save' }]);
    assert.equal (await page.getAttribute ('[data-fid="appback"]', 'aria-disabled'), 'true');
    await appAnswers ({ session: { back: true, said: { n: 1, title: 'Choir <1> is open.', text: 'Go back returns to the session before it.', failed: false } } });
    assert.equal (await noteShown(), 'Choir &lt;1&gt; is open. Go back returns to the session before it.');
    assert.equal (await page.$eval ('#say', e => e.textContent), 'Choir <1> is open. Go back returns to the session before it.');
    await click ('appback');
    assert.deepEqual (await toldApp(), [{ do: 'back' }]);

    // What was said of a session is said once, and a failure at once to a screen reader
    await page.evaluate (() => { st.note = null; schedule(); });
    await appAnswers ({ rate: 44100, session: { back: true, said: { n: 1, title: 'Choir <1> is open.', text: 'Go back returns to the session before it.', failed: false } } });
    assert.equal (await noteShown(), '');
    await appAnswers ({ session: { back: true, said: { n: 2, title: 'That is a preset.', text: 'Open it in Presets, or drop it on this window.', failed: true } } });
    assert.equal (await page.$eval ('#say-err', e => e.textContent), 'That is a preset. Open it in Presets, or drop it on this window.');

    // No audio output at all
    await appAnswers ({ output: '', rate: 0, buffer: 0 });
    assert.equal (await page.$eval ('.desk .out', e => e.textContent), 'No audio outputAudio settings');
    assert.deepEqual (errors, []);
});

/** The tempo in the standalone app's strip, and each one that the plugin has been told of since this was last asked. */
const tempoShown = () => page.evaluate (() =>
{
    const told = window.__sent.filter (([name, values]) => name === 'ui' && 'tempo' in values).map (([, values]) => values.tempo);
    window.__sent.length = 0;
    return [document.querySelector ('.desk [data-tempo]').value, ...told];
});

test ('The standalone app has a tempo of its own to type, to step with the keys and to turn the wheel over', async (t) =>
{
    const field = '.desk [data-tempo]';
    await openApp (t, 'catalogue');
    assert.deepEqual (await tempoShown(), ['120 BPM']);
    assert.match (await page.$eval (field, e => document.getElementById (e.getAttribute ('aria-describedby')).textContent), /^Sets the tempo that notes/);

    // Typed as anywhere in Drenched. What is no number changes nothing, and Escape takes back what was typed
    for (const [typed, key, ...wanted] of [['90', 'Enter', '90 BPM', 90], ['92,5', 'Enter', '92.5 BPM', 92.5], ['97.126 bpm', 'Enter', '97.13 BPM', 97.13], ['5', 'Enter', '20 BPM', 20],
                                           ['1000', 'Enter', '400 BPM', 400], ['fast', 'Enter', '400 BPM'], ['', 'Enter', '400 BPM'], ['88', 'Escape', '400 BPM'], ['100', 'Tab', '100 BPM', 100]])
    {
        await page.fill (field, typed);
        await page.keyboard.press (key);
        await drawn();
        assert.deepEqual (await tempoShown(), wanted, typed + ', ' + key);
    }

    await page.focus (field);

    for (const [key, bpm] of [['ArrowUp', 101], ['ArrowDown', 100], ['Shift+ArrowUp', 100.1], ['PageUp', 110.1], ['PageDown', 100.1], ['Shift+ArrowDown', 100]])
    {
        await page.keyboard.press (key);
        await drawn();
        assert.deepEqual (await tempoShown(), [bpm + ' BPM', bpm], key);
    }

    // A step goes on from what has been typed so far
    await page.fill (field, '60');
    await page.keyboard.press ('ArrowUp');
    await drawn();
    assert.deepEqual (await tempoShown(), ['61 BPM', 61]);

    // A BPM for each notch of a wheel, a tenth with Shift. Fingers on a trackpad add up to one
    await page.keyboard.press ('Escape');
    await page.mouse.move (...await page.$eval (field, e => { const r = e.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }));
    const turned = async (dy, times) => { await turn (0, dy, times); await drawn(); return (await tempoShown())[0]; };
    assert.equal (await turned (-100), '62 BPM');
    assert.equal (await turned (100, 3), '59 BPM');
    assert.equal (await turned (-20, 4), '59 BPM');
    assert.equal (await turned (-20, 6), '61 BPM');
    await page.keyboard.down ('Shift');
    assert.equal (await turned (-100), '61.1 BPM');
    await page.keyboard.up ('Shift');

    // Nowhere else in the strip does the wheel change it
    await page.hover ('.desk [data-fid="apptap"]');
    assert.equal (await turned (-100), '61.1 BPM');

    // Its help tag shows whole above it, and only the tempo while that is changed
    const tag = async () => { await page.waitForSelector ('.tip'); return page.$eval ('.tip', e => { const r = e.getBoundingClientRect(); return [r.left > 0 && r.top > 0 && r.right < 1200 && r.bottom < 762, e.innerText.replace (/\s+/g, ' ').trim()]; }); };
    await page.evaluate (() => { st.helpTags = true; schedule(); });
    await page.hover (field);
    const [whole, text] = await tag();
    assert.ok (whole);
    assert.match (text, /^Tempo.*61\.1 BPM.*Sets the tempo that notes/);
    await turned (-100);
    assert.deepEqual (await tag(), [true, 'Tempo 62.1 BPM']);
    assert.deepEqual (errors, []);
});

test ('The standalone app\'s tempo is tapped on its button or on T, and is the pace of the last taps', async (t) =>
{
    await openApp (t, 'section');
    await page.evaluate (() => { performance.now = () => window.__now; });

    /** Taps at these times, in milliseconds, and returns the tempo shown then. */
    const tap = async (how, ...times) =>
    {
        for (const time of times)
        {
            await page.evaluate (now => { window.__now = now; }, time);
            await (how === 'T' ? page.keyboard.press ('t') : page.click ('.desk [data-fid="apptap"]'));
        }

        await drawn();
        return (await tempoShown())[0];
    };

    // One tap is no pace. From the second on it is that of them all, to the whole BPM
    assert.equal (await tap ('button', 10000), '120 BPM');
    assert.equal (await tap ('button', 10590), '102 BPM');
    assert.equal (await tap ('T', 11210, 11795, 12400), '100 BPM');

    // Only the last eight count
    assert.equal (await tap ('T', ...[1, 2, 3, 4, 5, 6, 7].map (n => 12400 + 480 * n)), '125 BPM');

    // After a pause, or at quite another pace, it starts again
    assert.equal (await tap ('T', 20000), '125 BPM');
    assert.equal (await tap ('T', 20400), '150 BPM');
    assert.equal (await tap ('T', 21200), '75 BPM');

    // A key held down is one tap, and so is one that bounces
    for (const [key, start] of [['t', 30000], ['Enter', 40000]])
    {
        await page.focus ('.desk [data-fid="apptap"]');

        for (let i = 0; i < 5; ++i)
        {
            await page.evaluate (now => { window.__now = now; }, start + 300 * i);
            await page.keyboard.down (key);
        }

        await page.keyboard.up (key);
        await drawn();
        assert.equal ((await tempoShown())[0], '75 BPM', key);
    }

    assert.equal (await tap ('T', 40800, 40850, 41600), '75 BPM');

    // In a field, on a list or behind a window it is a letter like any other
    const letter = async (focused) => { await page.focus (focused); return tap ('T', 50000, 50500, 51000); };
    assert.equal (await letter ('.desk [data-snd]'), '75 BPM');
    assert.equal (await letter ('.screen [data-type="mix"]'), '75 BPM');
    assert.equal (await page.inputValue ('.screen [data-type="mix"]'), 'ttt');
    await page.keyboard.press ('Escape');
    assert.equal (await letter ('.desk [data-tempo]'), 'ttt');
    await page.keyboard.press ('Escape');
    await page.focus ('.desk [data-fid="audio"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await tap ('T', 60000, 60500, 61000), '75 BPM');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await tap ('T', 70000, 70500), '120 BPM');
    assert.deepEqual (errors, []);
});

test ('Notes in the standalone app are as long as its own tempo makes them, and the decay fits its beats', async (t) =>
{
    const field = '.desk [data-tempo]', beats = '.adv [data-act="decaybeats"]';
    const notes = () => page.evaluate (() => ['.adv [data-act="toggle"][data-k="preSync"]', '.adv [data-act="gatesync"]', '.adv [data-act="echosync"]'].map (s => document.querySelector (s).title));
    const synced = async (on) =>
    {
        await page.evaluate (on => { Object.assign (st, { adv: true, pre: 25, preSync: on, preNote: 6, gate: 140, gateNote: 12 * on, echo: 40, echoT: 375, echoNote: 11 * on, note: null }); schedule(); }, on);
        await drawn();
    };

    await openApp (t, 'aperture');
    await synced (0);
    assert.deepEqual (await notes(), ['Sync pre-delay to the tempo', 'Sync gate to the tempo', 'Sync echo to the tempo']);
    await synced (1);
    assert.deepEqual (await notes(), ['125 ms at 120 BPM', '500 ms at 120 BPM', '375 ms at 120 BPM'].map (length => 'Synced to tempo: ' + length + '. Click for milliseconds'));

    // Another tempo, and each note is as long as it makes it
    await page.fill (field, '92,5');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.deepEqual (await notes(), ['162 ms at 92.5 BPM', '649 ms at 92.5 BPM', '486 ms at 92.5 BPM'].map (length => 'Synced to tempo: ' + length + '. Click for milliseconds'));
    await page.click (beats);
    await drawn();
    assert.match (await noteShown(), /^The tail rings for \d+ beats? at 92\.5 BPM\./);

    // A session brings its own, which isn't told back. What a play head says is no one's
    await tempoShown();
    await fromPlugin ('state', { params: {}, ui: { tempo: 84.25 } });
    await fromPlugin ('tempo', { bpm: 60 });
    await drawn();
    assert.deepEqual (await tempoShown(), ['84.25 BPM']);
    await synced (1);
    assert.match ((await notes())[1], /712 ms at 84\.25 BPM/);

    // One from before the app had a tempo has none until it is given one, and says what is played instead
    await fromPlugin ('state', { params: {}, ui: { tempo: 0 } });
    await synced (1);
    assert.deepEqual (await tempoShown(), ['']);
    assert.equal (await page.getAttribute (field, 'placeholder'), 'No tempo');
    assert.deepEqual (await notes(), ['plays 25 ms', 'lasts 140 ms', 'is 375 ms'].map (instead => 'Synced to tempo: no tempo is set, so it ' + instead + '. Click for milliseconds'));
    await page.click (beats);
    await drawn();
    assert.equal (await noteShown(), 'No tempo is set. Set one at the bottom of the window, or type the decay you want.');
    await page.focus (field);
    await page.keyboard.press ('ArrowUp');
    await drawn();
    assert.deepEqual (await tempoShown(), ['120 BPM', 120]);
    assert.match ((await notes())[1], /500 ms at 120 BPM/);
    assert.deepEqual (errors, []);
});

test ('A plugin\'s page has no tempo of its own: its host\'s counts, and T is no key there', async () =>
{
    await page.goto ('about:blank');
    await open ('aperture');
    await fromPlugin ('state', { params: { gate: 140, gateNote: 12 }, ui: { bpm: 120 } });
    await page.evaluate (() => { st.adv = true; schedule(); });
    await drawn();
    const gate = () => page.getAttribute ('.adv [data-act="gatesync"]', 'title');
    assert.match (await gate(), /500 ms at 120 BPM/);
    assert.equal (await page.$ ('[data-tempo]'), null);
    await fromPlugin ('tempo', { bpm: 90 });
    await drawn();
    assert.match (await gate(), /667 ms at 90 BPM/);
    await page.evaluate (() => { window.__sent.length = 0; });

    for (let i = 0; i < 4; ++i)
    {
        await page.evaluate (now => { performance.now = () => now; }, 10000 + 500 * i);
        await page.keyboard.press ('t');
    }

    await page.evaluate (() => { delete performance.now; });
    await drawn();
    assert.match (await gate(), /667 ms at 90 BPM/);
    await fromPlugin ('tempo', { bpm: 0 });
    await drawn();
    assert.match (await gate(), /no tempo from the host, so it lasts 140 ms/);
    assert.ok (await page.evaluate (() => window.__sent.every (([, message]) => ! message || ! ('tempo' in message))));
    assert.deepEqual (errors, []);
});

test ('A redraw touches nothing of the standalone app\'s strip or of Audio settings that has not changed, in every look', async (t) =>
{
    const playing = { inL: -6, inR: -7, outL: -9, outR: -10, spk: [-9, -10], mic: -12 };

    for (const look of everyLook)
    {
        await openApp (t, look, { input: 'on', heard: 'Desk Microphone', session: { back: true } });

        for (const [view, changes] of [['the strip', {}], ['Audio settings', { audio: appChoices(), message: { title: 'The audio input can\u2019t be opened', text: 'One.\n\nTwo.' } }]])
        {
            await appAnswers ({ input: 'on', heard: 'Desk Microphone', session: { back: true }, ...changes });
            await fromPlugin ('meters', playing);
            assert.deepEqual (await page.$$eval ('.dk-m i', all => all.map (e => e.getBoundingClientRect().width > 10)), Array (view === 'the strip' ? 1 : 2).fill (true), look + ', ' + view);
            assert.deepEqual (await touchedByRedraw(), [], look + ', ' + view);
        }
    }

    assert.deepEqual (errors, []);
});

/** What Audio settings shows: its rows with what each drop-down offers and has chosen, the words under each, and a message. */
const audioShown = () => page.evaluate (() =>
{
    const text = (e, sel) => e.querySelector (sel)?.textContent || '', d = document.querySelector ('.aud');
    return d && { rows: Object.fromEntries ([...d.querySelectorAll ('.cr')].map (r => [text (r, '.cl'), { chosen: [...r.querySelectorAll ('select')].map (s => s.selectedOptions[0].textContent), says: text (r, 'small') }])),
                  message: [...d.querySelectorAll ('.aud-m > *')].map (e => e.textContent) };
});

test ('Audio settings shows whole in every look, with a message and every choice in it', async (t) =>
{
    const trouble = { message: { title: 'A studio box with a long name can\u2019t be opened', text: 'It may be in use by another program, or unplugged.\n\nDrenched plays through Desk Speakers instead.' },
                      input: 'on', heard: 'Desk Microphone',
                      audio: appChoices ({ drivers: ['Shared Audio', 'Exclusive Mode'], output: 'A studio box with a long name', outputOptions: [{ v: '0:2', name: '1 + 2' }, { v: '2:2', name: '3 + 4' }],
                                           inputOptions: [{ v: '0:2', name: '1 + 2' }, { v: '0:1', name: '1' }], inputChannels: '0:2' }) };

    for (const look of everyLook)
    {
        await openApp (t, look, trouble);
        const seen = await audioShown();
        assert.deepEqual (Object.keys (seen.rows), ['Output', 'Input', 'Sample rate', 'Buffer', 'Driver'], look);
        assert.deepEqual (seen.message, ['A studio box with a long name can\u2019t be opened', 'It may be in use by another program, or unplugged.', 'Drenched plays through Desk Speakers instead.'], look);
        assert.deepEqual (await page.evaluate (brokenOnScreen), [], look);
        assert.deepEqual (await faintWords ('.aud'), [], look);

        // The strip lies behind the window with the rest
        assert.deepEqual (await page.evaluate (() => [document.querySelector ('.desk').hasAttribute ('inert'), document.activeElement.textContent]), [true, 'Hear it'], look);
    }

    assert.deepEqual (errors, []);
});

test ('Audio settings offers what the app has, sends each choice, and shows what came of it', async (t) =>
{
    await openApp (t, 'vitrine');
    await toldApp();
    await page.click ('.desk [data-fid="audio"]');
    await drawn();
    assert.deepEqual (await toldApp(), [{ do: 'audio', open: true }]);
    assert.match (await page.$eval ('.aud', e => e.textContent), /Looking for audio devices/);

    // The app says what there is once the window is open. What isn't chosen is the system's own, which it names
    await appAnswers ({ audio: appChoices() });
    assert.deepEqual (await audioShown(), { message: [], rows: {
        'Output': { chosen: ['The system\u2019s own (Desk Speakers)'], says: 'Headphones take over as soon as the system switches to them.' },
        'Input': { chosen: ['The system\u2019s own (Desk Microphone)'], says: 'It plays through the space and out of the output. Use headphones, or a microphone hears the speakers and they may howl.' },
        'Sample rate': { chosen: ['The device\u2019s own (48 kHz)'], says: 'Leave it as it is unless another program needs a certain rate.' },
        'Buffer': { chosen: ['The device\u2019s own (480 samples, 10.0 ms)'], says: 'A smaller one answers sooner. A larger one is safer against crackles.' } } });
    assert.deepEqual (await page.$$eval ('#aud-rate option, #aud-buffer option', all => all.map (o => o.textContent)),
                      ['The device\u2019s own (48 kHz)', '44.1 kHz', '48 kHz', '96 kHz', 'The device\u2019s own (480 samples, 10.0 ms)', '64 samples, 1.3 ms', '256 samples, 5.3 ms', '480 samples, 10.0 ms', '1024 samples, 21.3 ms']);
    assert.deepEqual (await toldApp(), []);

    // Each choice goes to the app as what it is: a name, or a number
    for (const [what, choice, sent = choice] of [['output', 'Studio Box'], ['input', 'Studio Box'], ['rate', '96000', 96000], ['buffer', '64', 64], ['output', '']])
    {
        await page.selectOption ('#aud-' + what, choice);
        assert.deepEqual (await toldApp(), [{ do: 'pick', what, choice: sent }], what);
        await drawn();
        assert.equal (await page.$eval ('#aud-' + what, e => e.value), choice, what);
    }

    // Channels to choose from, and drivers, only where there are several
    await appAnswers ({ audio: appChoices ({ output: 'Studio Box', outputOptions: [{ v: '0:2', name: '1 + 2' }, { v: '2:2', name: '3 + 4' }], outputChannels: '2:2', drivers: ['Shared Audio', 'Exclusive Mode'] }), output: 'Studio Box' });
    let seen = (await audioShown()).rows;
    assert.deepEqual ([seen.Output, seen.Driver], [{ chosen: ['Studio Box', '3 + 4'], says: 'Drenched goes back to it whenever it is connected.' },
                                                   { chosen: ['Shared Audio'], says: 'Exclusive Mode answers soonest, but keeps the device from other programs.' }]);
    await page.selectOption ('.aud [data-app="outputChannels"]', '0:2');
    await page.selectOption ('.aud [data-app="driver"]', 'Exclusive Mode');
    assert.deepEqual (await toldApp(), [{ do: 'pick', what: 'outputChannels', choice: '0:2' }, { do: 'pick', what: 'driver', choice: 'Exclusive Mode' }]);

    // What the app says stands, also over a choice just made here
    await appAnswers ({ audio: appChoices ({ output: 'Studio Box', outputs: ['Desk Speakers'] }) });
    seen = (await audioShown()).rows;
    assert.deepEqual ([seen.Output, seen['Sample rate'].chosen], [{ chosen: ['Studio Box (not connected)'], says: 'Studio Box can\u2019t be used now, so Drenched plays through Desk Speakers.' }, ['The device\u2019s own (48 kHz)']]);

    // The input and the test sound, to hear what has been chosen
    await page.click ('.aud [data-fid="aud-in"]');
    assert.deepEqual (await toldApp(), [{ do: 'input', on: true }]);
    await appAnswers ({ input: 'asking', audio: appChoices() });
    assert.equal ((await audioShown()).rows.Input.says, 'macOS is asking whether Drenched may hear it.');
    await page.click ('.aud .cgo');
    assert.deepEqual (await listenedFor(), ['drums, on and on']);
    await fromPlugin ('listening', { state: 'stopped', again: false });

    // Nothing to play through or to hear
    await appAnswers ({ output: '', rate: 0, buffer: 0, audio: appChoices ({ outputs: [], outputSystem: '', outputOptions: [], inputs: [], inputSystem: '', inputOptions: [], rates: [], buffers: [] }) });
    seen = (await audioShown()).rows;
    assert.deepEqual ([seen.Output, seen.Input, seen['Sample rate'].chosen], [{ chosen: ['The system\u2019s own'], says: 'There is no audio output, so nothing can be heard.' },
                                                                             { chosen: ['The system\u2019s own'], says: 'There is no audio input. Connect a microphone or an audio interface, and it appears here.' }, ['The device\u2019s own']]);

    // Closed with a key it gives the keyboard back to the button that opened it, and the app stops looking for devices
    await toldApp();
    await page.keyboard.press ('Tab');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.deepEqual (await toldApp(), [{ do: 'audio', open: false }]);
    assert.deepEqual (await page.evaluate (() => [!! document.querySelector ('.aud'), document.querySelector ('.desk').hasAttribute ('inert')]), [false, false]);
    await page.focus ('.desk [data-fid="audio"]');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.textContent), 'Hear it');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await page.evaluate (() => document.activeElement.dataset.fid), 'audio');

    // Trouble with a device opens it by itself, once, and it is put right by closing it
    await toldApp();
    const message = { title: 'The audio input can\u2019t be opened', text: 'Something went wrong.' };
    await appAnswers ({ message });
    assert.deepEqual ((await audioShown()).message, [message.title, message.text]);
    assert.equal (await page.$eval ('#say-err', e => e.textContent), message.title + '. ' + message.text);
    assert.deepEqual (await toldApp(), [{ do: 'audio', open: true }]);
    await appAnswers ({ message, audio: appChoices() });
    await page.click ('.aud .cx');
    await drawn();
    assert.equal (await audioShown(), null);
    assert.deepEqual (await toldApp(), [{ do: 'seen' }, { do: 'audio', open: false }]);
    await appAnswers ({ rate: 44100 });
    assert.equal (await audioShown(), null);

    // It was already there when the window opened
    await openApp (t, 'vitrine', { message });
    assert.deepEqual ((await audioShown()).message, [message.title, message.text]);
    assert.deepEqual (await toldApp(), [{ do: 'audio', open: true }]);
    assert.deepEqual (errors, []);
});

test ('The first tips go before Audio settings that open by themselves, and the key for those closes the tips', async (t) =>
{
    const message = { title: 'The audio output can\u2019t be opened', text: 'It may be in use by another program.' };
    const shown = () => page.evaluate (() => ({ tips: !! document.querySelector ('.tour'), said: document.getElementById ('say-err').textContent, seen: window.__sent.filter (([name]) => name === 'tipsSeen').length }));
    const start = async (look) => { await page.goto ('about:blank'); await open (look); };

    await openApp (t, 'vitrine', { message });
    await page.addInitScript (() => { window.__JUCE__.initialisationData.drenched[0].tipsSeen = false; });

    for (const [key, look] of [['Escape', 'vitrine'], ['Control+Comma', 'signal']])
    {
        await start (look);
        assert.deepEqual ([await shown(), await audioShown()], [{ tips: true, said: '', seen: 0 }, null], key);
        assert.deepEqual (await toldApp(), [], key);

        await page.keyboard.press (key);
        await drawn();
        assert.deepEqual (await shown(), { tips: false, said: message.title + '. ' + message.text, seen: 1 }, key);
        assert.deepEqual ((await audioShown()).message, [message.title, message.text], key);
        assert.deepEqual (await toldApp(), [{ do: 'audio', open: true }], key);
        assert.equal (await page.evaluate (() => document.activeElement.textContent), 'Hear it', key);

        // The tips are done with
        await page.keyboard.press ('Escape');
        await drawn();
        assert.deepEqual ([await shown(), await audioShown()], [{ tips: false, said: message.title + '. ' + message.text, seen: 0 }, null], key);
        assert.deepEqual (await toldApp(), [{ do: 'seen' }, { do: 'audio', open: false }], key);
    }

    assert.deepEqual (errors, []);
});

test ('The standalone app has keys for its session and Audio settings, Space plays the test sound, and no key goes to a host', async (t) =>
{
    const press = async (key) => { await page.keyboard.press (key); await drawn(); };
    const left = () => page.evaluate (() => { const l = window.__left; window.__left = []; return l; });

    for (const [platform, command, other] of [['Win32', 'Control', 'Meta'], ['MacIntel', 'Meta', 'Control']])
    {
        await openApp (t, 'strata', {}, platform);
        await page.evaluate (() => { window.__left = []; window.addEventListener ('keydown', e => { if (! ['Control', 'Meta', 'Shift', 'Alt'].includes (e.key) && ! e.defaultPrevented) window.__left.push (e.key); }); });
        await toldApp();

        for (const key of ['KeyN', 'KeyO', 'KeyS', 'Comma'])
            await press (command + '+' + key);

        assert.deepEqual (await toldApp(), [{ do: 'new' }, { do: 'open' }, { do: 'save' }, { do: 'audio', open: true }], platform);
        assert.ok (await audioShown(), platform);
        await press ('Escape');
        await toldApp();

        // With another key held as well they are no keys of the app's
        for (const key of [other + '+KeyN', command + '+Shift+KeyS', command + '+Alt+KeyO', 'KeyN'])
            await press (key);

        assert.deepEqual (await toldApp(), [], platform);

        // Space plays and stops the test sound, as a DAW's plays the song, but not where it is typed or presses a button
        const listens = async () => { const l = await listenedFor(); await page.evaluate (() => { window.__sent = []; }); return l; };
        await page.mouse.click (600, 5);
        await press (' ');
        assert.deepEqual (await listens(), ['drums, on and on'], platform);
        await press (' ');
        assert.deepEqual (await listens(), ['stop'], platform);
        await page.focus ('[data-act="freeze"]');
        await press (' ');
        assert.deepEqual ([await listens(), await page.evaluate (() => st.freeze)], [[], true], platform);
        await page.evaluate (() => { st.browse = true; schedule(); });
        await drawn();
        await page.click ('#brw-q');
        await page.keyboard.type ('st p');
        assert.deepEqual ([await listens(), await page.evaluate (() => st.brwQ)], [[], 'st p'], platform);
        await press ('Escape');
        await press ('Escape');

        // Every other key stays in the window: the web view would reload the page at some of them, print it, or make it larger
        await left();

        for (const key of ['F5', command + '+KeyR', command + '+KeyP', 'Home', 'Delete'])
            await press (key);

        assert.deepEqual (await left(), platform === 'Win32' ? [] : ['F5', 'r', 'p', 'Home'], platform);
        assert.deepEqual (await passed(), [], platform);
    }

    assert.deepEqual (errors, []);
});

test ('The capture window shows whole in every look in the standalone app, where it has the microphone as well', async (t) =>
{
    const wrong = [];

    for (const look of everyLook)
    {
        await openApp (t, look, { microphone: 'A studio box with a long name, its inputs 1 and 2 of eight' });

        for (const method of ['clap', 'sweep'])
        {
            await openCapture ('here', method);
            wrong.push (...[...await page.evaluate (brokenOnScreen), ...await faintWords ('.cpt')].map (what => look + ', ' + method + ': ' + what));
        }
    }

    assert.deepEqual (wrong, []);
    assert.deepEqual (errors, []);
});

test ('A capture in the standalone app switches the microphone on for itself, and off again', async (t) =>
{
    await openApp (t, 'anodised');
    const start = async () => { await page.click ('.cpt [data-act="capstart"]'); await drawn(); };
    const stage = async (stage, message = '') => { await fromPlugin ('capture', { stage, message }); await drawn(); };
    const sent = () => page.evaluate (() => { const l = window.__sent.filter (([n]) => ['app', 'startCapture', 'stopCapture', 'cancelCapture'].includes (n)).map (([n, p]) => n === 'app' ? p : n); window.__sent = []; return l.filter (p => p.do !== 'wear'); });

    for (const method of ['clap', 'sweep'])
    {
        await openCapture ('here', method);
        const words = await page.$eval ('.cpt', e => e.textContent);
        assert.match (words, /MicrophoneDesk MicrophoneAudio settingsIt goes on for the capture, and off again afterwards\./);
        assert.doesNotMatch (words, /track|instance/i);
        assert.equal (await page.$eval ('.cpt [data-act="capopt"][data-v="here"]', e => e.textContent), 'This computer');

        // Nothing starts until the app has the microphone, which can wait for the person's word to macOS
        await sent();
        await start();
        assert.deepEqual (await sent(), [{ do: 'input', on: true }], method);
        assert.match (await page.$eval ('.cpt .cst', e => e.textContent), /Waiting for the microphone/);
        await appAnswers ({ input: 'asking' });
        assert.deepEqual (await sent(), [], method);
        await appAnswers ({ input: 'on', heard: 'Desk Microphone' });
        assert.deepEqual (await sent(), ['startCapture'], method);
        assert.equal (await noteShown(), '', 'headphones are no use for a capture');
        assert.match (await page.$eval ('.cpt', e => e.textContent), /It goes on for the capture/);
        await stage ('playing');
        assert.deepEqual (await sent(), [], method);

        // Recorded, it goes off again, while the plugin still works
        await stage ('working');
        assert.deepEqual (await sent(), [{ do: 'input', on: false }], method);
        await appAnswers();
        await stage ('done');
        assert.deepEqual (await sent(), [], method);
    }

    // On already, it stays on
    await appAnswers ({ input: 'on', heard: 'Desk Microphone' });
    await openCapture ('here', 'sweep');
    assert.match (await page.$eval ('.cpt', e => e.textContent), /It is on already, and stays on\./);
    await sent();
    await start();
    assert.deepEqual (await sent(), ['startCapture']);
    await stage ('failed', 'Nothing was heard.');
    assert.deepEqual (await sent(), []);

    // Refused: the capture says so, beside what the app has to say
    await appAnswers();
    await openCapture ('here', 'clap');
    await sent();
    await start();
    await appAnswers ({ message: { title: 'Drenched can\u2019t hear your input', text: 'Allow it in System Settings.' } });
    assert.deepEqual ([(await audioShown()).message[0], (await captureShown()).wrong], ['Drenched can\u2019t hear your input', ['Drenched can\u2019t hear your input.']]);
    assert.deepEqual ((await sent()).filter (m => m.do !== 'audio'), [{ do: 'input', on: true }]);
    await page.keyboard.press ('Escape');
    await drawn();

    // Stopped while it waits
    await start();
    await sent();
    await page.click ('.cpt [data-act="capstop"]');
    await drawn();
    assert.deepEqual (await sent(), [{ do: 'input', on: false }]);
    assert.deepEqual ((await captureShown()).buttons, ['capstart']);
    await appAnswers ({ input: 'on', heard: 'Desk Microphone' });
    assert.deepEqual (await sent(), []);

    // A plugin has no such row
    await page.goto ('about:blank');
    await openApp (t, 'anodised');
    await page.evaluate (() => { st.app = null; });
    await openCapture ('here', 'clap');
    assert.doesNotMatch (await page.$eval ('.cpt', e => e.textContent), /Audio settings/);
    assert.deepEqual (errors, []);
});

test ('The standalone app\'s title bar gets the ground colour of the look, whichever look or space is chosen', async (t) =>
{
    const worn = () => page.evaluate (() => { const w = window.__sent.filter (([n, p]) => n === 'app' && p.do === 'wear').map (([, p]) => p.ground); window.__sent = []; return w; });
    const ground = () => page.evaluate (() =>
    {
        const [r, g, b] = getComputedStyle (document.querySelector ('.desk')).backgroundColor.match (/\d+/g).map (Number);
        return '#' + [r, g, b].map (v => v.toString (16).padStart (2, '0')).join ('');
    });
    const colours = new Set();

    for (const look of everyLook)
    {
        await openApp (t, look);
        const sent = await worn();
        assert.deepEqual (sent.map (c => c.toLowerCase()), [await ground()], look);
        colours.add (sent[0]);
    }

    assert.ok (colours.size >= 10, 'the looks\' grounds: ' + [...colours]);

    // Once for each change; Material's follows the kind of space
    await page.evaluate (() => { st.skin = 'material'; st.sp = spaceIndex ('modelled-hall'); schedule(); });
    await drawn();
    const hall = await worn();
    assert.deepEqual (hall.map (c => c.toLowerCase()), [await ground()]);
    await page.evaluate (() => rigEnv.render());
    assert.deepEqual (await worn(), []);
    await page.evaluate (() => { st.sp = spaceIndex ('modelled-garage'); schedule(); });
    await drawn();
    const garage = await worn();
    assert.deepEqual (garage.map (c => c.toLowerCase()), [await ground()]);
    assert.notDeepEqual (garage, hall);
    assert.deepEqual (errors, []);
});

test ('Nothing in the standalone app speaks of a DAW, a track or a host', async (t) =>
{
    // Everything shown, and every sentence behind it: titles, names and descriptions for a screen reader
    const speaks = () => page.evaluate (() =>
    {
        const said = new Set(), walk = document.createTreeWalker (document.getElementById ('live'), NodeFilter.SHOW_TEXT);
        const shown = e => ! e.closest ('[inert], [aria-hidden="true"]') && e.getClientRects().length > 0;

        for (let n; (n = walk.nextNode());)
            if (shown (n.parentElement))
                said.add (n.nodeValue);

        for (const e of document.querySelectorAll ('#live *'))
            if (shown (e))
            {
                ['title', 'aria-label', 'placeholder'].forEach (a => said.add (e.getAttribute (a) || ''));
                (e.getAttribute ('aria-describedby') || '').split (' ').forEach (id => said.add ((id && document.getElementById (id)?.textContent) || ''));
            }

        return [...said].filter (s => /\b(DAWs?|hosts?|tracks?|plug-?ins?|sidechain|instances?|automat\w*)\b/i.test (s));
    });
    const found = [];
    const views = { Studio: {}, Stage: { mode: 'stage' }, 'notes without a tempo': { adv: true, tempo: 0, bpm: 0, preSync: 1, preNote: 6, gateNote: 12, echoNote: 11 }, ...Object.fromEntries (['adv', 'eq', 'spk', 'scn', 'prs', 'irs', 'mics', 'thru', 'browse', 'capture', 'desc', 'skins', 'wf', 'audio'].map (w => [w, { [w]: true }])) };

    for (const look of ['aperture', 'field'])
    {
        await openApp (t, look, { audio: appChoices() });
        await fromPlugin ('state', { ui: { sidechain: 'off', scenes: [{ number: 1, name: 'A', space: 'Hall' }] } });
        await fromPlugin ('presets', { list: [{ name: 'Mine', space: 'Hall', problem: '' }], ready: [], back: true, start: 'Mine' });

        for (const [view, changes] of Object.entries (views))
        {
            await page.evaluate (c => { window.__was = Object.fromEntries (Object.keys (c).map (k => [k, st[k]])); Object.assign (st, { sp: spaceIndex ('modelled-hall') }, c); schedule(); }, changes);
            await drawn();

            if (view === 'mics')
                await page.$eval ('.rmd [data-act="micadd"]', e => e.click()), await drawn();

            (await speaks()).forEach (s => found.push (look + ', ' + view + ': ' + s));
            await page.evaluate (() => { Object.assign (st, window.__was); schedule(); });
            await drawn();
        }
    }

    // The tips, one after another
    await page.evaluate (() => { st.tour = 0; st.tourList = null; schedule(); });
    await drawn();

    for (let i = 0; i < 20 && await page.$ ('.tour'); ++i)
    {
        (await speaks()).forEach (s => found.push ('tip ' + i + ': ' + s));
        await page.keyboard.press ('Enter');
        await drawn();
    }

    assert.deepEqual (found, []);
    assert.deepEqual (errors, []);
});

test ('The actions stand in even rows, each on one line, with room for the mark of what is in use, in every look', async () =>
{
    const wrong = [];

    for (const look of everyLook)
    {
        await lookOver (look);

        for (const [how, change] of [['plain', {}], ['in use', { thing: 6, eq2g: 6 }]])
        {
            await page.evaluate (c => window.__show (spaceIndex ('wdr-large-ortf'), c), change);
            (await page.evaluate (sel =>
            {
                const button = document.querySelector (sel), group = button.parentElement, box = e => e.getBoundingClientRect(), out = [], g = box (group);
                const all = [...group.children].filter (e => e.matches ('button')).map (e =>
                {
                    const at = [], walk = document.createTreeWalker (e, NodeFilter.SHOW_TEXT);

                    for (const range = document.createRange(); walk.nextNode();)
                        if (walk.currentNode.nodeValue.trim())
                        {
                            range.selectNodeContents (walk.currentNode);
                            at.push (...range.getClientRects());
                        }

                    // A mark may stand past the edge of a link, which has no box around it, as long as that is clear of the next one
                    const r = box (e), mark = e.querySelector ('.ovr'), right = Math.max (r.right, mark ? box (mark).right : 0);
                    return { r, right, name: e.textContent.trim(), at };
                });

                // Freeze has a place of its own in one look
                if (all.length < 6 || all.length > 7)
                    out.push (all.length + ' actions');

                for (const a of all)
                {
                    if (new Set (a.at.map (r => Math.round (r.top))).size !== 1)
                        out.push (a.name + ' wraps');

                    if (Math.min (...a.at.map (r => r.left)) < a.r.left - 0.5 || Math.max (...a.at.map (r => r.right)) > a.r.right + 0.5)
                        out.push (a.name + ' is wider than its button');

                    if (a.r.left < g.left - 1 || a.r.right > g.right + 1)
                        out.push (a.name + ' is outside the row');

                    for (const b of all)
                        if (a !== b && Math.min (a.right, b.right) - Math.max (a.r.left, b.r.left) > 0.5 && Math.min (a.r.bottom, b.r.bottom) - Math.max (a.r.top, b.r.top) > 0.5)
                            out.push (a.name + ' over ' + b.name);
                }

                return out;
            }, throughButton)).forEach (f => wrong.push (look + ', ' + how + ': ' + f));

            const marked = await page.$$eval ('#live :is(' + throughButton + ', [data-act="eq"]) .ovr', l => l.length);
            assert.equal (marked, how === 'plain' ? 0 : 2, look + ', ' + how);
        }

        assert.deepEqual (errors, [], look);
    }

    assert.deepEqual (wrong, []);
});

test ('Recording credits stays on the screen, and its list is read to the end from the keyboard, in every look', async () =>
{
    const library = ['library.json', 'newer.json'].flatMap (name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8')));
    const list = () => page.$eval ('.crd .crs', e => ({ at: Math.round (e.scrollTop), end: e.scrollHeight - e.clientHeight, shows: e.clientHeight }));

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (l => setLibrary (l), library);
        await page.evaluate (() => { st.browse = true; window.schedule(); });
        await drawn();
        await page.$eval ('.brw [data-act="credits"]', e => e.click());
        await drawn();

        const box = await page.$eval ('.crd .cbox', e => { const r = e.getBoundingClientRect(); return { top: r.top, bottom: r.bottom }; });
        assert.ok (box.top >= 20 && box.bottom <= 740, look + ': the window runs from ' + box.top + ' to ' + box.bottom);
        assert.ok ((await list()).shows >= 300, look + ': the list shows ' + (await list()).shows + ' px');

        // From Close, which has the keyboard when the window opens, the list is the next stop
        await page.keyboard.press ('Tab');
        assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-fid')), 'crd-list', look);
        await page.keyboard.press ('End');
        await page.waitForFunction (() => { const e = document.querySelector ('.crd .crs'); return e.scrollTop > 0 && e.scrollTop >= e.scrollHeight - e.clientHeight - 1; });

        // Drawn again, as when the host moves a control, it stays where it was read to. (The
        // browser glides there, so its last pixel may still be on its way.)
        const before = await list();
        await page.evaluate (() => { st.mix = 41; window.schedule(); });
        await drawn();
        const after = await list();
        assert.ok (after.at >= after.end - 1, look + ': drawn again, the list is at ' + after.at + ' of ' + after.end);
        assert.deepEqual ([after.end, after.shows], [before.end, before.shows], look);
        assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-fid')), 'crd-list', look);
    }

    assert.deepEqual (errors, []);
});

test ("What's new lists what changed, marks what came since the last look, and opens each window, in every look", async t =>
{
    // with the recorded spaces: Look around, which an entry opens, has only rooms of theirs
    const library = JSON.parse (fs.readFileSync (path.resolve (here, '../../library/library.json'), 'utf8'));
    const start = (news, tipsSeen) => page.addInitScript (([n, s, l]) => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, version: '0.1.0', build: 560,
        prefs: { helpTags: true, news: n }, tipsSeen: s, library: l }] }; }, [news, tipsSeen, library]);
    // later tests open as the ones before this one did, even if this one fails: tags off, no welcome
    t.after (() => page.addInitScript (() => { window.__JUCE__.initialisationData = { drenched: [{ params: {}, ui: {}, prefs: { helpTags: false }, tipsSeen: true, library: [] }] }; }));
    const tool = () => page.$eval ('.brw [data-act="news"]', e => ({ says: e.querySelector ('small').textContent, marked: e.classList.contains ('mnew') }));
    const prefs = () => page.evaluate (() => window.__sent.filter (([m]) => m === 'prefs').map (([, p]) => p));
    const openTool = async () => { await page.evaluate (() => { st.browse = true; window.schedule(); }); await drawn(); };
    await page.goto ('about:blank');
    await start (230, true);

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        const { latest, after, all, windows } = await page.evaluate (() => ({ latest: NEWS_LATEST, after: newsAfter (230), all: newsAfter (0),
            windows: [...new Map (NEWS.flatMap (g => g[1]).filter (x => x[3]).map (x => [x[3] + x[4], [x[3], x[4]]])).values()] }));
        await openTool();
        assert.deepEqual (await tool(), { says: after + ' to see', marked: true }, look);
        await page.$eval ('.brw [data-act="news"]', e => e.click());
        await drawn();

        const shown = await page.evaluate (() =>
        {
            const r = document.querySelector ('.nws .cbox').getBoundingClientRect(), list = document.querySelector ('.nws .crs');
            const inside = list.getBoundingClientRect();
            return { top: r.top, bottom: r.bottom, items: list.querySelectorAll ('li').length, marked: list.querySelectorAll ('li em').length, browser: !!document.querySelector ('.brw'),
                     about: document.querySelector ('.nws').textContent, apart: [...list.querySelectorAll ('li b')].every (e => ! /\SNew$/.test (e.textContent)), over: [...list.querySelectorAll ('li *')].filter (e => { const b = e.getBoundingClientRect(); return e.scrollWidth > e.clientWidth + 1 && e.clientWidth || b.right > inside.right + 0.5; }).map (e => e.textContent) };
        });
        assert.ok (shown.top >= 20 && shown.bottom <= 740, look + ': the window runs from ' + shown.top + ' to ' + shown.bottom);
        assert.deepEqual ([shown.items, shown.marked, shown.browser, shown.apart, shown.over], [all, after, false, true, []], look);
        assert.ok (shown.about.includes ('You have Drenched 0.1.0, build 560. ' + after + ' new things are marked below.'), look + ': ' + shown.about.slice (0, 200));
        assert.doesNotMatch (shown.about, /is out/);
        assert.deepEqual (await prefs(), [{ news: latest }], look + ': the plugin keeps that it was read');

        // Its list is the next stop after Close, and Escape closes the window
        await page.keyboard.press ('Tab');
        assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-fid')), 'nws-list', look);
        await page.keyboard.press ('Escape');
        await drawn();
        assert.equal (await page.$ ('.nws'), null, look);

        // Read: nothing to see until a newer build brings more, but still marked on coming back to it
        await openTool();
        assert.deepEqual (await tool(), { says: 'In Drenched 0.1.0', marked: false }, look);
        await page.$eval ('.brw [data-act="news"]', e => e.click());
        await drawn();
        assert.equal (await page.$$eval ('.nws li em', e => e.length), after, look + ': marked on coming back');
        assert.equal ((await prefs()).length, 1, look + ': kept once');

        // Each entry's button opens the window it names, in place of this one
        for (const [opens, name] of windows)
        {
            await page.evaluate (() => { st.browse = false; st.news = true; window.schedule(); });
            await drawn();
            assert.equal (await page.$eval ('.nws [data-act="newsgo"][data-v="' + opens + '"]', e => { e.click(); return e.textContent; }), 'Open ' + name, look);
            await drawn();
            const left = await page.evaluate (() => [...document.querySelectorAll ('[role="dialog"]')].map (e => document.getElementById (e.getAttribute ('aria-labelledby')).textContent));
            assert.equal (left.length, 1, look + ': ' + name + ' opened ' + left);
            assert.ok (left[0].startsWith (name), look + ': ' + name + ' opened ' + left[0]);
            await page.keyboard.press ('Escape');
            await drawn();
            assert.equal (await page.$ ('[role="dialog"]'), null, look + ': ' + name + ' closes');
        }
    }

    // A newer Drenched, told of with the list of spaces: named here and at the button, as plain text
    await openTool();
    await fromPlugin ('newer', { canDownload: true, spaces: [], latest: { version: '0.2.0<i>', build: 600 } });
    await drawn();
    assert.deepEqual (await tool(), { says: 'Drenched 0.2.0<i> is out', marked: true });
    await page.$eval ('.brw [data-act="news"]', e => e.click());
    await drawn();
    assert.match (await page.$eval ('.nws .nws-out', e => e.textContent), /^Drenched 0\.2\.0<i> is out\./);
    assert.equal (await page.$ ('.nws .nws-out i'), null);

    // Drenched opened again, with all of it read: nothing is marked, and nothing is kept again
    const latest = await page.evaluate (() => NEWS_LATEST);
    await page.goto ('about:blank');
    await start (latest, true);
    await open ('aperture');
    await openTool();
    assert.deepEqual (await tool(), { says: 'In Drenched 0.1.0', marked: false });
    await page.$eval ('.brw [data-act="news"]', e => e.click());
    await drawn();
    assert.equal (await page.$ ('.nws li em'), null);
    assert.match (await page.$eval ('.nws', e => e.textContent), /The latest additions/);
    assert.deepEqual (await prefs(), []);

    // Someone who starts here has nothing to catch up on: it is marked read by itself
    await page.goto ('about:blank');
    await start (0, false);
    await open ('aperture');
    assert.deepEqual (await prefs(), [{ news: await page.evaluate (() => NEWS_LATEST) }]);
    assert.equal (await page.evaluate (() => newsAfter (st.newsSeen)), 0);
    assert.deepEqual (errors, []);
});

test ("What's new is plain data in order: numbers that go up, plain words, windows that are there", async () =>
{
    const source = fs.readFileSync (path.resolve (here, '../../source/ui/js/news.js'), 'utf8');
    assert.match (source, /^[\x00-\x7f]*$/, 'non-ASCII in news.js: write it as a \\u escape');
    const entries = await page.evaluate (() => NEWS.flatMap (g => g[1]));

    for (const [number, title, words, opens, name] of entries)
    {
        assert.ok (Number.isInteger (number) && number > 0, title);
        assert.ok (title.length <= 45 && words.length <= 220 && /[.]$/.test (words), title + ': ' + words.length + ' characters');
        assert.equal (!! opens, !! name, title);
    }

    assert.equal (new Set (entries.map (e => e[1])).size, entries.length);
});

test ('Recording credits names every test sound and who recorded it, as NOTICE.md does', async () =>
{
    const notice = fs.readFileSync (path.resolve (here, '../../NOTICE.md'), 'utf8');
    const section = notice.slice (notice.indexOf ('## Test sounds'), notice.indexOf ('## Scene model'));
    const rows = [...section.matchAll (/^\| \[(.+?)\]\((.+?)\): (.+) \((\d{4})\) \| (.+?) \| (.+?) \|$/gm)]
        .map (([, title, source, makers, year, sounds, licence]) => ({ title, source, makers, year, sounds: sounds.split (', '), licence }));

    await open ('anodised');
    const offered = await page.evaluate (() => SOUNDS.map (sound => sound[1]));
    assert.deepEqual (rows.flatMap (row => row.sounds).sort(), [...offered].sort(), 'NOTICE.md credits another set of sounds');

    await page.evaluate (() => { st.credits = true; window.schedule(); });
    await drawn();
    const credited = await page.$$eval ('.crs h3', all => [...all.find (e => e.textContent === 'Test sounds').nextElementSibling.children]
        .map (e => ({ credit: e.querySelector ('b').textContent.replace (/\u2019/g, "'"), terms: e.querySelector ('span').textContent, sounds: e.querySelector ('small').textContent.split ('; ') })));
    assert.equal (credited.length, rows.length);

    for (const row of rows)
    {
        const shown = credited.find (each => each.terms.endsWith (', ' + row.source));
        assert.ok (shown, row.title + ' is not credited');
        assert.deepEqual (shown.sounds, row.sounds, row.title);
        assert.ok (shown.credit.startsWith (row.makers + ': ' + row.title) && shown.credit.includes (row.year), shown.credit);
        assert.ok (row.licence.includes (shown.terms.split (/[(,]/)[0].trim()), row.title + ': ' + shown.terms);
    }

    assert.deepEqual (errors, []);
});

test ('Recording credits names the place in every photograph that NOTICE.md lists', async () =>
{
    const notice = fs.readFileSync (path.resolve (here, '../../NOTICE.md'), 'utf8');
    const photographs = notice.slice (notice.indexOf ('are photographs of the places themselves', notice.indexOf ('## Images')));
    const pictures = new Set ([...photographs.matchAll (/`sp-([a-z0-9-]+)\.jpg`/g)].map (found => found[1]));
    const library = ['library.json', 'newer.json'].flatMap (name => JSON.parse (fs.readFileSync (path.resolve (here, '../../library', name), 'utf8')));
    const shown = library.filter (space => pictures.has (space.pic));

    // Each listed photograph is of a space, and is here
    assert.deepEqual ([...pictures].filter (name => ! shown.some (space => space.pic === name) || ! fs.existsSync (path.resolve (here, '../../source/ui/spaces/rooms', 'sp-' + name + '.jpg'))), []);
    assert.ok (pictures.size >= 25, 'NOTICE.md lists ' + pictures.size + ' photographs');

    await open ('anodised');
    await page.evaluate (() => { st.credits = true; window.schedule(); });
    await drawn();
    const credited = await page.$$eval ('.crs h3', all => all.find (e => e.textContent === 'Photographs of the spaces').nextElementSibling.textContent);
    assert.deepEqual ([...new Set (shown.map (space => space.name.split (',')[0]))].filter (place => ! credited.includes (place)), []);
    assert.deepEqual (errors, []);
});

test ('Recording credits names every photograph of Look around that NOTICE.md lists, and who took it', async () =>
{
    const notice = fs.readFileSync (path.resolve (here, '../../NOTICE.md'), 'utf8'), images = notice.slice (notice.indexOf ('## Images'));
    const rows = [...images.matchAll (/^\| (`around-.+?) \| .*?\[(.+?)\]\((.+?)\) by (.+?) \((\d{4})\).*? \| \[(.+?)\]\(.+?\) \| (.+?) \|$/gm)]
        .map (([, files, title, source, makers, year, licence, changes]) => ({ keys: [...files.matchAll (/`around-(.+?)\.webp`/g)].map (f => f[1]), title, source, makers, year, licence, changes }));
    const folder = path.resolve (here, '../../source/ui/spaces/around');

    await lookOver ('anodised');
    const views = await page.evaluate (() => Object.entries (AROUND).map (([key, a]) => ({ key, ...a })));
    assert.deepEqual (rows.flatMap (r => r.keys).sort(), views.map (v => v.key).sort(), 'NOTICE.md lists other views');
    assert.deepEqual (fs.readdirSync (folder).sort(), views.map (v => 'around-' + v.key + '.webp').sort(), 'the pictures are others');

    await page.evaluate (() => window.__show (st.sp, { credits: true }));
    const credited = await page.$$eval ('.crs h3', all => [...all.find (e => e.textContent === 'Photographs in Look around').nextElementSibling.children]
        .map (e => ({ credit: e.querySelector ('b').textContent, terms: e.querySelector ('span').textContent, rooms: e.querySelector ('small').textContent.split ('; '), changes: e.querySelectorAll ('small')[1].textContent.replace (/\u2019/g, "'") })));
    assert.equal (credited.length, rows.length);

    for (const row of rows)
    {
        const its = views.filter (v => row.keys.includes (v.key)), shown = credited.find (c => c.terms.endsWith (row.source));
        assert.ok (shown, row.title + ' is not credited');
        assert.ok (shown.credit.startsWith (row.makers) && shown.credit.includes (row.year), shown.credit);
        assert.equal (shown.terms, row.licence + ', ' + row.source);
        assert.deepEqual (shown.rooms, its.map (v => v.room), row.title);
        assert.equal (shown.changes, 'Changes: ' + row.changes + '.', row.title);
        assert.deepEqual ([...new Set (its.map (v => v.licence + ', ' + v.by))], [row.licence + ', ' + row.makers], row.title);
    }

    assert.deepEqual (errors, []);
});

test ('Mics: the window fits and reads in every look', async () =>
{
    for (const look of await page.evaluate (() => SKINS.map (x => x.id)))
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
        await page.$eval ('[data-act="mics"]', e => e.click());
        await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
        await drawn();
        const box = await page.$eval ('.rmd .cbox', e => { const b = e.getBoundingClientRect(); return [b.left, b.top, b.right, b.bottom]; });
        assert.ok (box[0] >= 0 && box[1] >= 0 && box[2] <= 1200 && box[3] <= 760, look + ': ' + box);
        const worst = await page.evaluate (() =>
        {
            const rgb = (v) => v.match (/[\d.]+/g).slice (0, 4).map (Number);
            const lum = (c) => { const [r, g, b] = c.map (x => { x /= 255; return x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4; }); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
            const bg = (e) => { for (; e; e = e.parentElement) { const c = rgb (getComputedStyle (e).backgroundColor); if (c.length < 4 || c[3] > 0.9) return c.slice (0, 3); } return [255, 255, 255]; };
            let low = [99, ''];
            for (const e of document.querySelectorAll ('.rmd .rg-side *, .rmd .chd *, .rmd .cft *'))
            {
                if (! [...e.childNodes].some (n => n.nodeType === 3 && n.textContent.trim()) || e.getBoundingClientRect().width === 0 || e.closest ('[disabled]'))
                    continue;
                const [a, b] = [lum (rgb (getComputedStyle (e).color).slice (0, 3)), lum (bg (e))];
                const ratio = (Math.max (a, b) + 0.05) / (Math.min (a, b) + 0.05);
                if (ratio < low[0])
                    low = [ratio, e.className + ' ' + e.textContent.trim().slice (0, 30)];
            }
            return low;
        });
        assert.ok (worst[0] >= 4.5, look + ': ' + worst[0].toFixed (2) + ':1, ' + worst[1]);
        assert.deepEqual (errors, [], look);
    }
});

test ('Every drop-down is drawn in its look\'s own colours, and so is its list', async () =>
{
    // Left to the system, a drop-down in the web view on Linux is the desktop's own light button, with a
    // dark look's light words on it. No browser here does that, so what is held is that none is left to it.
    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.sp = SPACES.findIndex (x => ! x.recorded && ! x.algorithm && x.kind === 'hall'); });
        await page.$eval ('[data-act="mics"]', e => e.click());
        await page.$eval ('.rmd [data-act="micadd"]', e => e.click());
        await drawn();

        const found = () => page.evaluate (() =>
        {
            const rgb = v => v.match (/[\d.]+/g).map (Number), solid = c => c.length < 4 || c[3] === 1;
            const lum = c => { const [r, g, b] = c.map (x => { x /= 255; return x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4; }); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
            const reads = (e, back) => { const [a, b] = [lum (rgb (getComputedStyle (e).color).slice (0, 3)), lum (back.slice (0, 3))]; return (Math.max (a, b) + 0.05) / (Math.min (a, b) + 0.05) >= 4.5; };

            return [...document.querySelectorAll ('select')].map (e =>
            {
                const s = getComputedStyle (e), back = rgb (s.backgroundColor), name = e.getAttribute ('aria-label') || e.closest ('label').firstChild.textContent.trim(), wrong = [];

                if (s.appearance !== 'none')
                    wrong.push ('left to the system');

                if (! solid (back) || ! reads (e, back))
                    wrong.push ('faint words');

                if ((s.backgroundImage.match (/gradient/g) || []).length !== 2 || parseFloat (s.paddingRight) < 16)
                    wrong.push ('no arrow, or no room for it');

                for (const o of e.options)
                    if (! solid (rgb (getComputedStyle (o).backgroundColor)) || (! o.disabled && ! reads (o, rgb (getComputedStyle (o).backgroundColor))))
                        wrong.push ('faint in its list: ' + o.textContent);

                return name + ': ' + (wrong.join (', ') || 'fine');
            });
        });

        const mics = await found();
        assert.equal (mics.length, 5, look);
        assert.deepEqual (mics.filter (x => ! x.endsWith (': fine')), [], look);

        await page.evaluate (() => { st.mics = false; st.browse = true; window.schedule(); });
        await drawn();
        assert.deepEqual (await found(), ['Test sound: fine'], look);

        await page.evaluate (() => { st.browse = false; st.thru = true; window.schedule(); });
        await drawn();
        assert.deepEqual (await found(), ['Test sound: fine'], look + ', Through');
        assert.deepEqual (errors, [], look);
    }
});

test ('Morph has a row in All parameters in every look, and its space is chosen in Spaces', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');

        // The longest name of all, as the button beside the value has it.
        await fromPlugin ('state', { ui: { morphSpace: await page.evaluate (() => SPACES.filter ((x, i) => canMorphTo (st, i)).sort ((a, b) => b.name.length - a.name.length)[0].id) } });
        await drawn();

        // The row sits inside the panel, and the morph space's button inside the row, once scrolled to.
        const field = (await visible ('input[data-fid="ro-morph"]'))[0];
        assert.ok (field, look + ': the Morph value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-morph"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), chip = box (input.closest ('.row').querySelector ('.mph'));
            const tail = input.closest ('.row').querySelector ('.mpt'), one = box (input.closest ('.row').previousElementSibling).height;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), chip: inside (chip, row), label: input.closest ('.row').firstElementChild.textContent,
                     tail: inside (box (tail), row) && tail.scrollWidth <= tail.clientWidth + 1 && box (tail).right <= chip.left && box (tail).left >= box (input).right - 0.5,
                     name: chip.width >= 40, oneLine: row.height <= one + 1 };
        });
        assert.deepEqual (place, { row: true, chip: true, label: 'Morph', tail: true, name: true, oneLine: true }, look);
    }

    // Tail moves the tail alone: pressed, it is sent and lit, and pressed again it goes back.
    const tail = () => page.$eval ('.adv .mpt', e => [e.textContent, e.getAttribute ('aria-pressed'), e.classList.contains ('off')]);
    assert.deepEqual (await tail(), ['Tail', 'false', true]);
    await page.evaluate (() => { window.__sent = []; });
    await page.click ('.adv .mpt');
    assert.equal (Number ((await sentWith ('params', 'morphTail')).at (-1).morphTail), 1);
    await drawn();
    assert.deepEqual (await tail(), ['Tail', 'true', false]);
    await page.click ('.adv .mpt');
    assert.equal (Number ((await sentWith ('params', 'morphTail')).at (-1).morphTail), 0);
    await fromPlugin ('state', { params: { morphTail: 1 } });
    await drawn();
    assert.deepEqual (await tail(), ['Tail', 'true', false]);

    // No morph space yet: the button says so, and opens Spaces.
    await fromPlugin ('state', { ui: { morphSpace: '' } });
    await drawn();
    await page.evaluate (() => { window.__sent = []; });
    assert.equal (await shown ('ro-morph'), 'Off');
    assert.equal (await page.$eval ('.adv .mph', e => e.textContent), 'None');
    await page.click ('.adv .mph');
    await drawn();
    assert.ok (await page.$ ('.brw'), 'Spaces opened');

    // The chosen space has no morph button; another space's picks it, and the plugin hears.
    const current = await page.evaluate (() => SPACES[st.sp].name);
    const rowOf = name => page.locator ('.brw-row', { has: page.locator ('.brw-nm b', { hasText: name }) }).first();
    assert.equal (await rowOf (current).locator ('.brw-mor').count(), 0, 'no morphing to the space itself');
    const other = await page.evaluate (() => SPACES.find ((x, i) => i !== st.sp && canMorphTo (st, i)).name);
    const otherId = await page.evaluate (n => SPACES.find (x => x.name === n).id, other);
    await rowOf (other).hover();
    await rowOf (other).locator ('.brw-mor').click();
    await drawn();
    assert.equal ((await sentWith ('ui', 'morphSpace')).at (-1).morphSpace, otherId);
    assert.ok (await page.$ ('.brw'), 'Spaces stays open');
    assert.equal (await rowOf (other).locator ('.brw-mor').getAttribute ('aria-pressed'), 'true');
    assert.match (await rowOf (other).locator ('.brw-nm small').textContent(), /Morph space/);

    // Back in All parameters the button names it; typed, the amount is sent.
    await page.click ('.brw [data-act="browse"]');
    await drawn();
    assert.equal (await page.$eval ('.adv .mph', e => e.textContent), other);
    const field = (await visible ('input[data-fid="ro-morph"]'))[0];
    await field.fill ('40');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'morph')).at (-1).morph, 40);
    await drawn();
    assert.ok (! (await page.$eval ('.adv .mph', e => e.classList.contains ('off'))), 'lit while Morph is up');

    // Pressed again in Spaces, it clears; from the plugin (a scene, a session) it is shown as it comes.
    await page.click ('.adv .mph');
    await drawn();
    await rowOf (other).hover();
    await rowOf (other).locator ('.brw-mor').click();
    assert.equal ((await sentWith ('ui', 'morphSpace')).at (-1).morphSpace, '');
    await page.click ('.brw [data-act="browse"]');
    await fromPlugin ('state', { ui: { morphSpace: otherId } });
    await drawn();
    assert.equal (await page.$eval ('.adv .mph', e => e.textContent), other);
    await fromPlugin ('state', { ui: { morphSpace: 'no-such-space' } });
    await drawn();
    assert.equal (await page.$eval ('.adv .mph', e => e.textContent), 'None');
    assert.deepEqual (errors, []);
});

test ('Ducking has a button to follow the sidechain, where the host can give one', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const chip = () => page.$eval ('.adv .dsc', e => [e.textContent, e.getAttribute ('aria-pressed'), e.classList.contains ('off')]);

    // Nothing to choose where there is no sidechain (the standalone app).
    await page.click ('[data-act="adv"]');
    await fromPlugin ('state', { ui: { sidechain: 'none' } });
    await drawn();
    assert.equal (await page.$$eval ('.adv .dsc', e => e.length), 0);

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await fromPlugin ('state', { ui: { sidechain: 'on' } });
        await drawn();
        const field = (await visible ('input[data-fid="ro-duck"]'))[0];
        assert.ok (field, look + ': the Ducking value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-duck"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), chip = input.closest ('.row').querySelector ('.dsc');
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), chip: inside (box (chip), row), whole: chip.scrollWidth <= chip.clientWidth + 1 };
        });
        assert.deepEqual (place, { row: true, chip: true, whole: true }, look);
    }

    // Clicked, the choice is sent, and clicked again it goes back.
    assert.deepEqual (await chip(), ['Track', 'false', true]);
    await page.evaluate (() => { window.__sent = []; });
    await page.click ('.adv .dsc');
    assert.equal (Number ((await sentWith ('params', 'duckSidechain')).at (-1).duckSidechain), 1);
    await fromPlugin ('state', { params: { ducking: 40 } });
    await drawn();
    assert.deepEqual (await chip(), ['Side', 'true', false]);
    await page.click ('.adv .dsc');
    assert.equal (Number ((await sentWith ('params', 'duckSidechain')).at (-1).duckSidechain), 0);

    // A session that asks for the sidechain can be turned back even where there is none.
    await fromPlugin ('state', { params: { duckSidechain: 1 }, ui: { sidechain: 'none' } });
    await drawn();
    assert.deepEqual (await chip(), ['Side', 'true', false]);
    await page.click ('.adv .dsc');
    await drawn();
    assert.equal (await page.$$eval ('.adv .dsc', e => e.length), 0);
    assert.deepEqual (errors, []);
});

test ('Spaces: the RT60 and Volume headings order the list, both ways, then let it go, in every look', async () =>
{
    await open ('anodised');

    for (const look of await page.evaluate (() => SKINS.map (s => s.id)))
    {
        await page.goto ('about:blank');
        await open (look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        await drawn();
        const order = () => page.$$eval ('.brw [data-act="pick"]', l => l.map (e => Number (e.getAttribute ('data-v'))));
        const usual = await order();
        assert.ok (usual.length > 5);

        for (const [k, by] of [['rt', 's => decayOf (s.bands)'], ['vol', 's => s.W * s.D * s.H']])
        {
            const head = '[data-act="brwsort"][data-v="' + k + '"]';
            const values = () => page.evaluate (([f, l]) => l.map (i => (0, eval) (f) (SPACES[i])), [by, ids]);
            const line = await page.$eval (head, e => { const r = e.getBoundingClientRect(), h = e.closest ('.brw-hd').getBoundingClientRect(); return r.top >= h.top - 1 && r.bottom <= h.bottom + 1 && r.right <= h.right && e.scrollWidth <= e.clientWidth + 1; });
            assert.ok (line, look + ' ' + k + ': the heading fits its row');

            for (const way of [1, -1])
            {
                await page.click (head);
                var ids = await order();
                const v = await values();
                assert.ok (v.every ((x, i) => ! i || way * (x - v[i - 1]) >= 0), look + ' ' + k + ' ' + way);
                assert.deepEqual ([...ids].sort ((a, b) => a - b), [...usual].sort ((a, b) => a - b), 'every space, once');
                assert.equal (await page.getAttribute (head, 'aria-pressed'), 'true');
                assert.ok (await page.$eval (head, e => e.scrollWidth <= e.clientWidth + 1), look + ': with its arrow');
            }

            await page.click (head);
            assert.deepEqual (await order(), usual, look);
            assert.equal (await page.getAttribute (head, 'aria-pressed'), 'false');
        }

        // Similar has an order of its own.
        await page.click ('[data-act="brwsort"][data-v="rt"]');
        await page.click ('.brw-top [data-act="brwsim"]');
        assert.equal (await page.$ ('[data-act="brwsort"]'), null);
        assert.deepEqual (errors, [], look);
    }
});

test ('Level match sits beside Similar in the Spaces window in every look, and is sent to the plugin', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const pressed = () => page.$eval ('[data-act="brwlvl"]', e => e.getAttribute ('aria-pressed'));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.$eval ('[data-act="browse"]', e => e.click());
        await drawn();
        const place = await page.$eval ('[data-act="brwlvl"]', e =>
        {
            const box = e.getBoundingClientRect(), row = e.closest ('.brw-top'), around = row.getBoundingClientRect();
            const search = row.querySelector ('input').getBoundingClientRect();
            const others = [...row.children].filter (o => o !== e).map (o => o.getBoundingClientRect());
            return { inside: box.left >= around.left - 0.5 && box.right <= around.right + 0.5,
                     apart: others.every (o => o.right <= box.left + 0.5 || o.left >= box.right - 0.5),
                     whole: e.scrollWidth <= e.clientWidth + 1 && box.height <= 40, search: search.width >= 200 };
        });
        assert.deepEqual (place, { inside: true, apart: true, whole: true, search: true }, look);
    }

    assert.equal (await pressed(), 'false');
    await page.evaluate (() => { window.__sent = []; });
    await page.click ('[data-act="brwlvl"]');
    assert.equal (Number ((await sentWith ('params', 'levelMatch')).at (-1).levelMatch), 1);
    assert.equal (await pressed(), 'true');
    await fromPlugin ('state', { params: { levelMatch: 0 } });
    await drawn();
    assert.equal (await pressed(), 'false');
    assert.deepEqual (errors, []);
});

test ('Ducking return has a row in All parameters in every look, and takes seconds', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();
        const field = (await visible ('input[data-fid="ro-duckRet"]'))[0];
        assert.ok (field, look + ': the Ducking return value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-duckRet"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), label = input.closest ('.row').firstElementChild;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1, label: label.textContent };
        });
        assert.deepEqual (place, { row: true, whole: true, label: 'Ducking return' }, look);
    }

    await page.evaluate (() => { window.__sent = []; });
    assert.match (await shown ('ro-duckRet'), /^250\sms$/);
    const field = (await visible ('input[data-fid="ro-duckRet"]'))[0];
    await field.fill ('1.5 s');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'duckReturn')).at (-1).duckReturn, 1500);
    assert.deepEqual (errors, []);
});

test ('Ducking focus has a row in All parameters in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();
        const field = (await visible ('input[data-fid="ro-duckFoc"]'))[0];
        assert.ok (field, look + ': the Ducking focus value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-duckFoc"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), label = input.closest ('.row').firstElementChild;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1, label: label.textContent };
        });
        assert.deepEqual (place, { row: true, whole: true, label: 'Ducking focus' }, look);
    }

    await page.evaluate (() => { window.__sent = []; });
    assert.match (await shown ('ro-duckFoc'), /^0%$/);
    const field = (await visible ('input[data-fid="ro-duckFoc"]'))[0];
    await field.fill ('75');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'duckFocus')).at (-1).duckFocus, 75);
    assert.deepEqual (errors, []);
});

test ('Reverb only is beside Mix in every look and mode, and in All parameters', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const said = () => page.evaluate (() => window.__sent.filter (([m]) => m === 'wetOnly').map (([, p]) => p.on));
    const button = () => page.evaluate (() =>
    {
        const all = [...document.querySelectorAll ('[data-act="wetonly"]')], b = all[0];
        if (! b) return null;
        b.scrollIntoView ({ block: 'nearest' });
        const r = b.getBoundingClientRect(), top = document.elementFromPoint (r.left + r.width / 2, r.top + r.height / 2);
        return { count: all.length, on: b.getAttribute ('aria-pressed'), reached: b.contains (top), inside: r.left >= 0 && r.right <= innerWidth && r.top >= 0 && r.bottom <= innerHeight };
    });

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        for (const mode of ['studio', 'adv', 'stage'])
        {
            const at = look + ', ' + mode;
            await page.evaluate (m => { st.mode = m === 'stage' ? 'stage' : 'studio'; st.adv = m === 'adv'; window.schedule(); }, mode);
            await drawn();
            assert.deepEqual (await button(), { count: 1, on: 'false', reached: true, inside: true }, at);
            await page.click ('[data-act="wetonly"]');
            assert.equal ((await button()).on, 'true', at);
            // On the main screen it stands beside Mix's lock, both of them on Mix's line.
            if (mode === 'studio')
                assert.ok (await page.evaluate (() =>
                {
                    const [w, l] = ['[data-act="wetonly"]', '[data-act="lock"][data-k="mix"]'].map (q => document.querySelector (q).getBoundingClientRect());
                    const gap = l.left - w.right;
                    return gap >= 0 && gap <= 20 && Math.abs ((l.top + l.bottom) - (w.top + w.bottom)) < 4;
                }), at + ': beside the lock');
            await page.click ('[data-act="wetonly"]');
        }
        assert.deepEqual (await said(), [true, false, true, false, true, false], look);
    }

    // It stays on from the main screen into All parameters.
    await page.evaluate (() => { st.mode = 'studio'; st.adv = false; window.__sent = []; window.schedule(); });
    await drawn();
    await page.click ('[data-act="wetonly"]');
    await page.evaluate (() => { st.adv = true; window.schedule(); });
    await drawn();
    assert.deepEqual ([(await button()).on, await said()], ['true', [true]]);
    assert.deepEqual (errors, []);
});

test ('All parameters shows one group at a time, whole, in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    // Every row is in one group, and only one: a parameter left out would be reached by All alone.
    const [rows, grouped] = await page.evaluate (() => [[...MAIN, ...DEEP, 'dens'].sort(), Object.values (ADV_GROUPS).flat().sort()]);
    assert.deepEqual (grouped, rows);

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();
        const all = await page.$$eval ('.adv .row', e => e.length);
        assert.equal (all, rows.length, look + ': All is what opens');
        assert.ok (await page.$eval ('.adv .ph', e => Math.abs (e.querySelector ('.lbl').getBoundingClientRect().top - e.querySelector ('.ph-r').getBoundingClientRect().top) < 12),
                   look + ': the title and its buttons share a line');
        // From the foot of the list, a group starts at its top.
        await page.$eval ('.adv', e => { e.scrollTop = 1000; });

        let sum = 0;
        for (const group of await page.evaluate (() => Object.keys (ADV_GROUPS)))
        {
            await page.$eval ('.adv [data-v="' + group + '"]', e => e.click());
            await drawn();
            const seen = await page.$eval ('.adv', a =>
            {
                const box = e => e.getBoundingClientRect(), panel = box (a);
                const inside = b => b.left >= panel.left - 0.5 && b.right <= panel.right + 0.5 && b.top >= panel.top - 0.5 && b.bottom <= panel.bottom + 0.5;
                return { rows: a.querySelectorAll ('.row').length, top: a.scrollTop,
                         out: [...a.querySelectorAll ('.row, .ph button')].filter (e => ! inside (box (e))).map (e => e.textContent),
                         pressed: [...a.querySelectorAll ('.ph-g [data-v][aria-pressed="true"]')].map (e => e.textContent.toLowerCase()) };
            });
            sum += seen.rows;
            assert.deepEqual ([seen.top, seen.out, seen.pressed], [0, [], [group]], look + ', ' + group);
        }
        assert.equal (sum, all, look);
    }

    // It is kept while the panel is closed and opened, and All brings the rest back.
    await page.click ('.adv [data-act="adv"]');
    await page.click ('[data-act="adv"]');
    await drawn();
    assert.equal (await page.$$eval ('.adv .row', e => e.length), await page.evaluate (() => ADV_GROUPS[st.advGroup].length));
    await page.click ('.adv [data-v="all"]');
    await drawn();
    assert.equal (await page.$$eval ('.adv .row', e => e.length), rows.length);

    // An algorithm's Diffusion and Density are in Tail, where Living tail and Early pattern were.
    await page.evaluate (() => { st.sp = SPACES.findIndex (x => x.algorithm); window.schedule(); });
    await drawn();
    await page.click ('.adv [data-v="tail"]');
    await drawn();
    const labels = await page.$$eval ('.adv .row > span:first-child', e => e.map (x => x.textContent));
    assert.ok (labels.includes ('Diffusion') && labels.includes ('Density') && labels.length === 7, labels.join());
    assert.deepEqual (errors, []);
});

test ('De-ess has a row in All parameters in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();
        const field = (await visible ('input[data-fid="ro-deEss"]'))[0];
        assert.ok (field, look + ': the De-ess value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-deEss"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), label = input.closest ('.row').firstElementChild;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1, label: label.textContent };
        });
        assert.deepEqual (place, { row: true, whole: true, label: 'De-ess' }, look);
    }

    await page.evaluate (() => { window.__sent = []; });
    assert.match (await shown ('ro-deEss'), /^Off$/);
    const field = (await visible ('input[data-fid="ro-deEss"]'))[0];
    await field.fill ('75');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'deEss')).at (-1).deEss, 75);
    assert.deepEqual (errors, []);
});

test ('Drive has a row in All parameters in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();
        const field = (await visible ('input[data-fid="ro-drive"]'))[0];
        assert.ok (field, look + ': the Drive value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-drive"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), label = input.closest ('.row').firstElementChild;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1, label: label.textContent };
        });
        assert.deepEqual (place, { row: true, whole: true, label: 'Drive' }, look);
    }

    await page.evaluate (() => { window.__sent = []; });
    assert.match (await shown ('ro-drive'), /^Off$/);
    const field = (await visible ('input[data-fid="ro-drive"]'))[0];
    await field.fill ('75');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'drive')).at (-1).drive, 75);
    assert.deepEqual (errors, []);
});

test ('Decay is fitted to a number of beats from the note button in its row, in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));
    const decay = () => page.evaluate (() => getV (st, 'decay'));
    const near = (value, wanted, what) => assert.ok (Math.abs (value / wanted - 1) < 0.002, what + ': ' + value + ', not ' + wanted);
    const button = '.adv [data-act="decaybeats"]';

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.adv = true; st.bpm = 0; window.schedule(); });
        await drawn();
        assert.ok (await page.$eval (button, e =>
        {
            const box = x => x.getBoundingClientRect(), panel = box (e.closest ('.adv')), row = box (e.closest ('.row')), b = box (e);
            return row.right <= panel.right + 0.5 && b.right <= row.right + 0.5 && Math.abs ((b.top + b.bottom) - (row.top + row.bottom)) < 5 && b.left >= box (e.closest ('.row').querySelector ('.ro')).right - 0.5;
        }), look + ': the button in its row');

        // No tempo, no change.
        const before = await decay();
        await page.click (button);
        near (await decay(), before, look + ', no tempo');
        assert.match (await page.evaluate (() => st.note), /No tempo/, look);
    }

    // 2.1 s at 120 BPM is nearest 4 beats; then 6, 8, 12, 16, 24 and, as 32 is over 12 s, 1 again.
    await page.evaluate (() => { st.bands = st.bands.map (() => 2.1); st.bands[0] = 1.4; st.bands[7] = 1.05; });
    await fromPlugin ('tempo', { bpm: 120 });
    await page.evaluate (() => { window.__sent = []; });
    for (const beats of [4, 6, 8, 12, 16, 24, 1, 2, 3, 4])
    {
        await page.click (button);
        await drawn();
        near (await decay(), beats / 2, beats + ' beats');
    }
    assert.match (await page.evaluate (() => st.note), /4 beats.*120 BPM/);
    assert.ok (await page.evaluate (() => window.__sent.some (([m]) => m === 'params')), 'sent to the plugin');
    // The curve keeps its shape, all the way round.
    const [low, mid, high] = await page.evaluate (() => [st.bands[0], st.bands[4], st.bands[7]]);
    near (low / mid, 1.4 / 2.1, 'low band');
    near (high / mid, 0.5, 'high band');

    // A band five times as long as the rest reaches its 20 s at 8 beats, so 12 is left out.
    await page.evaluate (() => { st.bands = st.bands.map (() => 3); st.bands[0] = 15; window.schedule(); });
    for (const beats of [8, 1])
    {
        await page.click (button);
        await drawn();
        near (await decay(), beats / 2, 'long bass, ' + beats + ' beats');
    }
    assert.deepEqual (errors, []);
});

test ('Gate syncs to the host tempo from the note button in its row, in every look', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('state', { params: { gate: 140, gateNote: 0 }, ui: { bpm: 120 } });
        await page.click ('[data-act="adv"]');
        await drawn();
        const field = (await visible ('input[data-fid="ro-gate"]'))[0];
        await field.scrollIntoViewIfNeeded();
        const button = (await visible ('[data-act="gatesync"]'))[0];
        assert.ok (button, look + ': no note button beside Gate');
        await page.evaluate (() => { window.__sent = []; });
        await button.click();
        await drawn();
        assert.equal ((await sentWith ('params', 'gateNote')).at (-1).gateNote, 6, look + ': 1/16 is nearest 140 ms');
        assert.equal (await shown ('ro-gate'), '1/16', look);

        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-gate"]')].find (e => box (e).width > 0);
            const row = input.closest ('.row'), panel = box (input.closest ('.adv')), note = box (row.querySelector ('.gsy')), label = row.firstElementChild;
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (box (row), panel), button: inside (note, panel) && note.left >= box (input).right - 0.5, whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1 };
        });
        assert.deepEqual (place, { row: true, button: true, whole: true }, look);

        for (const [typed, note, ms] of [['1/8 dotted', 11, 140], ['500 ms', 12, 140], ['off', 0, 0]])
        {
            const got = await page.evaluate (text =>
            {
                const e = document.querySelector ('input[data-type="gate"]');
                e.value = text;
                e.dispatchEvent (new Event ('change', { bubbles: true }));
                return [st.gateNote, st.gate];
            }, typed);
            assert.deepEqual (got, [note, ms], look + ': ' + typed);
        }

        // From off, it starts on a quarter note, and off again it is as it was.
        await (await visible ('[data-act="gatesync"]'))[0].click();
        await drawn();
        assert.equal (await shown ('ro-gate'), '1/4', look);
        await fromPlugin ('tempo', { bpm: 90 });
        await drawn();
        assert.match (await page.locator ('[data-act="gatesync"]').first().getAttribute ('title'), /667 ms at 90 BPM/, look);
        await (await visible ('[data-act="gatesync"]'))[0].click();
        await drawn();
        assert.equal (await shown ('ro-gate'), 'Off', look);
        assert.deepEqual (errors, [], look);
    }
});

test ('Echo and its time have rows in All parameters in every look, the time as a note or milliseconds', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await fromPlugin ('state', { params: { echo: 0, echoTime: 375, echoNote: 11 }, ui: { bpm: 120 } });
        await page.click ('[data-act="adv"]');
        await drawn();

        for (const [key, text] of [['echo', 'Echo'], ['echoT', 'Echo time']])
        {
            const field = (await visible (`input[data-fid="ro-${key}"]`))[0];
            assert.ok (field, look + ': the ' + text + ' value field');
            await field.scrollIntoViewIfNeeded();
            const place = await page.evaluate (id =>
            {
                const box = e => e.getBoundingClientRect();
                const input = [...document.querySelectorAll (`input[data-fid="ro-${id}"]`)].find (e => box (e).width > 0);
                const row = input.closest ('.row'), panel = box (input.closest ('.adv')), label = row.firstElementChild, note = row.querySelector ('.gsy');
                const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
                return { row: inside (box (row), panel), button: ! note || (inside (box (note), panel) && box (note).left >= box (input).right - 0.5),
                         whole: label.scrollWidth <= label.clientWidth + 1 && input.scrollWidth <= input.clientWidth + 1, label: label.textContent };
            }, key);
            assert.deepEqual (place, { row: true, button: true, whole: true, label: text }, look);
        }

        assert.equal (await shown ('ro-echo'), 'Off', look);
        assert.equal (await shown ('ro-echoT'), '1/8D', look);

        for (const [typed, note, ms] of [['1/4', 12, 375], ['250 ms', 9, 375], ['0.5 s', 12, 375], ['off', 12, 375]])
        {
            const got = await page.evaluate (text =>
            {
                const e = document.querySelector ('input[data-type="echoT"]');
                e.value = text;
                e.dispatchEvent (new Event ('change', { bubbles: true }));
                return [st.echoNote, st.echoT];
            }, typed);
            assert.deepEqual (got, [note, ms], look + ': ' + typed);
        }

        await fromPlugin ('tempo', { bpm: 90 });
        await drawn();
        const button = (await visible ('[data-act="echosync"]'))[0];
        assert.match (await button.getAttribute ('title'), /667 ms at 90 BPM/, look);
        await page.evaluate (() => { window.__sent = []; });
        await button.click();
        await drawn();
        assert.equal ((await sentWith ('params', 'echoNote')).at (-1).echoNote, 0, look);
        assert.match (await shown ('ro-echoT'), /^375\sms$/, look);
        await (await visible ('[data-act="echosync"]'))[0].click();
        await drawn();
        assert.equal (await shown ('ro-echoT'), '1/8', look + ': 1/8 is nearest 375 ms at 90 BPM');
        assert.deepEqual (errors, [], look);
    }

    await page.evaluate (() => { window.__sent = []; });
    const field = (await visible ('input[data-fid="ro-echo"]'))[0];
    await field.fill ('40');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'echo')).at (-1).echo, 40);
});

test ('Shimmer has a row in All parameters in every look, with an interval button beside its amount', async () =>
{
    await open ('anodised');
    const looks = await page.evaluate (() => SKINS.map (s => s.id));

    for (const look of looks)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.click ('[data-act="adv"]');
        await drawn();

        // The row sits inside the panel, and its interval button inside the row, once scrolled to.
        const field = (await visible ('input[data-fid="ro-shim"]'))[0];
        assert.ok (field, look + ': the Shimmer value field');
        await field.scrollIntoViewIfNeeded();
        const place = await page.evaluate (() =>
        {
            const box = e => e.getBoundingClientRect();
            const input = [...document.querySelectorAll ('input[data-fid="ro-shim"]')].find (e => box (e).width > 0);
            const panel = box (input.closest ('.adv')), row = box (input.closest ('.row')), chip = box (input.closest ('.row').querySelector ('.shi'));
            const inside = (a, b) => a.left >= b.left - 0.5 && a.right <= b.right + 0.5 && a.top >= b.top - 0.5 && a.bottom <= b.bottom + 0.5;
            return { row: inside (row, panel), chip: inside (chip, row), label: input.closest ('.row').firstElementChild.textContent };
        });
        assert.deepEqual (place, { row: true, chip: true, label: 'Shimmer' }, look);
    }

    // Typed, the amount is sent; the button steps through the intervals and is sent as the choice.
    await page.evaluate (() => { window.__sent = []; });
    const field = (await visible ('input[data-fid="ro-shim"]'))[0];
    assert.equal (await shown ('ro-shim'), 'Off');
    assert.ok (await page.$eval ('.adv [data-act="shimint"]', e => e.classList.contains ('off')), 'dimmed while shimmer is off');
    await field.fill ('35');
    await page.keyboard.press ('Enter');
    assert.equal ((await sentWith ('params', 'shimmer')).at (-1).shimmer, 35);
    assert.equal (await page.$eval ('.adv [data-act="shimint"]', e => e.textContent), '+12');
    await drawn();
    await page.click ('.adv [data-act="shimint"]');
    assert.equal ((await sentWith ('params', 'shimmerInterval')).at (-1).shimmerInterval, 4);
    await drawn();
    assert.deepEqual (await page.$eval ('.adv [data-act="shimint"]', e => [e.textContent, e.getAttribute ('aria-label'), e.classList.contains ('off')]),
                      ['+19', 'Shimmer interval: Octave and fifth up (+19 semitones)', false]);

    // From the host, a choice the page shows as it is; the last steps round to the first.
    await fromPlugin ('state', { params: { shimmerInterval: 5 } });
    await drawn();
    assert.equal (await page.$eval ('.adv [data-act="shimint"]', e => e.textContent), '+24');
    await page.click ('.adv [data-act="shimint"]');
    assert.equal ((await sentWith ('params', 'shimmerInterval')).at (-1).shimmerInterval, 0);
    await drawn();
    assert.equal (await page.$eval ('.adv [data-act="shimint"]', e => e.getAttribute ('aria-label')), 'Shimmer interval: Octave down (minus 12 semitones)');
    assert.deepEqual (errors, []);
});

test ('Dropped presets are added, and an impulse response dropped with one plays when the preset lacks its own', async () =>
{
    await open ('field');
    const drop = files => page.evaluate (async files =>
    {
        const data = new DataTransfer();
        files.forEach (([name, text]) => data.items.add (new File ([text], name)));
        window.__sent = [];
        document.querySelector ('#live').dispatchEvent (new DragEvent ('drop', { bubbles: true, cancelable: true, dataTransfer: data }));
        await new Promise (r => setTimeout (r, 100));
    }, files);

    await fromPlugin ('state', { ui: { irEvent: 1 } });
    await drop ([['Theirs.drenchedpreset', '<a>'], ['Hall "B".wav', 'RIFF']]);
    assert.deepEqual (await sentAs ('presetAdd', 1), [{ files: [{ name: 'Theirs', text: '<a>' }] }]);
    assert.equal (await page.evaluate (() => window.__sent.filter (([n]) => n === 'dropIr').length), 0, 'the preset first');
    await drawn();
    assert.ok (await page.$ ('.prs'), 'the Presets window opens');

    const answer = { list: [{ name: 'Theirs', space: 'Hall', problem: '' }], current: 'Theirs', message: 'Theirs loaded.', failed: false };
    await fromPlugin ('presets', { ...answer, missing: 'hall "b".WAV' });
    const [start] = await sentAs ('dropIr', 1);
    assert.equal (start.name, 'Hall "B".wav');
    assert.equal (start.keep, true, 'the preset\'s settings stay');
    const said = async () => { await drawn(); return page.$eval ('.prs .cft .ct', e => [e.textContent, e.classList.contains ('err')]); };
    const read = () => page.waitForFunction (() => window.__sent.some (([n, p]) => n === 'dropIr' && p.stage === 'end'));
    assert.deepEqual (await said(), ['Theirs is in your presets. Reading Hall "B".wav\u2026', false]);

    // The preset's own file is missing, which needn't be said while the one dropped for it is read.
    await read();
    await fromPlugin ('state', { ui: { irEvent: 2, irError: 'Drenched can\'t find Hall "B".wav.' } });
    assert.match (await page.evaluate (() => st.note), /^Reading/);

    // Only once it has been read is it said to play, or not to.
    await fromPlugin ('dropRead', { name: 'Hall "B".wav', error: '', plays: true });
    assert.deepEqual (await said(), ['Hall "B".wav plays now. Choose Update to keep it with the preset.', false]);
    await fromPlugin ('dropRead', { name: 'Hall "B".wav', error: 'Hall "B".wav is <empty>.', plays: false });
    assert.deepEqual (await said(), ['That didn\u2019t load. Hall "B".wav is <empty>.', true]);
    await fromPlugin ('dropRead', { name: 'Hall "B".wav', error: '', plays: false });
    assert.match ((await said())[0], /^Hall "B"\.wav isn.t playing, because something else was chosen/);
    await fromPlugin ('state', { ui: { irEvent: 3, irError: 'Drenched can\'t find Other.wav.' } });
    assert.match (await page.evaluate (() => st.note), /find Other\.wav/, 'and later ones are said');

    // Only once, and only for the file the preset names.
    for (const missing of ['Other.wav', ''])
    {
        await drop ([['Theirs.drenchedpreset', '<a>'], ['Hall "B".wav', 'RIFF']]);
        await fromPlugin ('presets', { ...answer, missing });
        await fromPlugin ('presets', { ...answer, missing: 'Hall "B".wav' });
        assert.equal (await page.evaluate (() => window.__sent.filter (([n]) => n === 'dropIr').length), 0, 'missing: ' + missing);
    }

    // The right one of several: by its size, which a renamed download keeps, then by either of
    // the names it may have come with, the sender's copy first.
    const lost = { missing: 'plate.wav', missingCopy: 'plate 2.wav' };
    const cases = [
        [lost, ['Other.wav', 'plate.wav'], 'plate.wav', false],
        [lost, ['plate.wav', 'plate 2.wav'], 'plate 2.wav', false],
        [{ ...lost, missingBytes: 9 }, ['plate 2.wav', 'plate.wav', 'plate (1).wav!!'], 'plate (1).wav', false],
        [{ ...lost, missingBytes: 9 }, ['other.wav!!', 'plate.wav!!'], 'plate.wav', false],
        [{ ...lost, missingBytes: 9 }, ['Other.wav', 'plate.wav'], 'plate.wav', true],
        [{ missing: 'E\u0301glise.wav' }, ['\u00c9glise.wav'], '\u00c9glise.wav', false]
    ];

    for (const [missing, files, name, another] of cases)
    {
        // Those marked !! are nine bytes long, the rest four.
        await drop ([['Theirs.drenchedpreset', '<a>'], ...files.map (f => [f.replace ('!!', ''), f.endsWith ('!!') ? 'RIFF56789' : 'RIFF'])]);
        await fromPlugin ('presets', { ...answer, ...missing });
        assert.equal ((await sentAs ('dropIr', 1))[0].name, name, files.join());
        await read();
        await fromPlugin ('dropRead', { name, error: '', plays: true });
        assert.equal (/isn.t the file the preset was saved with/.test ((await said())[0]), another, files.join());
    }

    // All the files of a split one: by name whatever else came with them, the sender's copies
    // first, or by their size together if they were renamed. Part of one is no use.
    const split = { missing: ['Hall L.wav', 'Hall R.wav'], missingCopy: ['Hall 2 L.wav', 'Hall 2 R.wav'], missingBytes: 8 };
    const splits = [
        [split, ['Other.wav', 'hall r.wav', 'Hall L.wav'], ['Hall L.wav', 'hall r.wav'], false],
        [{ ...split, missingBytes: 0 }, ['Hall L.wav', 'Hall 2 R.wav', 'Hall R.wav', 'Hall 2 L.wav'], ['Hall 2 L.wav', 'Hall 2 R.wav'], false],
        [split, ['Hall R (1).wav', 'Hall L (1).wav'], ['Hall R (1).wav', 'Hall L (1).wav'], false],
        [{ ...split, missingBytes: 9 }, ['Hall R.wav', 'Hall L.wav'], ['Hall L.wav', 'Hall R.wav'], true],
        [split, ['Hall L.wav', 'Hall 2 R.wav', 'Other.wav'], null],
        [split, ['Hall L.wav'], null],
        [{ ...split, missingBytes: 4 }, ['Hall L.wav'], null]
    ];

    for (const [missing, files, sent, another] of splits)
    {
        await drop ([['Theirs.drenchedpreset', '<a>'], ...files.map (f => [f, 'RIFF'])]);
        await fromPlugin ('presets', { ...answer, ...missing });

        if (! sent)
        {
            assert.equal (await page.evaluate (() => window.__sent.filter (([n]) => n === 'dropIr').length), 0, files.join());
            continue;
        }

        const [one] = await sentAs ('dropIr', 1);
        assert.deepEqual (one.files.map (f => f.name), sent, files.join());
        assert.equal (one.keep, true);
        assert.deepEqual (await said(), ['Theirs is in your presets. Reading ' + sent.join (' and ') + '\u2026', false]);
        await read();
        await fromPlugin ('dropRead', { name: 'Hall L+R.wav', error: '', plays: true });
        assert.equal ((await said())[0], 'Hall L+R.wav plays now' + (another ? ', though it isn\u2019t the file the preset was saved with' : '') + '. Choose Update to keep it with the preset.');
    }

    await fromPlugin ('presets', { ...answer, ...split });
    await drop ([['Hall L.wav', 'RIFF'], ['Plate.wav', 'RIFF!']]);
    assert.deepEqual ((await sentAs ('dropIr', 1))[0].files.map (f => f.name), ['Hall L.wav', 'Plate.wav'], 'for the plugin to refuse');
    await read();
    await fromPlugin ('dropFailed', { name: 'Hall L.wav and Plate.wav', why: 'Name them <alike>.', large: false });
    assert.deepEqual (await said(), ['Those files aren\u2019t one impulse response. Name them <alike>.', true]);

    // Dropped afterwards, as the window asks, with what went wrong said there too.
    await fromPlugin ('presets', { ...answer, missing: 'plate.wav', missingCopy: '' });
    await drop ([['score.pdf', 'x']]);
    assert.match ((await said())[0], /^score\.pdf isn.t an impulse response/);
    assert.ok ((await said())[1]);
    await drop ([['Other.wav', 'RIFF'], ['plate.wav', 'RIFF']]);
    assert.equal ((await sentAs ('dropIr', 1))[0].name, 'plate.wav');
    assert.deepEqual (await said(), ['Reading plate.wav\u2026', false]);
    await read();
    await fromPlugin ('dropRead', { name: 'plate.wav', error: '', plays: true });
    assert.match ((await said())[0], /plays now\. Choose Update/);
    await fromPlugin ('dropFailed', { name: 'plate.wav' });
    assert.match ((await said())[0], /^plate\.wav didn.t reach the plugin whole/);

    // Over whatever is open, the looks and the tips too.
    for (const [open, value] of [['skins', true], ['tour', 0]])
    {
        await page.evaluate (([key, value]) => { st.prs = false; st[key] = value; window.schedule(); }, [open, value]);
        await drawn();
        await drop ([['Theirs.drenchedpreset', '<a>']]);
        await drawn();
        assert.deepEqual (await page.evaluate (() => [! st.skins, st.tour, ! document.querySelector ('.prs').inert]), [true, null, true], open);
    }

    await drop ([['One.drenchedpreset', '1'], ['Two.DrenchedPreset', '2'], ['Hall "B".wav', 'RIFF']]);
    assert.deepEqual (await sentAs ('presetAdd', 1), [{ files: [{ name: 'One', text: '1' }, { name: 'Two', text: '2' }] }]);
    await fromPlugin ('presets', { ...answer, message: 'One, Two are in your presets.' });
    assert.match ((await said())[0], /^One, Two are in your presets\. An impulse response is only used/);
    await drop ([['Huge.drenchedpreset', 'x'.repeat (4 * 1024 * 1024)]]);
    assert.equal (await page.evaluate (() => window.__sent.filter (([n]) => n === 'presetAdd').length), 0);
    assert.match (await page.evaluate (() => st.note), /too large/);
    assert.deepEqual (errors, []);
});

test ('Presets: saved, loaded, renamed, and replaced or deleted only when asked twice', async () =>
{
    await open ('anodised');
    await page.click ('[data-act="browse"]');
    await page.click ('.brw [data-act="presets"]');
    await sentAs ('presetsOpen', 1);
    const list = [{ name: 'Lead "A"', space: 'Hall', problem: '' }, { name: 'Verse', space: 'Plate', problem: '' },
                  { name: '<img src=x onerror=window.__ran=1>', space: '', problem: 'This preset can\'t be read.' }];
    await fromPlugin ('presets', { list, current: 'Verse', message: '', failed: false });
    await drawn();
    assert.equal (await page.$$eval ('.prs .scr', r => r.length), 3);
    assert.equal (await page.$eval ('.prs .scr[aria-current="true"] input', e => e.value), 'Verse');
    assert.ok (await page.$eval ('.prs .scr:nth-child(3) [data-act="prsload"]', e => e.disabled), 'one that can\'t be read can\'t be loaded');
    assert.equal (await page.evaluate (() => window.__ran), undefined);

    // Saved under the typed name, with Enter or the button; the field is then empty.
    await page.fill ('[data-in="prsName"]', '  Chorus ');
    await page.keyboard.press ('Enter');
    assert.deepEqual (await sentAs ('presetSave', 1), [{ name: 'Chorus' }]);
    await page.click ('[data-act="prssave"]');
    assert.deepEqual ((await sentAs ('presetSave', 2)).at (-1), { name: '' }, 'no name: the plugin names it for the space');

    await page.click ('.prs .scr:nth-child(1) [data-act="prsload"]');
    assert.deepEqual (await sentAs ('presetLoad', 1), [{ name: 'Lead "A"' }]);

    // Update and Delete ask first, one at a time.
    await page.click ('.prs .scr:nth-child(1) [data-act="prsdelete"]');
    await drawn();
    assert.equal (await page.$eval ('.prs .scr:nth-child(1) [data-act="prsdelete"]', e => e.textContent), 'Sure?');
    await page.click ('.prs .scr:nth-child(2) [data-act="prsupdate"]');
    await drawn();
    assert.equal (await page.$eval ('.prs .scr:nth-child(1) [data-act="prsdelete"]', e => e.textContent), 'Delete', 'asked about another: no longer asking');
    assert.deepEqual (await page.evaluate (() => window.__sent.filter (([n]) => /^preset(Update|Delete)$/.test (n))), []);
    await page.click ('.prs .scr:nth-child(2) [data-act="prsupdate"]');
    assert.deepEqual (await sentAs ('presetUpdate', 1), [{ name: 'Verse' }]);

    // Renamed in place; a name another preset has is refused before it is sent.
    await page.fill ('.prs .scr:nth-child(2) input', 'lead "a"');
    await page.keyboard.press ('Enter');
    await drawn();
    assert.match (await page.textContent ('.prs .ct.err'), /already a preset called Lead "A"/);
    assert.equal (await page.$eval ('.prs .scr:nth-child(2) input', e => e.value), 'Verse');
    await page.fill ('.prs .scr:nth-child(2) input', 'Bridge');
    await page.keyboard.press ('Enter');
    assert.deepEqual (await sentAs ('presetRename', 1), [{ name: 'Verse', to: 'Bridge' }]);

    // Escape undoes an edit, then closes the window.
    await page.fill ('.prs .scr:nth-child(1) input', 'other');
    await page.keyboard.press ('Escape');
    assert.equal (await page.$eval ('.prs .scr:nth-child(1) input', e => e.value), 'Lead "A"');
    await page.keyboard.press ('Escape');
    await drawn();
    assert.equal (await page.$ ('.prs'), null);
    assert.deepEqual (errors, []);
});

test ('The Waterfall window shows the response as a waveform too, whole or its start, in every look', async () =>
{
    const response = { seconds: 2, bands: [], waterfall: Array.from ({ length: 40 }, () => Array.from ({ length: 31 }, () => -20)), sliceSeconds: 0.05,
                       decay: Array.from ({ length: 200 }, (_, i) => -i * 0.3), decayStep: 0.01, rt60: Array (8).fill (2), wave: wave (2), early: wave (0.2) };
    const view = (id) => '[data-act="wfview"][data-v="' + id + '"]';

    // The row above the drawing fits: no words are cut short, and nothing overlaps.
    const rowFits = async (what) =>
    {
        const row = await page.evaluate (() => [...document.querySelectorAll ('.wfw .wfh > span')].map (e => ({ cut: e.scrollWidth > e.clientWidth + 1, left: e.getBoundingClientRect().left, right: e.getBoundingClientRect().right })));
        assert.ok (row.length === 2 && ! row.some (r => r.cut) && row[0].right <= row[1].left, what + ': ' + JSON.stringify (row));
    };

    // How far the drawing reaches above and below the middle of each lane at the click, and just beside it.
    const reach = () => page.evaluate (() =>
    {
        const cv = document.querySelector ('canvas[data-cv="wf"]'), scale = cv.width / 538, ctx = cv.getContext ('2d'), accent = document.createElement ('canvas').getContext ('2d');
        accent.fillStyle = getComputedStyle (cv).getPropertyValue ('--ac');
        accent.fillRect (0, 0, 1, 1);
        const ac = accent.getImageData (0, 0, 1, 1).data;
        const column = (x) => [6, 129].map (top =>
        {
            const px = ctx.getImageData (Math.round (x * scale), Math.round (top * scale), 1, Math.round (112 * scale)).data, on = [];
            for (let i = 0; i < px.length; i += 4)
                if (px[i + 3] > 200 && [0, 1, 2].every (k => Math.abs (px[i + k] - ac[k]) < 12))
                    on.push (i / 4 / scale);
            return on.length ? [Math.round (56 - on[0]), Math.round (on.at (-1) - 56)] : null;
        });
        return { click: column (40 + 484 * 120.5 / 480), beside: column (40 + 484 * 0.4) };
    });

    for (const look of everyLook)
    {
        await page.goto ('about:blank');
        await open (look);
        await page.evaluate (() => { st.wf = true; window.schedule(); });
        await drawn();
        await fromPlugin ('analysis', response);
        await drawn();
        assert.equal (await page.getAttribute (view ('energy'), 'aria-pressed'), 'true', look + ': it opens on the energy');
        await rowFits (look + ' energy');

        for (const [id, name] of [['wave', 'whole'], ['early', 'first 0.2 seconds']])
        {
            await page.click (view (id));
            await drawn();
            assert.equal (await page.getAttribute (view (id), 'aria-pressed'), 'true', look);
            assert.equal (await page.locator ('.wfv [aria-pressed="true"]').count(), 1, look);
            assert.ok ((await page.getAttribute ('canvas[data-cv="wf"]', 'aria-label')).includes (name), look + ': the drawing says what it shows');

            const { click, beside } = await reach();
            assert.ok (click[0] && click[0][0] > 50 && click[0][1] < 4, look + ' ' + id + ': the left goes up at the click: ' + click[0]);
            assert.ok (click[1] && click[1][1] > 50 && click[1][0] < 4, look + ' ' + id + ': the right goes down there: ' + click[1]);
            assert.ok (beside.every (b => b && b[0] < 4 && b[1] < 4), look + ' ' + id + ': elsewhere a thin line: ' + beside);
            await rowFits (look + ' ' + id);
        }
    }

    // Two outputs that cancel leave nothing to draw, and it says so rather than fail.
    await fromPlugin ('analysis', { ...response, wave: { seconds: 2, low: [[], []], high: [[], []] } });
    await page.click (view ('wave'));
    await drawn();
    await page.click (view ('energy'));
    await drawn();
    assert.equal (await page.getAttribute (view ('energy'), 'aria-pressed'), 'true');
    assert.deepEqual (errors, []);
});

test ('The Waterfall kept open in a window of its own shows that alone, whole in every look, and changes nothing', async () =>
{
    // The button hands the view over and gives the main display back.
    await open ('anodised');
    await page.click ('[data-act="wf"]');
    await page.click ('[data-act="wfview"][data-v="early"]');
    await page.click ('[data-act="wfout"]');
    assert.deepEqual (await sentAs ('displayWindow', 1), [{ view: 'early' }]);
    assert.equal (await page.$ ('.wfd'), null);
    assert.deepEqual (errors, []);

    const response = { seconds: 2, bands: [], waterfall: Array.from ({ length: 40 }, () => Array.from ({ length: 31 }, () => -20)), sliceSeconds: 0.05,
                       decay: Array.from ({ length: 200 }, (_, i) => -i * 0.3), decayStep: 0.01, rt60: Array (8).fill (2), wave: wave (2), early: wave (0.2) };
    const name = 'The Church of the Long and Winding Name That Nobody Would Ever Think to Shorten, York';
    const alone = await browser.newPage ({ viewport: { width: 900, height: 560 } }), wrong = [];
    alone.on ('pageerror', e => wrong.push (String (e)));
    alone.on ('console', m => { if (m.type() === 'error') wrong.push (m.text()); });

    try
    {
        await alone.addInitScript (fakePlugin);
        await alone.addInitScript (() =>
        {
            const look = location.search.slice (3);
            // What a first start and a waiting crash report bring up in the main window has no place here.
            window.__JUCE__.initialisationData = { drenched: [{ display: 'early', ui: { spaceId: 'user', skin: look, ir: { name: 'Hall', missing: false, ch: 2 } }, library: [], tipsSeen: false }] };
        });
        const tell = (event, payload) => alone.evaluate (([n, p]) => window.__fromPlugin (n, p), [event, payload]);
        const settle = () => alone.evaluate (() => new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r))));

        for (const look of everyLook)
        {
            await alone.goto (page0 + '?k=' + look);
            await alone.evaluate (() => document.fonts.ready);
            await tell ('analysis', response);
            await tell ('spectrum', { levels: Array (31).fill (-20) });
            await settle();
            assert.ok (await alone.$ ('.screen.s-' + look), look);
            assert.equal (await alone.textContent ('.wfd h2'), 'Hall', look);
            assert.equal (await alone.getAttribute ('[data-act="wfview"][data-v="early"]', 'aria-pressed'), 'true', look + ': it starts on the view it had');

            await tell ('state', { ui: { ir: { name, missing: false, ch: 2 }, spaceId: 'user' } });

            for (const view of ['wave', 'energy'])
            {
                await alone.click ('[data-act="wfview"][data-v="' + view + '"]');
                await settle();
                const at = await alone.evaluate (() =>
                {
                    const cut = e => e.scrollWidth > e.clientWidth + 1, box = document.querySelector ('.wfd .cbox'), cv = document.querySelector ('canvas[data-cv="wf"]');
                    return { dialogs: document.querySelectorAll ('[role="dialog"]').length, buttons: [...document.querySelectorAll ('button')].map (b => b.dataset.act + ' ' + b.dataset.v),
                             words: [...document.querySelectorAll ('.wfh > span,.wfh > b,.ct')].filter (cut).map (e => e.textContent), title: document.querySelector ('.wfd h2').getBoundingClientRect().right,
                             fits: box.scrollHeight <= box.clientHeight && box.getBoundingClientRect().width === 900 && box.getBoundingClientRect().height === 560,
                             drawn: cv.getContext ('2d').getImageData (0, 0, cv.width, cv.height).data.some (v => v) };
                });
                assert.deepEqual (at.buttons, ['wfview energy', 'wfview wave', 'wfview early'], look);
                assert.deepEqual ([at.dialogs, at.words, at.fits, at.drawn], [0, [], true, true], look + ' ' + view + ': ' + JSON.stringify (at));
                assert.ok (at.title <= 875, look + ': a long name stays inside');
            }

            // Keys do nothing here but what they do in the host.
            await alone.keyboard.press ('Escape');
            await alone.keyboard.press ('?');
            await settle();
            assert.equal (await alone.locator ('.wfd').count(), 1, look + ': Escape doesn\'t empty the window');
            assert.equal (await alone.locator ('.screen > *').count(), 1, look);
            const sent = await alone.evaluate (() => [...new Set (window.__sent.map (([n]) => n))]);
            assert.deepEqual (sent.filter (n => n !== 'hostKey'), ['ready'], look);
        }

        // Another look and another size: the drawing fills the window, as sharp as before.
        await tell ('state', { ui: { skin: 'field' } });
        await alone.setViewportSize ({ width: 1350, height: 840 });
        await settle();
        assert.ok (await alone.$ ('.screen.s-field'));
        const big = await alone.evaluate (() => { const r = document.querySelector ('.wfd .cbox').getBoundingClientRect(), cv = document.querySelector ('canvas[data-cv="wf"]'); return [Math.round (r.width), Math.round (r.height), Math.round (cv.width / 538 * 10) / 10]; });
        assert.deepEqual (big, [1350, 840, 1.5 * await alone.evaluate (() => devicePixelRatio)]);
        assert.deepEqual (wrong, []);
    }
    finally { await alone.close(); }
});

test ('Undo and Redo sit beside A and B in every look, say what they change, and take the usual keys', async () =>
{
    await open ('anodised');

    for (const look of await page.evaluate (() => SKINS.map (s => s.id)))
        for (const mode of ['studio', 'stage'])
        {
            await open (look);
            await page.evaluate (m => { st.mode = m; }, mode);
            await fromPlugin ('history', { undo: 'Mix', redo: '', done: '' });
            await drawn();
            const at = await page.$$eval ('[data-act="undo"],[data-act="redo"],[data-act="bypass"]', l => l.filter (e => e.getClientRects().length).map (e => { const r = e.getBoundingClientRect(); return { act: e.dataset.act, left: r.left, right: r.right, top: r.top, bottom: r.bottom }; }));
            assert.deepEqual (at.map (x => x.act), ['undo', 'redo', 'bypass'], look + ' ' + mode);

            for (const r of at)
                assert.ok (r.left >= 0 && r.right <= 1200 && r.top >= 0 && r.bottom <= 760, look + ' ' + mode + ': ' + JSON.stringify (r));

            // Nothing on the main screen runs off its side.
            const off = await page.$$eval ('button,input', l => l.filter (e => e.getClientRects().length && e.getBoundingClientRect().right > 1200.5 && !e.closest ('[inert],.brw')).map (e => e.outerHTML.slice (0, 80)));
            assert.deepEqual (off, [], look + ' ' + mode);
        }

    await page.goto ('about:blank');
    await open ('anodised');
    const count = (name) => page.evaluate (n => window.__sent.filter (([m]) => m === n).length, name);
    await page.click ('[data-act="undo"]', { force: true });
    await page.keyboard.press ('Control+z');
    assert.equal (await count ('undo'), 0, 'nothing to undo');

    await fromPlugin ('history', { undo: 'Mix', redo: '<b>x</b>', done: 'Undone: Size' });
    await drawn();
    assert.equal (await page.getAttribute ('[data-act="undo"]', 'aria-label'), 'Undo: Mix');
    assert.equal (await page.getAttribute ('[data-act="redo"]', 'aria-label'), 'Redo: <b>x</b>');
    await page.click ('[data-act="undo"]');
    await page.keyboard.press ('Control+z');
    assert.equal (await count ('undo'), 2);
    await page.keyboard.press ('Control+Shift+z');
    assert.equal (await count ('redo'), 1);

    // In a text field the keys are the field's own.
    await page.focus ('input[data-type="mix"]');
    await page.keyboard.press ('Control+z');
    assert.equal (await count ('undo'), 2);

    // Switching to B is between two pauses, so it is no step.
    await page.evaluate (() => { st.mix = 77; window.schedule(); });
    await drawn();
    await page.click ('[data-act="slot"][data-v="B"]');
    await page.evaluate (() => { st.mix = 11; window.schedule(); });
    await drawn();
    const from = await page.evaluate (() => window.__sent.length);
    await page.click ('[data-act="slot"][data-v="A"]');
    await drawn();
    const sent = (await page.evaluate (n => window.__sent.slice (n), from)).filter (([n]) => /^(params|historyPause)$/.test (n));
    assert.deepEqual (sent.map (([n, p]) => n === 'params' ? p.mix : p.on), [true, 77, false]);
    assert.deepEqual (errors, []);
});

test ('Presets: the ready-made ones are listed by job, load, and can be gone back from', async () =>
{
    await page.goto ('about:blank'); // the same address again wouldn't load the page afresh
    await open ('anodised');
    await page.evaluate (() => { st.prs = true; window.schedule(); });
    const ready = [{ name: 'Vocal "plate"', group: 'Vocals', space: 'Plate' }, { name: 'Short plate', group: 'Vocals', space: 'Plate' }, { name: 'Gated drums', group: 'Drums', space: 'Studio' }];
    const send = (extra) => fromPlugin ('presets', { list: [], ready, current: '', currentReady: '', back: false, message: '', failed: false, ...extra });
    await send ({});
    await drawn();

    // With none of your own yet, the ready-made ones are what opens.
    assert.deepEqual (await page.$$eval ('.prs .rdy h3', h => h.map (e => e.textContent)), ['Vocals', 'Drums']);
    assert.equal (await page.$$eval ('.prs .rdy .scr', r => r.length), 3);
    assert.equal (await page.$ ('.prs [data-act="prsdelete"]'), null, 'they can\'t be changed');
    assert.equal (await page.$ ('.prs [data-act="prsback"]'), null, 'nothing to go back to yet');

    await page.click ('.prs .rdy .scr [data-act="prsready"]');
    assert.deepEqual (await sentAs ('presetReady', 1), [{ name: 'Vocal "plate"' }]);
    await send ({ currentReady: 'Vocal "plate"', back: true, message: 'Vocal "plate" loaded.' });
    await drawn();
    assert.equal (await page.$eval ('.prs .scr[aria-current="true"] b', e => e.textContent), 'Vocal "plate"');
    await page.click ('.prs [data-act="prsback"]');
    assert.equal ((await sentAs ('presetBack', 1)).length, 1);

    await page.click ('.prs [data-act="prstab"][data-v="own"]');
    await drawn();
    assert.equal (await page.$ ('.prs .rdy'), null);
    assert.match (await page.textContent ('.prs .sce'), /No presets yet/);
    assert.deepEqual (errors, []);
});

test ('Presets: new instances can open with one from either list, or as Drenched comes', async () =>
{
    await open ('anodised');
    const list = [{ name: 'My "A"', space: 'Plate' }, { name: 'Bad', problem: 'This preset can\'t be read.' }], ready = [{ group: 'Vocals', name: 'Vocal plate', space: 'Plate' }];
    await fromPlugin ('presets', { list, ready });
    await page.evaluate (() => { st.prs = true; st.prsTab = 'own'; window.schedule(); });
    await drawn();
    const pressed = () => page.$$eval ('.prs .scl [aria-pressed]', l => l.map (e => e.getAttribute ('aria-pressed')));
    assert.deepEqual (await pressed(), ['false', 'false']);
    assert.ok (await page.$eval ('.prs .scr:nth-child(2) [data-act="prsstart"]', e => e.disabled), 'not one that can\'t be read');

    await page.click ('.prs .scr:nth-child(1) [data-act="prsstart"]');
    assert.deepEqual (await sentAs ('presetStart', 1), [{ name: 'My "A"', ready: false, on: true }]);
    await fromPlugin ('presets', { list, ready, start: 'My "A"' });
    await drawn();
    assert.deepEqual (await pressed(), ['true', 'false']);
    assert.match (await page.textContent ('.prs .ct'), /New instances open with My "A"\./);
    await page.click ('.prs .scr:nth-child(1) [data-act="prsstart"]');
    assert.deepEqual ((await sentAs ('presetStart', 2)).at (-1), { name: 'My "A"', ready: false, on: false });

    await page.click ('.prs [data-act="prstab"][data-v="ready"]');
    assert.deepEqual (await pressed(), ['false']);
    await page.click ('.prs [data-act="prsstartready"]');
    assert.deepEqual ((await sentAs ('presetStart', 3)).at (-1), { name: 'Vocal plate', ready: true, on: true });
    assert.deepEqual (errors, []);
});

test ('A and B: Presets copies the one in use over the other, and can put it back', async () =>
{
    await page.goto ('about:blank');
    await open ('anodised');
    const presets = async on => { await page.evaluate (v => { st.prs = v; window.schedule(); }, on); await drawn(); };
    const slot = async v => { await presets (false); await page.click ('[data-act="slot"][data-v="' + v + '"]'); await drawn(); };
    const mix = () => page.evaluate (() => st.mix);
    const copy = '.prs [data-act="abcopy"]', back = '.prs [data-act="abback"]';

    await page.evaluate (() => { st.mix = 20; window.schedule(); });
    await presets (true);
    assert.equal (await page.$ (copy), null, 'no B yet, so nothing to copy');
    await slot ('B');
    await presets (true);
    assert.equal (await page.$ (copy), null, 'B starts the same as A');

    await page.evaluate (() => { st.mix = 60; st.bands[0] = 3.3; window.schedule(); });
    await drawn();
    assert.equal (await page.textContent (copy), 'Copy B to A');
    await page.focus (copy);
    await page.keyboard.press ('Enter');
    await drawn();
    assert.equal (await mix(), 60, 'the one in use stays as it is');
    assert.match (await page.textContent ('.prs .ct'), /^Snapshot A is now the same as B\.$/);
    assert.equal (await page.$ (copy), null);
    assert.equal (await page.evaluate (() => document.activeElement.getAttribute ('data-act')), 'abback', 'the keyboard stays on the button');

    // what is copied is a copy: B moves on alone, and can be copied again
    await page.evaluate (() => { st.bands[0] = 4.4; window.schedule(); });
    await drawn();
    assert.equal (await page.textContent (copy), 'Copy B to A');
    await slot ('A');
    assert.deepEqual (await page.evaluate (() => [st.mix, st.bands[0]]), [60, 3.3]);
    await presets (true);
    assert.equal (await page.$ (back), null, 'a switch settles it');

    await page.evaluate (() => { st.mix = 5; window.schedule(); });
    await drawn();
    assert.equal (await page.textContent (copy), 'Copy A to B');
    await page.click (copy);
    await drawn();
    await page.click (back);
    await drawn();
    assert.match (await page.textContent ('.prs .ct'), /^Snapshot B is as it was\.$/);
    await slot ('B');
    assert.deepEqual (await page.evaluate (() => [st.mix, st.bands[0]]), [60, 4.4]);
    assert.deepEqual (errors, []);
});

test ('Presets: a search finds them by name, space or group, in both lists', async () =>
{
    await open ('anodised');
    await fromPlugin ('presets', { list: [{ name: 'My plate', space: 'Plate' }, { name: 'Bus 1', space: 'York Minster' }, { name: 'a.b*', space: 'Hall' }],
                                   ready: [{ group: 'Vocals', name: 'Vocal plate', space: 'Plate' }, { group: 'Drums', name: 'Snare plate', space: 'Plate' }, { group: 'Drums', name: 'Tight room', space: 'Studio' }] });
    await page.evaluate (() => { st.prs = true; st.prsTab = 'ready'; window.schedule(); });
    await drawn();
    const found = () => page.evaluate (() => [...document.querySelectorAll ('.prs .scr')].map (r => r.querySelector ('b') ? r.querySelector ('b').textContent : r.querySelector ('input').value));
    const tabs = () => page.$$eval ('.prs-find [data-act="prstab"]', l => l.map (e => e.textContent));
    const search = async text => { await page.fill ('#prs-q', text); await drawn(); };

    assert.equal ((await found()).length, 3);
    assert.deepEqual (await tabs(), ['Yours', 'Ready-made']);
    await search ('PLATE');
    assert.deepEqual ([await found(), await tabs()], [['Vocal plate', 'Snare plate'], ['Yours 1', 'Ready-made 2']]);
    assert.equal (await page.evaluate (() => document.activeElement.id), 'prs-q', 'typing goes on');
    await search ('drums plate');
    assert.deepEqual (await found(), ['Snare plate']);
    assert.deepEqual (await page.$$eval ('.prs h3', l => l.map (e => e.textContent)), ['Drums'], 'no heading without a preset');
    await page.click ('.prs [data-act="prsready"]');
    assert.equal ((await page.evaluate (() => window.__sent.filter (([m]) => m.startsWith ('preset')).at (-1)))[1].name, 'Snare plate');

    // One list empty, the other not: it says where they are.
    await search ('minster');
    assert.match (await page.textContent ('.prs .sce'), /Nothing here matches .minster.\. There are matches in Yours\./);
    await page.click ('.prs [data-act="prstab"][data-v="own"]');
    assert.deepEqual (await found(), ['Bus 1']);
    await search ('.b*');
    assert.deepEqual (await found(), ['a.b*'], 'read as it is typed');
    await search ('<b>zz');
    assert.match (await page.textContent ('.prs .sce'), /Nothing here matches .<b>zz.\.$/);

    // Saving clears it, so the new preset is in view.
    await page.click ('.prs [data-act="prssave"]');
    assert.equal (await page.inputValue ('#prs-q'), '');
    assert.equal ((await found()).length, 3);
    assert.deepEqual (errors, []);
});

test ('The Spaces and Presets windows stay on the screen in every look, however much they hold', async () =>
{
    await open ('anodised');

    for (const look of await page.evaluate (() => SKINS.map (s => s.id)))
    {
        await open (look);
        await fromPlugin ('presets', { list: Array.from ({ length: 60 }, (_, i) => ({ name: 'Preset ' + (i + 1), space: 'Hall', problem: '' })), ready: Array.from ({ length: 40 }, (_, i) => ({ name: 'Ready ' + i, group: 'Group ' + (i >> 3), space: 'Hall' })), current: '', message: 'x'.repeat (300), failed: true });

        for (const state of [{ browse: true, tipsHidden: ['mix'] }, { browse: false, prs: true, prsTab: 'own', prsBad: true, prsMsg: 'x'.repeat (300) }, { prsTab: 'ready', prsBack: true, abWas: {}, slots: {} }])
        {
            const box = await page.evaluate (async (state) =>
            {
                Object.assign (st, state);
                window.schedule();
                await new Promise (r => requestAnimationFrame (() => requestAnimationFrame (r)));
                const b = document.querySelector ('.cap .cbox').getBoundingClientRect(), last = document.querySelector ('.cap .cbox').lastElementChild.getBoundingClientRect();
                return { top: b.top, bottom: b.bottom, last: last.bottom };
            }, state);
            assert.ok (box.top >= 0 && box.bottom <= 760 && box.last <= box.bottom, look + ': ' + JSON.stringify (box));
        }
    }
});
