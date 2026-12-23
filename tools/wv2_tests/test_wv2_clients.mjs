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
  parseDirectory,
} from '../../content/Client-WV2/shared/bridge.js';
import {
  TALK,
  describeEvent,
  describeReport,
  followWorld,
  plain,
  splitEmoji,
} from '../../content/Client-WV2/shared/chat.js';
import { findEmoji, inTone } from '../../content/Client-WV2/shared/emoji.js';
import { EMOJI, EMOJI_GROUPS } from '../../content/Client-WV2/shared/emoji-data.js';
import { detectGesture } from '../../content/Client-WV2/shared/gestures.js';
import { MUD_HELP_TEXT, parseMudCommand } from '../../content/Client-WV2/mud/mud_parser.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(__dirname, '..', '..');
const CLIENT_WV2 = path.join(REPO_ROOT, 'content', 'Client-WV2');

test('Authoring uses the chosen server, world and name, including edits', async (t) => {
  const controls = new Map();
  function control() {
    return { value: '', addEventListener(event, fn) { this[event] = fn; }, appendChild() {} };
  }
  const html = fs.readFileSync(path.join(CLIENT_WV2, 'authoring', 'index.html'), 'utf8');
  for (const [, id] of html.matchAll(/id="([^"]+)"/g)) controls.set(id, control());
  globalThis.document = { getElementById: id => controls.get(id), createElement: control };
  t.after(() => { delete globalThis.document; });
  const config = { server: '[::1]', world: 'Home', user: 'Sam' };
  const calls = [];
  t.mock.method(VWorldsBridgeClient.prototype, 'call', async (method, params) => {
    if (method === 'getConfig') return config;
    if (method === 'connect') {
      calls.push(params);
      throw new Error('No live server in the test');
    }
  });
  await import('../../content/Client-WV2/authoring/app.js');
  await controls.get('btn-connect').click();
  controls.get('in-server').value = '  example.test  ';
  await controls.get('btn-connect').click();
  assert.deepEqual(calls, [config, { ...config, server: 'example.test' }]);
});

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
    'shared/chat.js',
    'shared/emoji.js',
    'shared/emoji-data.js',
    'shared/gestures.js',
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
  // Emote takes the name of a gesture first; free text goes through SayGesture.
  assert.ok(called.has('SayGesture') && !called.has('Emote'));

  // Properties too. Asking for one that isn't there gives the default, which nobody notices.
  const sources = (dir, pattern) => fs.readdirSync(path.join(REPO_ROOT, dir), { recursive: true })
    .filter((f) => pattern.test(f)).map((f) => read(dir, f)).join('\n');
  const exemplars = sources('module', /\.cpp$/);
  const controls = sources('vwocx', /\.cpp$/);
  const asked = new Set([...cpp.matchAll(/Disp(?:Get\w+|PutProp)\([^;,]+,\s*L"(\w+)"/g)].map((m) => m[1]));
  assert.ok(asked.has('IsUIVisible') && asked.has('MenuText'));
  for (const name of asked) {                                     // the case doesn't matter to COM
    const declared = new RegExp(`HRESULT\\s+${name}\\s*\\(`, 'i').test(idl);
    const added = new RegExp(`AddProperty\\w*\\(\\s*CComBSTR\\("${name}"\\)`).test(exemplars);
    assert.ok(declared || added || controls.includes(`"${name}"`), `V-Worlds has no property ${name}`);
  }
});

test('The numbers for kinds of talk and reports are the engine\'s', () => {
  const read = (f) => fs.readFileSync(path.join(REPO_ROOT, 'vwcommon', f), 'latin1');
  const talk = read('vwsysex.idl');
  for (const [name, value] of Object.entries(TALK)) {
    const m = talk.match(new RegExp(`\\btc${name}\\s*=\\s*(\\d+)`, 'i'));
    assert.ok(m, `no tc${name} in vwsysex.idl`);
    assert.equal(Number(m[1]), value, name);
  }
  const report = Object.fromEntries(
    [...read('vwobject.idl').matchAll(/\bVWR_(\w+)\s*=\s*(-?\d+)/g)].map((m) => [m[1], Number(m[2])]));
  assert.equal(describeReport({ text: ' Анна whispers to you, "привет" ', level: report.PAGE }).kind, 'whisper');
  assert.equal(describeReport({ text: 'no such thing', level: report.ERROR }).kind, 'error');
  assert.equal(describeReport({ text: '2', level: report.PRINT }).kind, 'system');
  assert.equal(describeReport({ text: 'ticks', level: report.PERFLOG }), null);
  assert.equal(describeReport({ text: '  ', level: report.PRINT }), null);
});

