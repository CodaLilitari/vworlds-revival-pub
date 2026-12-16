import { VWorldsBridgeClient } from '../shared/bridge.js';
import { MUD_HELP_TEXT, parseMudCommand } from './mud_parser.js';

const bridge = new VWorldsBridgeClient();
const els = {
  transcript: document.getElementById('transcript'),
  status: document.getElementById('status-pill'),
  roomTitle: document.getElementById('room-title'),
  roomList: document.getElementById('room-list'),
  invList: document.getElementById('inventory-list'),
  cmdForm: document.getElementById('cmd-form'),
  cmdInput: document.getElementById('cmd-input'),
  btnLogon: document.getElementById('btn-logon'),
  btnNewAvatar: document.getElementById('btn-new-avatar'),
  btnLook: document.getElementById('btn-look'),
  btnDisconnect: document.getElementById('btn-disconnect'),
  btnRefreshRoom: document.getElementById('btn-refresh-room'),
  dlgLogon: document.getElementById('dlg-logon'),
  formLogon: document.getElementById('form-logon'),
  btnCancelLogon: document.getElementById('btn-cancel-logon'),
  inServer: document.getElementById('in-server'),
  inWorld: document.getElementById('in-world'),
  inAvatar: document.getElementById('in-avatar'),
  inPassword: document.getElementById('in-password'),
  dlgNewAvatar: document.getElementById('dlg-new-avatar'),
  formNewAvatar: document.getElementById('form-new-avatar'),
  btnCancelAvatar: document.getElementById('btn-cancel-avatar'),
  avName: document.getElementById('av-name'),
  avSprite: document.getElementById('av-sprite'),
  avDesc: document.getElementById('av-desc'),
};

const history = [];
let historyIdx = -1;
let lastSnapshot = null;

function appendLine(text, kind = '') {
  const p = document.createElement('p');
  p.className = `log-line ${kind}`.trim();
  p.textContent = text;
  els.transcript.appendChild(p);
  els.transcript.scrollTop = els.transcript.scrollHeight;
}

function renderSnapshot(snap) {
  lastSnapshot = snap;
  if (!snap || !snap.connected) {
    els.status.textContent = 'Disconnected';
    els.status.classList.remove('online');
    els.btnDisconnect.disabled = true;
    els.roomTitle.textContent = 'Room';
    els.roomList.innerHTML = '';
    els.invList.innerHTML = '';
    return;
  }

  els.status.textContent = `${snap.user?.name || 'User'} @ ${snap.worldName || 'World'}`;
  els.status.classList.add('online');
  els.btnDisconnect.disabled = false;
  els.roomTitle.textContent = snap.room?.name || 'Room';

  els.roomList.innerHTML = '';
  const sections = [
    ...(snap.people || []).map((x) => ({ ...x, badge: 'avatar' })),
    ...(snap.portals || []).map((x) => ({ ...x, badge: 'portal' })),
    ...(snap.things || []).map((x) => ({ ...x, badge: 'thing' })),
  ];
  for (const item of sections) {
    const li = document.createElement('li');
    li.textContent = item.name || `#${item.id}`;
    const tag = document.createElement('span');
    tag.style.color = 'var(--muted)';
    tag.style.fontSize = '11px';
    tag.textContent = item.badge;
    li.appendChild(tag);
    li.addEventListener('click', () => executeInput(`LOOK ${item.name}`));
    els.roomList.appendChild(li);
  }

  els.invList.innerHTML = '';
  for (const item of snap.inventory || []) {
    const li = document.createElement('li');
    li.textContent = item.name || `#${item.id}`;
    li.addEventListener('click', () => executeInput(`LOOK ${item.name}`));
    els.invList.appendChild(li);
  }
}

function describeRoom(snap) {
  if (!snap || !snap.connected) {
    appendLine('You are not connected to a world. Click "Log On" to connect.', 'system');
    return;
  }
  appendLine(`[${snap.room?.name || 'Unknown Room'}]`, 'system');
  if (snap.room?.description) appendLine(snap.room.description);
  const people = (snap.people || []).map((p) => p.name);
  const portals = (snap.portals || []).map((p) => p.name);
  const things = (snap.things || []).map((t) => t.name);
  if (people.length) appendLine(`People here: ${people.join(', ')}`);
  if (things.length) appendLine(`Objects here: ${things.join(', ')}`);
  if (portals.length) appendLine(`Exits/Portals: ${portals.join(', ')}`);
}

