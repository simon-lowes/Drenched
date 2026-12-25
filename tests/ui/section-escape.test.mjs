// Section view SVG escaping (source/ui/js/engine.js): verifies that malicious space names
// cannot break out of the SVG <text> element and inject links or UI controls.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const here = path.dirname (fileURLToPath (import.meta.url));
const ui = path.resolve (here, '../../source/ui/js');
const read = (f) => fs.readFileSync (path.join (ui, f), 'utf8');

const sandbox = { window: {}, document: {} };
vm.runInNewContext (read ('help.js'), sandbox);
vm.runInNewContext (read ('engine.js'), sandbox);

test ('planView escapes malicious sp.name in Section view SVG', () =>
{
    // The drawing writes a short name whole and takes the middle out of a long one: neither may
    // bring its own tags, and a cut may not leave half of an escaped character.
    const payloads = {
        '</text></svg><a data-act="loadir">Go</a>': '&lt;/TEXT&gt;&lt;/SVG&gt;&lt;A DATA-ACT=&quot;LOADIR&quot;&gt;GO&lt;/A&gt;',
        '</text></svg><a href="file://evil/share/ir.wav" data-act="loadir">Click</a><text>': '&lt;/TEXT&gt;&lt;/SVG&gt;&lt;A HREF=&quot;FILE\u2026CLICK&lt;/A&gt;&lt;TEXT&gt;',
    };
    const sp = sandbox.SPACES[0];
    const originalName = sp.name;

    const draw = (name) =>
    {
        sp.name = name;
        const state = sandbox.newState();
        state.skin = 'section';
        state.view = 'section';
        return sandbox.planView (state, 664, 620);
    };

    try
    {
        const plain = draw ('Hall');

        for (const [payload, escaped] of Object.entries (payloads))
        {
            const svg = draw (payload);

            // Must contain the escaped payload inside the <text> element, never raw injected tags.
            assert.ok (! svg.includes ('<a href="file://'), 'raw <a> link must not be injected into SVG');
            assert.ok (! svg.includes ('data-act="loadir"'), 'raw data-act attribute must not be injected');
            assert.equal (svg.split ('</svg>').length - 1, 1, 'SVG must only close once at the end');
            assert.equal (svg.split ('<').length, plain.split ('<').length, 'the name must not add a tag of its own');
            assert.ok (svg.includes ('LONGITUDINAL SECTION, ' + escaped + '</text>'),
                'malicious sp.name must be XML/HTML-escaped in LONGITUDINAL SECTION label');
        }
    }
    finally
    {
        sp.name = originalName;
    }
});
