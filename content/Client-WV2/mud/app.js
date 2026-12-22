import { VWorldsBridgeClient, createPrefsStore } from '../shared/bridge.js';
import { appendLine, followWorld, line, putText, soon } from '../shared/chat.js';
import { createEmojiPicker } from '../shared/emoji.js';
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
  btnEmoji: document.getElementById('btn-emoji'),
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
let myName = '';
let describedRoom = null;       // the id of the room that the transcript has described last

const show = (parts, kind) => appendLine(els.transcript, parts, kind);

function renderSnapshot(snap) {
  if (!snap || !snap.connected) {
    describedRoom = null;
    els.status.textContent = 'Disconnected';
    els.status.classList.remove('online');
    els.btnDisconnect.disabled = true;
    els.roomTitle.textContent = 'Room';
    els.roomList.innerHTML = '';
    els.invList.innerHTML = '';
    return;
  }

  myName = snap.user?.name || myName;
  putText(els.status, `${myName || 'User'} @ ${snap.worldName || 'World'}`);
  els.status.classList.add('online');
  els.btnDisconnect.disabled = false;
  putText(els.roomTitle, snap.room?.name || 'Room');

  els.roomList.innerHTML = '';
  const sections = [
    ...(snap.people || []).map((x) => ({ ...x, badge: 'avatar' })),
    ...visible(snap.portals).map((x) => ({ ...x, badge: 'portal' })),
    ...visible(snap.things).map((x) => ({ ...x, badge: 'thing' })),
  ];
  for (const item of sections) {
    const li = document.createElement('li');
    putText(li.appendChild(document.createElement('bdi')), item.name || `#${item.id}`);
    const tag = document.createElement('span');
    tag.style.color = 'var(--muted)';
    tag.style.fontSize = '11px';
    tag.textContent = item.badge;
    li.appendChild(tag);
    li.addEventListener('click', () => executeInput(`LOOK ${item.name}`));
    els.roomList.appendChild(li);
  }

  els.invList.innerHTML = '';
  for (const item of visible(snap.inventory)) {
    const li = document.createElement('li');
    putText(li.appendChild(document.createElement('bdi')), item.name || `#${item.id}`);
    li.addEventListener('click', () => executeInput(`LOOK ${item.name}`));
    els.invList.appendChild(li);
  }
}

/** What a world wants to have in lists. */
function visible(things) {
  return (things || []).filter((t) => t.isVisible !== false);
}

function showList(title, items, nameOf = (x) => x.name) {
  show([`${title}: `, ...items.flatMap((x, i) => [i ? ', ' : '', { theirs: nameOf(x) }])]);
}

function describeRoom(snap) {
  if (!snap || !snap.connected) {
    show('You are not connected to a world. Click "Log On" to connect.', 'system');
    return;
  }
  describedRoom = snap.room?.id;
  show(line`[${snap.room?.name || 'Unknown Room'}]`, 'system');
  if (snap.room?.description) show(line`${snap.room.description}`);
  if (snap.people?.length) showList('People here', snap.people);
  if (visible(snap.things).length) showList('Objects here', visible(snap.things));
  if (visible(snap.portals).length) showList('Exits/Portals', visible(snap.portals));
}

// Asks what is in the room now, a moment after something has changed there, and describes a room that is new.
const refresh = soon(async () => {
  const snap = await bridge.call('getRoomSnapshot').catch(() => null);
  if (!snap) return;
  renderSnapshot(snap);
  if (snap.connected && snap.room?.id && snap.room.id !== describedRoom) describeRoom(snap);
});

async function logOn(params) {
  myName = params.user;                 // what happens in the world can arrive before the answer
  renderSnapshot(await bridge.call('connect', params));
  refresh();
}