async function refreshAvatars(selectedName = '') {
  try {
    const list = await bridge.call('listAvatars');
    els.inAvatar.innerHTML = '';
    for (const av of list || []) {
      const opt = document.createElement('option');
      opt.value = av.name;
      opt.textContent = av.name;
      if (av.name === selectedName) opt.selected = true;
      els.inAvatar.appendChild(opt);
    }
  } catch {
    els.inAvatar.innerHTML = '<option value="Explorer">Explorer</option>';
  }
}

async function executeInput(raw) {
  const cmd = parseMudCommand(raw);
  if (cmd.verb === 'EMPTY') return;
  appendLine(`> ${raw}`, 'echo');

  try {
    switch (cmd.verb) {
      case 'HELP':
        appendLine(MUD_HELP_TEXT, 'system');
        break;
      case 'LOOK': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        if (!cmd.target) {
          describeRoom(snap);
        } else {
          const info = await bridge.call('inspectThing', { target: cmd.target });
          if (!info || !info.name) {
            appendLine(`There is no ${cmd.target} to examine.`, 'error');
          } else {
            appendLine(`${info.name}: ${info.description || '(no description)'}`, 'system');
          }
        }
        break;
      }
      case 'SAY':
        await bridge.call('say', { text: cmd.text });
        if (cmd.gesture) {
          bridge.call('doGesture', { gesture: cmd.gesture }).catch(() => {});
        }
        break;
      case 'EMOTE':
        await bridge.call('emote', { text: cmd.text });
        break;
      case 'TELL':
        if (!cmd.target || !cmd.text) {
          appendLine('Usage: TELL <avatar> <message>', 'error');
        } else {
          await bridge.call('whisper', { target: cmd.target, text: cmd.text });
          appendLine(`(whisper to ${cmd.target}) ${cmd.text}`, 'whisper');
        }
        break;
      case 'GO': {
        const snap = await bridge.call('usePortal', { name: cmd.target });
        renderSnapshot(snap);
        describeRoom(snap);
        break;
      }
      case 'INVENTORY': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        const items = (snap.inventory || []).map((x) => x.name);
        appendLine(
          items.length ? `You are carrying: ${items.join(', ')}` : 'You are carrying nothing.',
          'system'
        );
        break;
      }
      case 'TAKE': {
        const snap = await bridge.call('takeThing', { name: cmd.target });
        renderSnapshot(snap);
        appendLine(`You take ${cmd.target}.`, 'system');
        break;
      }
      case 'DROP': {
        const snap = await bridge.call('dropThing', { name: cmd.target });
        renderSnapshot(snap);
        appendLine(`You drop ${cmd.target}.`, 'system');
        break;
      }
      case 'AT_THINGS': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        const all = [
          ...(snap.people || []).map((x) => `${x.name} [Avatar #${x.id}]`),
          ...(snap.things || []).map((x) => `${x.name} [Thing #${x.id}]`),
          ...(snap.portals || []).map((x) => `${x.name} [Portal #${x.id}]`),
        ];
        appendLine(`Room things (${all.length}): ${all.join(', ') || '(none)'}`, 'system');
        break;
      }
      case 'EVAL': {
        const res = await bridge.call('evalScript', { code: cmd.code, language: cmd.language });
        appendLine(`=> ${JSON.stringify(res?.value)}`, 'system');
        break;
      }
      default:
        appendLine(`Huh? Unknown command '${raw}'. Type HELP for commands.`, 'error');
        break;
    }
  } catch (err) {
    appendLine(`Error: ${err.message}`, 'error');
  }
}

// Bridge event listeners
bridge.on('OnConnect', async () => {
  const snap = await bridge.call('getRoomSnapshot').catch(() => null);
  renderSnapshot(snap);
  describeRoom(snap);
});

bridge.on('OnDisconnect', () => {
  renderSnapshot({ connected: false });
  appendLine('Disconnected from world.', 'system');
});

bridge.on('OnUserConnect', (who) => {
  appendLine(`${who?.name || 'Someone'} entered the world.`, 'system');
  bridge.call('getRoomSnapshot').then(renderSnapshot).catch(() => {});
});

bridge.on('OnUserDisconnect', (who) => {
  appendLine(`${who?.name || 'Someone'} left the world.`, 'system');
  bridge.call('getRoomSnapshot').then(renderSnapshot).catch(() => {});
});

bridge.on('OnReport', (d) => appendLine(`[Report] ${d?.text || ''}`, 'system'));

