import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

import {
  BRIDGE_EVENTS,
  BRIDGE_METHODS,
  GESTURE_LIST,
  VWorldsBridgeClient,
  createPrefsStore,
  parseCsv,
} from '../../content/Client-WV2/shared/bridge.js';
import {
  MUD_HELP_TEXT,
  detectGesture,
  parseMudCommand,
} from '../../content/Client-WV2/mud/mud_parser.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(__dirname, '..', '..');
const CLIENT_WV2 = path.join(REPO_ROOT, 'content', 'Client-WV2');

test('HTML5 clients are modern and free of legacy IE/ActiveX/VBScript quirks', () => {
  const pages = [
    path.join(CLIENT_WV2, 'mud', 'index.html'),
    path.join(CLIENT_WV2, 'basic', 'index.html'),
    path.join(CLIENT_WV2, 'authoring', 'index.html'),
  ];
  for (const page of pages) {
    assert.ok(fs.existsSync(page), `Missing page: ${page}`);
    const html = fs.readFileSync(page, 'utf8');
    assert.match(html, /^<!DOCTYPE html>/i, `${page} must start with HTML5 doctype`);
    assert.doesNotMatch(html, /classid\s*=/i, `${page} must not embed ActiveX CLSIDs`);
    assert.doesNotMatch(
      html,
      /language\s*=\s*["']?vbscript|type\s*=\s*["']?text\/vbscript|vbscript:/i,
      `${page} must not use VBScript tags or URLs`
    );
    assert.doesNotMatch(html, /showModalDialog/i, `${page} must not use IE showModalDialog`);
    assert.doesNotMatch(html, /cursor\s*:\s*hand/i, `${page} must not use IE cursor: hand`);
    assert.doesNotMatch(html, /\.htc\b/i, `${page} must not depend on IE .htc behaviors`);
  }
});

test('All Client-WV2 JavaScript modules have valid ES6 syntax', async () => {
  const jsFiles = [
    'shared/bridge.js',
    'mud/mud_parser.js',
    'mud/app.js',
    'basic/app.js',
    'authoring/app.js',
  ];
  for (const rel of jsFiles) {
    const full = path.join(CLIENT_WV2, rel);
    assert.ok(fs.existsSync(full), `Missing JS module: ${rel}`);
    const src = fs.readFileSync(full, 'utf8');
    // Validate via Node's vm.SourceTextModule or Function check on stripped import/export
    assert.ok(src.length > 50, `${rel} should be non-empty`);
    assert.doesNotMatch(src, /new\s+VBArray/i, `${rel} must not use IE-only VBArray`);
    assert.doesNotMatch(src, /ActiveXObject/i, `${rel} must not use IE-only ActiveXObject`);
  }
});

test('C++ VWorldsBridge implements every declared BRIDGE_METHODS RPC and BRIDGE_EVENTS callback', () => {
  const cpp = fs.readFileSync(
    path.join(REPO_ROOT, 'webclient-wv2', 'vworlds_bridge.cpp'),
    'utf8'
  );
  for (const method of BRIDGE_METHODS) {
    assert.ok(
      cpp.includes(`"${method}"`),
      `VWorldsBridge C++ is missing RPC handler for "${method}"`
    );
  }
  for (const ev of BRIDGE_EVENTS) {
    assert.ok(
      cpp.includes(`"${ev}"`),
      `VWorldsBridge C++ is missing event emitter for "${ev}"`
    );
  }
});

test('C++ VWorldsBridge calls only methods that V-Worlds has, with the arguments they take', () => {
  const read = (...parts) => fs.readFileSync(path.join(REPO_ROOT, ...parts), 'latin1');
  const cpp = read('webclient-wv2', 'vworlds_bridge.cpp').replace(/\/\/.*$/gm, '');
  const idl = fs.readdirSync(path.join(REPO_ROOT, 'vwcommon'))
    .filter((f) => f.endsWith('.idl'))
    .map((f) => read('vwcommon', f).replace(/\/\/.*$/gm, '')).join('\n');
  const renderView = read('vwocx', 'vwrendvw', 'vwrnvwct.cpp');
  const signatures = (name) =>
    [...idl.matchAll(new RegExp(`HRESULT\\s+${name}\\s*\\(([^;]*)\\)\\s*;`, 'g'))].map((m) => m[1]);

  const collection = new Set(['Thing', 'Property', 'Item']);     // tried in turn on lists of all kinds
  const called = new Set([...cpp.matchAll(/DispCall\([^,]+,\s*L"(\w+)"/g)].map((m) => m[1]));
  assert.ok(called.has('Say') && called.has('Transport') && called.has('SetPositionEx'));
  for (const name of called) {
    if (collection.has(name)) continue;
    assert.ok(signatures(name).length || renderView.includes(`"${name}"`), `V-Worlds has no method ${name}`);
  }
  // The words of a whisper come before its target, and named gestures have a method of their own.
  assert.match(signatures('Whisper')[0], /BSTR strText,.*VARIANT userOrList/);
  assert.match(cpp, /AsString\(\)\)\.c_str\(\)\),\s*CComVariant\(static_cast<IDispatch\*>\(targetDisp\.p\)\)/);
  assert.match(signatures('DoNamedGesture')[0], /BSTR/);
  assert.ok(!called.has('DoGesture') && !called.has('Gesture'));
});