async function look(target) {
  const info = await bridge.call('inspectThing', { target });
  if (info?.name) show(line`${info.name}: ${info.description || '(no description)'}`, 'system');
  else show(line`There is no ${target} to examine.`, 'error');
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
  show(line`> ${raw}`, 'echo');

  try {
    switch (cmd.verb) {
      case 'HELP':
        show(MUD_HELP_TEXT, 'system');
        break;
      case 'LOOK': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        if (cmd.target) await look(cmd.target);
        else describeRoom(snap);
        break;
      }
      case 'SAY':
      case 'EMOTE':
        await bridge.call(cmd.verb.toLowerCase(), { text: cmd.text });
        if (cmd.gesture) bridge.call('doGesture', { gesture: cmd.gesture }).catch(() => {});
        break;
      case 'TELL':
        // The world shows a whisper to both, so there is no line to add here.
        if (cmd.target && cmd.text) await bridge.call('whisper', { target: cmd.target, text: cmd.text });
        else show('Usage: TELL <avatar> <message>', 'error');
        break;
      case 'GO':
        renderSnapshot(await bridge.call('usePortal', { name: cmd.target }));
        refresh();
        break;
      case 'INVENTORY': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        if (visible(snap.inventory).length) showList('You are carrying', visible(snap.inventory));
        else show('You are carrying nothing.', 'system');
        break;
      }
      case 'TAKE':
        renderSnapshot(await bridge.call('takeThing', { name: cmd.target }));
        break;
      case 'DROP':
        renderSnapshot(await bridge.call('dropThing', { name: cmd.target }));
        break;
      case 'AT_THINGS': {
        const snap = await bridge.call('getRoomSnapshot');
        renderSnapshot(snap);
        const all = [
          ...(snap.people || []).map((x) => `${x.name} [Avatar #${x.id}]`),
          ...(snap.things || []).map((x) => `${x.name} [Thing #${x.id}]`),
          ...(snap.portals || []).map((x) => `${x.name} [Portal #${x.id}]`),
        ];
        showList(`Room things (${all.length})`, all.length ? all : ['(none)'], (x) => x);
        break;
      }
      case 'EVAL': {
        const res = await bridge.call('evalScript', { code: cmd.code, language: cmd.language });
        show(line`=> ${JSON.stringify(res?.value)}`, 'system');
        break;
      }
      default:
        show(line`Huh? Unknown command '${raw}'. Type HELP for commands.`, 'error');
        break;
    }
  } catch (err) {
    show(line`Error: ${err.message}`, 'error');
  }
}

// What happens in the world
bridge.on('OnConnect', refresh);

bridge.on('OnDisconnect', () => {
  renderSnapshot({ connected: false });
  show('Disconnected from world.', 'system');
});

followWorld(bridge, {
  me: () => myName,
  show,
  refresh,
  look: (name) => look(name).catch(() => {}),
  whisperTo: (name) => {
    els.cmdInput.value = `TELL ${/\s/.test(name) ? `"${name}"` : name} `;
    els.cmdInput.focus();
  },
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

createEmojiPicker({
  input: els.cmdInput,
  button: els.btnEmoji,
  panel: els.cmdForm,
  prefs: createPrefsStore('vworlds.wv2'),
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
    await logOn({
      server: els.inServer.value.trim() || 'localhost',
      world: els.inWorld.value.trim(),
      user: els.inAvatar.value || 'Explorer',
      password: els.inPassword.value,
    });
  } catch (err) {
    show(line`Connection failed: ${err.message}`, 'error');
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
    show(line`Created avatar '${els.avName.value.trim()}'.`, 'system');
  } catch (err) {
    show(line`Create avatar failed: ${err.message}`, 'error');
  }
  els.dlgNewAvatar.close();
});

els.btnLook.addEventListener('click', () => executeInput('LOOK'));
els.btnRefreshRoom.addEventListener('click', refresh);
els.btnDisconnect.addEventListener('click', async () => {
  await bridge.call('disconnect').catch(() => {});
  renderSnapshot({ connected: false });
});

// Startup
show('Welcome to V-Worlds WebView2 MUD Client. Type HELP for commands.', 'system');
bridge.call('getConfig').then(async (cfg) => {
  if (cfg.server) els.inServer.value = cfg.server;
  if (cfg.world) els.inWorld.value = cfg.world;
  await refreshAvatars(cfg.user || 'Explorer');
  if (cfg.world) {
    try {
      await logOn({ server: cfg.server, world: cfg.world, user: cfg.user });
    } catch (err) {
      show(line`Auto-connect failed: ${err.message}`, 'error');
    }
  }
}).catch(() => {
  show('Running in standalone preview mode (no WebView2 native host attached).', 'system');
});