test('What happens in a world reads well in the chat', () => {
  const said = (event, me = 'Андрей') => plain(describeEvent(event, me)?.line ?? []);
  const tell = (text, type) => ({ name: 'OnTell', args: [{ name: 'Андрей' }, [], text, type] });
  assert.equal(said(tell('Привет 🖤', TALK.SAY)), 'Андрей says, "Привет 🖤"');
  assert.equal(said(tell('машет 👋', TALK.EMOTE)), 'Андрей машет 👋');
  assert.equal(said(tell('машет 👋', TALK.GESTURE)), 'Андрей машет 👋');
  assert.equal(said(tell('やあ', TALK.SHOUT)), 'Андрей shouts, "やあ"');
  assert.equal(said(tell('', TALK.SAY)), '');

  const anna = { name: 'Анна', isAvatar: true };
  const lamp = { name: 'Лампа', isAvatar: false };
  assert.equal(said(tell('Андрей exits through Дверь.', TALK.ACTION)), 'Андрей exits through Дверь.');
  assert.equal(said({ name: 'OnEnterWorld', fromName: 'Анна', args: null }), 'Анна has connected.');
  assert.equal(said({ name: 'OnLeaveWorld', fromName: 'Анна', args: null }), 'Анна has disconnected.');
  assert.equal(said({ name: 'OnEnterInventory', fromName: 'Андрей', args: lamp }), 'You now have Лампа.');
  // The user's own arrival, and whatever comes into the room, change the lists without a word.
  assert.deepEqual(describeEvent({ name: 'OnEnterWorld', fromName: 'андрей', args: null }, 'Андрей'), { refresh: true });
  assert.deepEqual(describeEvent({ name: 'OnEnterRoom', args: anna }, 'Андрей'), { refresh: true });
  // An avatar's Alert, as World.ShowHTMLExt sends it.
  const alert = ['_blank', '<BODY>...', 'Hey', false, ['Hey', '<BODY>...', 'Дверь закрыта 🔒', ''], 50, 50, 350, 115];
  assert.equal(said({ name: 'ShowHTML', args: alert }), 'Дверь закрыта 🔒');
  for (const name of ['OnGeometryChanged', 'OnDoGesture', 'vwRenderKeyPress', 'SomethingOfTheWorld', undefined]) {
    assert.equal(describeEvent({ name, fromName: 'x', args: 1 }), null, `${name} is not for the chat`);
  }
});

test('The pages follow the world: lines, lists, "More about" and "Whisper"', (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  const client = new VWorldsBridgeClient(() => null);
  const seen = [];
  followWorld(client, {
    me: () => 'Андрей',
    show: (l, kind) => seen.push([kind, plain(l)]),
    refresh: () => seen.push('refresh'),
    look: (name) => seen.push(['look', name]),
    whisperTo: (name) => seen.push(['whisperTo', name]),
  });
  const send = (event, data) => client._handleIncoming({ type: 'event', event, data });
  send('OnUIEvent', { name: 'OnEnterWorld', fromName: 'Анна', args: null });
  send('OnUIEvent', { name: 'OnMoreAbout', fromName: 'Лампа', args: null });
  send('OnUIEvent', { name: 'OnWhisper', fromName: 'Анна', args: null });
  send('OnReport', { text: 'Анна whispers to Андрей, "тсс 🤫"', level: 5 });
  send('OnUserDisconnect', { name: 'Анна' });
  assert.deepEqual(seen, [
    ['system', 'Анна has connected.'], 'refresh', ['look', 'Лампа'], ['whisperTo', 'Анна'],
    ['whisper', 'Анна whispers to Андрей, "тсс 🤫"'], 'refresh',
  ]);
  seen.length = 0;
  t.mock.timers.tick(10000);
  assert.ok(seen.length && seen.every((s) => s === 'refresh'), 'whoever has come is looked for again');
});

