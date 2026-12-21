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
    const payload = '</text></svg><a href="file://evil/share/ir.wav" data-act="loadir">Click</a><text>';
    const sp = sandbox.SPACES[0];
    const originalName = sp.name;

    try
    {
        sp.name = payload;
        const state = sandbox.newState();
        state.skin = 'section';
        state.view = 'section';

        const svg = sandbox.planView (state, 664, 620);

        // Must contain the escaped payload inside the <text> element, never raw injected tags.
        assert.ok (! svg.includes ('<a href="file://'), 'raw <a> link must not be injected into SVG');
        assert.ok (! svg.includes ('data-act="loadir"'), 'raw data-act attribute must not be injected');
        assert.equal (svg.split ('</svg>').length - 1, 1, 'SVG must only close once at the end');
        assert.ok (svg.includes ('&lt;/TEXT&gt;&lt;/SVG&gt;&lt;A HREF=&quot;FILE://EVIL/SHARE/IR.WAV&quot;'),
            'malicious sp.name must be XML/HTML-escaped in LONGITUDINAL SECTION label');
    }
    finally
    {
        sp.name = originalName;
    }
});