bridge.on('OnUIEvent', (ev) => {
  const who = ev?.fromName || 'World';
  const name = ev?.name || '';
  if (name === 'OnTell' && Array.isArray(ev?.args) && ev.args.length >= 3) {
    const speaker = ev.args[0]?.name || who;
    const text = String(ev.args[2] ?? '');
    const talkType = Number(ev.args[3] ?? 0);
    if (!text) return;
    if (talkType === 1) appendLine(`${speaker} ${text}`, 'emote');
    else if (talkType === 3) appendLine(`${speaker} whispers, "${text}"`, 'whisper');
    else if (talkType === 6) appendLine(`${speaker} shouts, "${text}"`);
    else appendLine(`${speaker} says, "${text}"`);
    return;
  }
  const fmtArg = (a) =>
    a && typeof a === 'object' ? (a.name || a.text || JSON.stringify(a)) : String(a ?? '');
  const arg = Array.isArray(ev?.args) ? ev.args.map(fmtArg).join(' ') : fmtArg(ev?.args);
  if (name === 'Say' || name === 'Tell') {
    appendLine(`${who} says, "${arg}"`);
  } else if (name === 'Emote') {
    appendLine(`${who} ${arg}`, 'emote');
  } else if (name === 'Whisper') {
    appendLine(`${who} whispers: ${arg}`, 'whisper');
  } else if (name === 'MUDReport') {
    appendLine(arg, 'system');
  } else if (name) {
    appendLine(`[${name}] ${who}: ${arg}`, 'system');
  }
});

// UI controls
els.cmdForm.addEventListener('submit', (e) => {
  e.preventDefault();
  const val = els.cmdInput.value.trim();
  if (!val) return;
  history.unshift(val);
  historyIdx = -1;
  els.cmdInput.value = '';
  executeInput(val);
});

els.cmdInput.addEventListener('keydown', (e) => {
  if (e.key === 'ArrowUp' && history.length > 0) {
    historyIdx = Math.min(history.length - 1, historyIdx + 1);
    els.cmdInput.value = history[historyIdx];
    e.preventDefault();
  } else if (e.key === 'ArrowDown') {
    historyIdx = Math.max(-1, historyIdx - 1);
    els.cmdInput.value = historyIdx >= 0 ? history[historyIdx] : '';
    e.preventDefault();
  }
});

els.btnLogon.addEventListener('click', async () => {
  await refreshAvatars(els.inAvatar.value);
  els.dlgLogon.showModal();
});
els.btnCancelLogon.addEventListener('click', () => els.dlgLogon.close());

els.formLogon.addEventListener('submit', async (e) => {
  e.preventDefault();
  els.dlgLogon.close();
  try {
    const snap = await bridge.call('connect', {
      server: els.inServer.value.trim() || 'localhost',
      world: els.inWorld.value.trim(),
      user: els.inAvatar.value || 'Explorer',
      password: els.inPassword.value,
    });
    renderSnapshot(snap);
    describeRoom(snap);
  } catch (err) {
    appendLine(`Connection failed: ${err.message}`, 'error');
  }
});

els.btnNewAvatar.addEventListener('click', () => els.dlgNewAvatar.showModal());
els.btnCancelAvatar.addEventListener('click', () => els.dlgNewAvatar.close());
els.formNewAvatar.addEventListener('submit', async (e) => {
  e.preventDefault();
  try {
    await bridge.call('createAvatar', {
      name: els.avName.value.trim(),
      sprite: els.avSprite.value.trim() || 'default.spr',
      description: els.avDesc.value.trim(),
    });
    await refreshAvatars(els.avName.value.trim());
    appendLine(`Created avatar '${els.avName.value.trim()}'.`, 'system');
  } catch (err) {
    appendLine(`Create avatar failed: ${err.message}`, 'error');
  }
  els.dlgNewAvatar.close();
});

els.btnLook.addEventListener('click', () => executeInput('LOOK'));
els.btnRefreshRoom.addEventListener('click', () => {
  bridge.call('getRoomSnapshot').then(renderSnapshot).catch(() => {});
});
els.btnDisconnect.addEventListener('click', async () => {
  await bridge.call('disconnect').catch(() => {});
  renderSnapshot({ connected: false });
});

// Startup
appendLine('Welcome to V-Worlds WebView2 MUD Client. Type HELP for commands.', 'system');
bridge.call('getConfig').then(async (cfg) => {
  if (cfg.server) els.inServer.value = cfg.server;
  if (cfg.world) els.inWorld.value = cfg.world;
  await refreshAvatars(cfg.user || 'Explorer');
  if (cfg.world) {
    try {
      const snap = await bridge.call('connect', {
        server: cfg.server,
        world: cfg.world,
        user: cfg.user,
      });
      renderSnapshot(snap);
      describeRoom(snap);
    } catch (err) {
      appendLine(`Auto-connect failed: ${err.message}`, 'error');
    }
  }
}).catch(() => {
  appendLine('Running in standalone preview mode (no WebView2 native host attached).', 'system');
});