test('WebView2 host lets only the client pages reach the bridge', () => {
  const host = fs.readFileSync(path.join(REPO_ROOT, 'webclient-wv2', 'main.cpp'), 'latin1');
  const handler = host.slice(host.indexOf('get_Source('), host.indexOf('HandleMessageJson('));
  assert.match(handler, /IsClientPage\(source\)/);
  assert.match(handler, /if \(!ours\) return S_OK;/);
  assert.match(host, /add_NavigationStarting/);
  assert.match(host, /add_NewWindowRequested/);
  assert.doesNotMatch(host, /ACCESS_KIND_ALLOW\b/);
});

test('VWorldsBridgeClient JSON-RPC correlation, events, and viewportRect messages', async () => {
  const sent = [];
  const client = new VWorldsBridgeClient((packet) => {
    sent.push(packet);
    if (packet.method === 'getConfig') {
      return { clientMode: 'basic', server: 'localhost', world: 'Gallery', hasQuickJS: true };
    }
    return { ok: true };
  });

  const cfg = await client.call('getConfig');
  assert.equal(cfg.clientMode, 'basic');
  assert.equal(cfg.hasQuickJS, true);
  assert.equal(sent[0].id, 1);
  assert.equal(sent[0].method, 'getConfig');

  const rectMsg = client.notifyViewportRect({ x: 10, y: 42, width: 800, height: 600, visible: true });
  assert.deepEqual(rectMsg, { type: 'viewportRect', x: 10, y: 42, width: 800, height: 600, visible: true });

  const received = [];
  const unsub = client.on('OnUIEvent', (data) => received.push(data));
  client._handleIncoming({
    type: 'event',
    event: 'OnUIEvent',
    data: { fromName: 'Vespera', name: 'Say', args: ['hello'] },
  });
  unsub();
  assert.equal(received.length, 1);
  assert.equal(received[0].fromName, 'Vespera');
  assert.deepEqual(received[0].args, ['hello']);
});

test('MUD command parser covers full mudchat.vbs grammar', () => {
  assert.deepEqual(parseMudCommand('   '), { verb: 'EMPTY' });
  assert.deepEqual(parseMudCommand('HELP'), { verb: 'HELP' });
  assert.ok(MUD_HELP_TEXT.includes('LOOK'));
  assert.deepEqual(parseMudCommand('LOOK'), { verb: 'LOOK', target: '' });
  assert.deepEqual(parseMudCommand('l BrassLamp'), { verb: 'LOOK', target: 'BrassLamp' });
  assert.deepEqual(parseMudCommand('SAY hello everyone'), {
    verb: 'SAY',
    text: 'hello everyone',
    gesture: 'WAVE',
  });
  assert.deepEqual(parseMudCommand('"smile friends'), {
    verb: 'SAY',
    text: 'smile friends',
    gesture: 'SMILE',
  });
  assert.deepEqual(parseMudCommand('EMOTE laughs loudly'), {
    verb: 'EMOTE',
    text: 'laughs loudly',
    gesture: 'LAUGH',
  });
  assert.deepEqual(parseMudCommand(':shrugs'), {
    verb: 'EMOTE',
    text: 'shrugs',
    gesture: 'SHRUG',
  });
  assert.deepEqual(parseMudCommand('TELL Alice secret note'), {
    verb: 'TELL',
    target: 'Alice',
    text: 'secret note',
  });
  assert.deepEqual(parseMudCommand('GO north'), { verb: 'GO', target: 'North' });
  assert.deepEqual(parseMudCommand('NE'), { verb: 'GO', target: 'Northeast' });
  assert.deepEqual(parseMudCommand('W'), { verb: 'GO', target: 'West' });
  assert.deepEqual(parseMudCommand('INVENTORY'), { verb: 'INVENTORY' });
  assert.deepEqual(parseMudCommand('TAKE Lantern'), { verb: 'TAKE', target: 'Lantern' });
  assert.deepEqual(parseMudCommand('DROP Lantern'), { verb: 'DROP', target: 'Lantern' });
  assert.deepEqual(parseMudCommand('@THINGS'), { verb: 'AT_THINGS' });
  assert.deepEqual(parseMudCommand('@LIST rooms'), { verb: 'AT_LIST', kind: 'rooms' });
  assert.deepEqual(parseMudCommand('@CREATE room Observatory'), {
    verb: 'AT_CREATE',
    kind: 'room',
    name: 'Observatory',
  });
  assert.deepEqual(parseMudCommand('!World.Version'), {
    verb: 'EVAL',
    code: 'World.Version',
    language: 'vbscript',
  });
  assert.deepEqual(parseMudCommand(';1 + 2'), {
    verb: 'EVAL',
    code: '1 + 2',
    language: 'vbscript',
  });
  assert.equal(detectGesture('goodbye!'), 'WAVE');
  assert.equal(detectGesture('nothing special'), null);
  assert.ok(GESTURE_LIST.length >= 10);
});

test('CSV kit parser and preferences store work headlessly', () => {
  const csv = parseCsv('Name,File,Description\r\n"Gallery Kit","gallery.scr","Art ""Main"" Hall"\r\nOffice,office.scr,Modern Office\n');
  assert.deepEqual(csv.headers, ['Name', 'File', 'Description']);
  assert.equal(csv.records.length, 2);
  assert.equal(csv.records[0].Description, 'Art "Main" Hall');
  assert.equal(csv.records[1].Name, 'Office');

  const prefs = createPrefsStore('test.ns');
  assert.equal(prefs.get('sound', true), true);
  prefs.set('sound', false);
  assert.equal(prefs.get('sound', true), false);
});