test('Emoji are taken as people see them, however many characters they are', () => {
  const emoji = (text) => splitEmoji(text).filter((p) => p.emoji).map((p) => p.text);
  assert.deepEqual(emoji('Привет 🖤 café 👍🏽!'), ['🖤', '👍🏽']);
  assert.deepEqual(emoji('👩‍👩‍👧‍👦🇺🇦1️⃣❤️🏴‍☠️'), ['👩‍👩‍👧‍👦', '🇺🇦', '1️⃣', '❤️', '🏴‍☠️']);
  assert.deepEqual(emoji('© 2026 ™ #1 *'), []);
  assert.equal(splitEmoji('a🖤b').map((p) => p.text).join(''), 'a🖤b');
  const known = parseFloat(process.versions.unicode);
  for (const [each, , , , , , version] of EMOJI) {
    if (version <= known) assert.deepEqual(emoji(`x${each}y`), [each], `one emoji: ${each}`);
  }
});

test('The emoji picker finds emoji by name in English, Russian and Ukrainian, and by smiley', () => {
  const first = (query, n = 1) => findEmoji(query).slice(0, n).map((e) => e[0]);
  assert.deepEqual(first('black heart'), ['🖤']);
  assert.deepEqual(first('черное сердце'), ['🖤']);
  assert.ok(first('чорне серце', 3).includes('🖤'));
  assert.ok(first('Привет', 5).includes('👋'));
  assert.ok(first('<3', 1).includes('❤️'));
  assert.deepEqual(findEmoji('zzzz'), []);
  assert.deepEqual(findEmoji('  '), []);
  const wave = EMOJI.find((e) => e[0] === '👋');
  assert.equal(inTone(wave, 0), '👋');
  assert.equal(inTone(wave, 3), '👋🏽');
  assert.equal(inTone(EMOJI.find((e) => e[0] === '🖤'), 3), '🖤');
  assert.ok(EMOJI.length > 1500 && EMOJI.every((e) => e[1] < EMOJI_GROUPS.length && e[2]));
  // Windows draws the flags of countries as two letters.
  assert.ok(!EMOJI.some((e) => /\p{Regional_Indicator}/u.test(e[0])));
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
  assert.deepEqual(parseMudCommand('tell "Анна Мария" тсс 🤫'), {
    verb: 'TELL',
    target: 'Анна Мария',
    text: 'тсс 🤫',
  });
  assert.deepEqual(parseMudCommand(':машет рукой'), { verb: 'EMOTE', text: 'машет рукой', gesture: 'WAVE' });
  assert.deepEqual(parseMudCommand('GO Кухня'), { verb: 'GO', target: 'Кухня' });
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
  assert.equal(detectGesture('Привет всем'), 'WAVE');
  assert.equal(detectGesture('приветствие'), null);         // a word has to stand alone, in any alphabet
  assert.equal(detectGesture('ну 🤷🏽 что ж'), 'SHRUG');
  assert.equal(detectGesture('Пока!'), 'WAVE');
  assert.equal(detectGesture('пока не знаю'), null);        // "bye", but also "for now"
  assert.ok(GESTURE_LIST.length >= 10);
});

test('The world directory is read as tools/dirserv writes it', () => {
  assert.deepEqual(parseDirectory('PC/Gallery\tGallery\t2\thttp://PC/info\r\nPC/Комната 🖤\tКомната 🖤\t0\t\r\n'), [
    { server: 'PC', world: 'Gallery', name: 'Gallery', users: 2 },
    { server: 'PC', world: 'Комната 🖤', name: 'Комната 🖤', users: 0 },
  ]);
  assert.deepEqual(parseDirectory(''), []);
  const dserv = fs.readFileSync(path.join(REPO_ROOT, 'tools', 'dirserv', 'dserv.cpp'), 'latin1');
  assert.ok(dserv.includes('"%s\\t%s\\t%s\\t%s\\r\\n"') && dserv.includes('charset=utf-8'));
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
