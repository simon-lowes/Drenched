// The help catalogue (source/ui/js/help.js): one sentence for every control, read by the tag
// beside the control, the strip and aria-describedby. A control without a sentence, a sentence
// that will not fit the tag, or a stray non-ASCII character (mojibake in the plugin's web view)
// fails here, without a browser.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const here = path.dirname (fileURLToPath (import.meta.url));
const ui = path.resolve (here, '../../source/ui/js');
const read = (f) => fs.readFileSync (path.join (ui, f), 'utf8');

// help.js alone, as the page loads it, then engine.js over it for P and the compositions.
const helpSrc = read ('help.js');
const sandbox = { window: {}, document: {} };
vm.runInNewContext (helpSrc, sandbox);
const HELP = sandbox.HELP;
vm.runInNewContext (read ('engine.js'), sandbox);
const P = sandbox.P;

// Buttons that only ever sit in a window (a dialog): the strip and the tag never describe those,
// so they need no sentence. A new data-act goes in the catalogue as act:<name>, or here.
const WINDOW_ONLY = new Set (['abback', 'abcopy', 'brwclear', 'brwfav', 'brwkind', 'brwword', 'brwsort', 'brwsim', 'brwplay', 'capload', 'capopt', 'capsave', 'capstart', 'capstop', 'capture', 'credits', 'news', 'newsgo', 'eqreset',
    'findir', 'liccode', 'liccopy', 'licgo', 'licoff', 'licoffline', 'licpage', 'licpaste', 'loadir', 'irs', 'lookfront', 'lookin', 'lookout', 'lookplay', 'irsload', 'irsplay', 'irsfolder', 'irssave', 'irsfav', 'irsfavs', 'irspic', 'irspicoff', 'irssort', 'brwlvl', 'note', 'repcopy', 'repdismiss',
    'presets', 'prsdelete', 'prsfolder', 'prsback', 'prsload', 'prsready', 'prssave', 'prsstart', 'prsstartready', 'prstab', 'prsupdate', 'repsend', 'repshow', 'scdelete', 'scenes', 'screcall', 'scstore', 'scupdate', 'skin', 'speakers', 'spkmute', 'spkreset', 'spksolo', 'tips', 'tourback',
    'tournext', 'tourskip', 'micadd', 'grpadd', 'micpick', 'micsolo', 'micinvert', 'micremove', 'grpremove', 'grpout', 'spotget', 'rigundo',
    'taghide', 'tagshow', 'tipsshow', 'thing', 'thingoff', 'thingplay', 'wfview']);

// app: the same as the standalone app says it, where a sentence speaks of a DAW
const sentences = (e) => [e.tip, e.on, ...(e.v ? Object.values (e.v) : []), ...(e.app ? [e.app.tip, e.app.on] : [])].filter (s => s != null);

test ('help.js is plain ASCII data', () =>
{
    assert.match (helpSrc, /^[\x00-\x7f]*$/, 'non-ASCII in help.js: write it as a \\u escape');
    assert.doesNotMatch (helpSrc, /=>|document\.|window\.|JUCE|addEventListener/, 'help.js is data, not code');
});

test ('every parameter and every button on the screen has a sentence', () =>
{
    for (const k of Object.keys (P))
        assert.ok (HELP[k] && HELP[k].tip, 'no help for parameter ' + k);

    const acts = new Set();
    for (const f of ['engine.js', 'app.js', 'rig.js', 'look.js', 'through.js', 'desk.js'])
        for (const m of read (f).matchAll (/data-(?:act|help)="([a-z]+)"|\b(?:tool|deskBtn)\('([a-z]+)'/g))
            acts.add (m[1] || m[2]);
    acts.add ('toggle'); // toggle reads its parameter's entry
    for (const a of acts)
        if (a !== 'toggle' && ! WINDOW_ONLY.has (a))
            assert.ok (HELP['act:' + a], 'no help for the button data-act="' + a + '" (add act:' + a + ' to help.js, or list it as window-only)');
    for (const a of WINDOW_ONLY)
        assert.ok (acts.has (a), 'window-only button ' + a + ' no longer exists');
    for (const k of Object.keys (HELP))
        if (k.startsWith ('act:'))
            assert.ok (acts.has (k.slice (4)), k + ' describes a button the page does not have');
});

test ('each sentence fits the tag: one sentence, 75 characters or fewer, ending with a full stop', () =>
{
    for (const [k, e] of Object.entries (HELP))
    {
        if (k.startsWith ('act:'))
            assert.ok (e.n && e.n.length <= 24, k + ' needs a short name');
        assert.ok (sentences (e).length > 0, k + ' has no sentence');
        for (const s of sentences (e))
        {
            assert.ok (s.length >= 40 && s.length <= 75, k + ': ' + s.length + ' characters: "' + s + '"');
            assert.match (s, /^[A-Z][^<>]*\.$/, k + ': one sentence in the third person, ending with a full stop: "' + s + '"');
            assert.doesNotMatch (s, /\. [A-Z]/, k + ': more than one sentence: "' + s + '"');
            assert.match (s, /^[\x20-\x7e’]*$/, k + ': only ASCII and the apostrophe: "' + s + '"');
        }
        for (const more of [e.more, e.app && e.app.more])
            if (more)
                assert.match (more, /\.$/, k + ': more ends with a full stop');
    }
});

test ('a sentence does not start with the control\'s own name', () =>
{
    for (const [k, e] of Object.entries (HELP))
    {
        const name = (k.startsWith ('act:') ? e.n : P[k] && P[k].l) || '';
        for (const s of sentences (e))
            assert.ok (! name || ! s.toLowerCase().startsWith (name.toLowerCase() + ' '), k + ' repeats its name: "' + s + '"');
    }
});
