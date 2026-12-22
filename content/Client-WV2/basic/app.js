import {
  GESTURE_LIST,
  VWorldsBridgeClient,
  bindViewportObserver,
  createPrefsStore,
  parseDirectory,
} from '../shared/bridge.js';
import { appendLine, followWorld, line, putText, soon } from '../shared/chat.js';
import { createEmojiPicker } from '../shared/emoji.js';
import { detectGesture } from '../shared/gestures.js';

const bridge = new VWorldsBridgeClient();
const prefs = createPrefsStore('vworlds.wv2.basic');

const els = {
  status: document.getElementById('status-pill'),
  viewportSlot: document.getElementById('viewport-slot'),
  viewportPlaceholder: document.getElementById('viewport-placeholder'),
  chatLog: document.getElementById('chat-log'),
  chatForm: document.getElementById('chat-form'),
  chatInput: document.getElementById('chat-input'),
  chatPanel: document.getElementById('chat-panel'),
  btnEmoji: document.getElementById('btn-emoji'),
  whisperTarget: document.getElementById('whisper-target'),
  btnEmote: document.getElementById('btn-emote'),
  btnLogon: document.getElementById('btn-logon'),
  btnDirectory: document.getElementById('btn-directory'),
  btnCamera: document.getElementById('btn-camera'),
  btnOptions: document.getElementById('btn-options'),
  btnDisconnect: document.getElementById('btn-disconnect'),
  sidebarList: document.getElementById('sidebar-list'),
  selfCanvas: document.getElementById('self-view'),
  selfLabel: document.getElementById('self-label'),
  gestureBar: document.getElementById('gesture-bar'),
  ctxMenu: document.getElementById('ctx-menu'),
  dlgLogon: document.getElementById('dlg-logon'),
  formLogon: document.getElementById('form-logon'),
  inServer: document.getElementById('in-server'),
  inWorld: document.getElementById('in-world'),
  inUser: document.getElementById('in-user'),
  inPass: document.getElementById('in-pass'),
  dlgOptions: document.getElementById('dlg-options'),
  formOptions: document.getElementById('form-options'),
  optSound: document.getElementById('opt-sound'),
  optGestures: document.getElementById('opt-gestures'),
  optDirUrl: document.getElementById('opt-dirurl'),
  dlgDirectory: document.getElementById('dlg-directory'),
  dirStatus: document.getElementById('dir-status'),
  dirList: document.getElementById('dir-list'),
  btnDirRefresh: document.getElementById('btn-dir-refresh'),
};

let activeTab = 'people';
// The classic client's views, in the bridge's order.
const CAMERA_VIEWS = ['through my eyes', 'over my shoulder', 'facing me'];
let cameraMode = 0;
let snapshot = null;
let myName = '';
let openDialogCount = 0;
let shownRoom = null;           // the id of the room that the chat has named last

// Option 1 docked 3D viewport ResizeObserver — hides native HWND while modal dialogs are open
const viewportObs = bindViewportObserver(
  els.viewportSlot,
  bridge,
  () => openDialogCount > 0 || !els.ctxMenu.hidden
);

function openModal(dlg) {
  openDialogCount += 1;
  viewportObs.sync();
  dlg.showModal();
}

function closeModal(dlg) {
  if (dlg.open) dlg.close();
  openDialogCount = Math.max(0, openDialogCount - 1);
  viewportObs.sync();
}

for (const dlg of [els.dlgLogon, els.dlgOptions, els.dlgDirectory]) {
  dlg.addEventListener('cancel', () => {
    openDialogCount = Math.max(0, openDialogCount - 1);
    viewportObs.sync();
  });
  for (const btn of dlg.querySelectorAll('[data-close]')) {
    btn.addEventListener('click', () => closeModal(dlg));
  }
}

const show = (parts, kind) => appendLine(els.chatLog, parts, kind);

/** What a world wants to have in lists. */
const visible = (things) => (things || []).filter((t) => t.isVisible !== false);

function drawSelfPreview(name = 'Explorer', gesture = '') {
  const ctx = els.selfCanvas.getContext('2d');
  if (!ctx) return;
  ctx.fillStyle = '#18202c';
  ctx.fillRect(0, 0, els.selfCanvas.width, els.selfCanvas.height);

  // Stylized avatar silhouette + active gesture badge
  ctx.fillStyle = '#4ea1ff';
  ctx.beginPath();
  ctx.arc(56, 30, 14, 0, Math.PI * 2);
  ctx.fill();
  ctx.beginPath();
  ctx.roundRect(36, 48, 40, 34, 8);
  ctx.fill();

  if (gesture) {
    ctx.fillStyle = '#f0b44c';
    ctx.font = 'bold 11px sans-serif';
    ctx.textAlign = 'center';
    ctx.fillText(gesture, 56, 92);
  }
  els.selfLabel.textContent = name;
}

function renderSidebar() {
  els.sidebarList.innerHTML = '';
  const items =
    activeTab === 'people'
      ? snapshot?.people || []
      : activeTab === 'things'
        ? [...visible(snapshot?.things), ...visible(snapshot?.portals)]
        : visible(snapshot?.inventory);

  for (const item of items) {
    const li = document.createElement('li');
    putText(li.appendChild(document.createElement('bdi')), item.name || `#${item.id}`);
    li.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      showContextMenu(e.clientX, e.clientY, item.name);
    });
    li.addEventListener('dblclick', () => {
      if (item.isPortal) {
        bridge.call('usePortal', { name: item.name }).then(renderSnapshot).catch((err) => {
          show(line`Portal error: ${err.message}`, 'error');
        });
      }
    });
    els.sidebarList.appendChild(li);
  }

  // The people to whisper to. The list may be open, so it is only filled again if they have changed.
  const others = (snapshot?.people || []).map((p) => p.name).filter((name) => name !== snapshot.user?.name);
  const listed = [...els.whisperTarget.options].slice(1).map((o) => o.value);
  if (others.join('\n') !== listed.join('\n')) {
    const chosen = els.whisperTarget.value;
    els.whisperTarget.length = 1;
    for (const name of others) els.whisperTarget.add(new Option(`Whisper: ${name}`, name, false, name === chosen));
  }
}

function renderSnapshot(snap) {
  snapshot = snap;
  if (!snap || !snap.connected) {
    shownRoom = null;
    els.status.textContent = 'Disconnected';
    els.status.classList.remove('online');
    els.btnDisconnect.disabled = true;
    drawSelfPreview('Offline');
    renderSidebar();
    return;
  }
  myName = snap.user?.name || myName;
  putText(els.status, `${myName || 'User'} @ ${snap.worldName || 'World'} (${snap.room?.name || 'Room'})`);
  els.status.classList.add('online');
  els.btnDisconnect.disabled = false;
  drawSelfPreview(myName || 'Explorer');
  renderSidebar();
}

// Asks what is in the room now, a moment after something has changed there, and names a room that is new.
const refresh = soon(async () => {
  const snap = await bridge.call('getRoomSnapshot').catch(() => null);
  if (!snap) return;
  renderSnapshot(snap);
  if (snap.connected && snap.room?.id && snap.room.id !== shownRoom) {
    shownRoom = snap.room.id;
    show(line`You are in ${snap.room.name}.`, 'system');
    if (snap.room.description) show(line`${snap.room.description}`);
  }
});

async function logOn(params) {
  myName = params.user;                 // what happens in the world can arrive before the answer
  renderSnapshot(await bridge.call('connect', params));
  show(line`Connected to ${snapshot.worldName} as ${myName}.`, 'system');
  refresh();
}

async function look(target) {
  const info = await bridge.call('inspectThing', { target }).catch(() => null);
  if (info?.name) show(line`${info.name}: ${info.description || '(no description)'}`, 'system');
}

function whisperTo(name) {
  els.whisperTarget.value = name;
  els.chatInput.focus();
}

/** Fills the menu with the items of a thing's own menu; those of a submenu follow their title. */
function addMenuItems(items, depth = 0) {
  for (const it of items) {
    if (it.separator) {
      els.ctxMenu.appendChild(document.createElement('hr'));
      continue;
    }
    const btn = document.createElement('button');
    putText(btn, `${it.checked ? '✓ ' : ''}${it.name}`);
    btn.style.paddingLeft = `${10 + depth * 14}px`;
    btn.disabled = it.enabled === false || Boolean(it.items);
    btn.addEventListener('click', async () => {
      hideContextMenu();
      if (it.run) it.run();
      else {
        await bridge.call('invokeThingMenuItem', { index: it.index })
          .catch((err) => show(line`Action failed: ${err.message}`, 'error'));
      }
    });
    els.ctxMenu.appendChild(btn);
    if (it.items) addMenuItems(it.items, depth + 1);
  }
}

async function showContextMenu(x, y, targetName) {
  let items = await bridge.call('getThingMenu', { target: targetName }).catch(() => null);
  if (!items?.length) {
    items = [
      { name: 'Examine', run: () => look(targetName) },
      { name: 'Whisper', run: () => whisperTo(targetName) },
    ];
  }
  els.ctxMenu.innerHTML = '';
  addMenuItems(items);
  els.ctxMenu.hidden = false;
  els.ctxMenu.style.left = `${Math.max(0, Math.min(x, window.innerWidth - els.ctxMenu.offsetWidth - 4))}px`;
  els.ctxMenu.style.top = `${Math.max(0, Math.min(y, window.innerHeight - els.ctxMenu.offsetHeight - 4))}px`;
  viewportObs.sync();
}

function hideContextMenu() {
  if (!els.ctxMenu.hidden) {
    els.ctxMenu.hidden = true;
    viewportObs.sync();
  }
}

document.addEventListener('click', (e) => {
  if (!els.ctxMenu.contains(e.target)) hideContextMenu();
});

// Tabs
for (const btn of document.querySelectorAll('.tabs button')) {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.tabs button').forEach((b) => b.classList.remove('active'));
    btn.classList.add('active');
    activeTab = btn.dataset.tab;
    renderSidebar();
  });
}

// Gesture buttons
for (const g of GESTURE_LIST) {
  const btn = document.createElement('button');
  btn.textContent = g.label;
  btn.addEventListener('click', async () => {
    drawSelfPreview(snapshot?.user?.name || 'Explorer', g.label);
    await bridge.call('doGesture', { gesture: g.id }).catch((err) => {
      show(line`Gesture failed: ${err.message}`, 'error');
    });
  });
  els.gestureBar.appendChild(btn);
}

// Chat submit
async function sendChat(isEmote) {
  const text = els.chatInput.value.trim();
  if (!text) return;
  els.chatInput.value = '';
  const target = els.whisperTarget.value;
  try {
    if (target) {
      // The world shows a whisper to both, so there is no line to add here.
      await bridge.call('whisper', { target, text });
      return;
    }
    await bridge.call(isEmote ? 'emote' : 'say', { text });
    const gesture = prefs.get('autoGestures', true) && detectGesture(text);
    if (gesture) bridge.call('doGesture', { gesture }).catch(() => {});
  } catch (err) {
    show(line`Send failed: ${err.message}`, 'error');
  }
}

els.chatForm.addEventListener('submit', (e) => {
  e.preventDefault();
  sendChat(false);
});
els.btnEmote.addEventListener('click', () => sendChat(true));
els.chatInput.addEventListener('keydown', (e) => {
  if (e.key === 'Enter' && e.shiftKey && !e.isComposing) {
    e.preventDefault();
    sendChat(true);
  }
});

createEmojiPicker({
  input: els.chatInput,
  button: els.btnEmoji,
  panel: els.chatPanel,         // not above it: the 3D view is a window of its own and would cover the picker
  prefs: createPrefsStore('vworlds.wv2'),
});

// Topbar buttons
els.btnLogon.addEventListener('click', () => openModal(els.dlgLogon));
els.formLogon.addEventListener('submit', async (e) => {
  e.preventDefault();
  closeModal(els.dlgLogon);
  prefs.set('server', els.inServer.value.trim());
  prefs.set('world', els.inWorld.value.trim());
  prefs.set('user', els.inUser.value.trim());
  try {
    await logOn({
      server: els.inServer.value.trim() || 'localhost',
      world: els.inWorld.value.trim(),
      user: els.inUser.value.trim() || 'Explorer',
      password: els.inPass.value,
    });
  } catch (err) {
    show(line`Log on failed: ${err.message}`, 'error');
  }
});

els.btnOptions.addEventListener('click', () => {
  els.optSound.checked = prefs.get('sound', true);
  els.optGestures.checked = prefs.get('autoGestures', true);
  els.optDirUrl.value = prefs.get('directoryUrl', 'http://localhost:7002/ds');
  openModal(els.dlgOptions);
});

els.formOptions.addEventListener('submit', async (e) => {
  e.preventDefault();
  prefs.set('sound', els.optSound.checked);
  prefs.set('autoGestures', els.optGestures.checked);
  prefs.set('directoryUrl', els.optDirUrl.value.trim());
  await bridge.call('setSoundEnabled', { enabled: els.optSound.checked }).catch(() => {});
  closeModal(els.dlgOptions);
});

async function loadDirectory() {
  const url = prefs.get('directoryUrl', 'http://localhost:7002/ds');
  els.dirStatus.textContent = `Loading ${url}...`;
  els.dirList.innerHTML = '';
  try {
    const resp = await fetch(url);
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    const entries = parseDirectory(await resp.text());
    els.dirStatus.textContent = `${entries.length} world(s) listed.`;
    for (const w of entries) {
      const li = document.createElement('li');
      putText(li, `${w.name} (${w.server}, ${w.users} here)`);
      li.addEventListener('click', () => {
        els.inServer.value = w.server;
        els.inWorld.value = w.world;
        closeModal(els.dlgDirectory);
        openModal(els.dlgLogon);
      });
      els.dirList.appendChild(li);
    }
  } catch (err) {
    els.dirStatus.textContent = `Directory unreachable (${err.message}).`;
  }
}

els.btnDirectory.addEventListener('click', () => {
  openModal(els.dlgDirectory);
  loadDirectory();
});
els.btnDirRefresh.addEventListener('click', loadDirectory);

els.btnCamera.addEventListener('click', async () => {
  const next = (cameraMode + 1) % CAMERA_VIEWS.length;
  const res = await bridge.call('setCamera', { mode: next }).catch(() => null);
  if (res?.applied) cameraMode = next;
  show(res?.applied ? `Camera: ${CAMERA_VIEWS[next]}.` : 'There is no camera to move yet.', 'system');
});

els.btnDisconnect.addEventListener('click', async () => {
  await bridge.call('disconnect').catch(() => {});
  renderSnapshot({ connected: false });
});

// What happens in the world
bridge.on('OnConnect', refresh);
bridge.on('OnDisconnect', () => {
  renderSnapshot({ connected: false });
  show('Disconnected from world.', 'system');
});
followWorld(bridge, { me: () => myName, show, refresh, look, whisperTo });

// Startup
drawSelfPreview(prefs.get('user', 'Explorer'));
bridge.call('getConfig').then(async (cfg) => {
  els.inServer.value = cfg.server || prefs.get('server', 'localhost');
  els.inWorld.value = cfg.world || prefs.get('world', 'Gallery');
  els.inUser.value = cfg.user || prefs.get('user', 'Explorer');
  if (cfg.has3DViewport) {
    els.viewportPlaceholder.textContent = '3D Viewport ready';
  }
  await bridge.call('setSoundEnabled', { enabled: prefs.get('sound', true) }).catch(() => {});
  if (cfg.world) {
    await logOn({ server: cfg.server, world: cfg.world, user: cfg.user })
      .catch((err) => show(line`Auto-connect failed: ${err.message}`, 'error'));
  }
}).catch(() => {
  show('Basic 3D client loaded in preview mode (no WebView2 host attached).', 'system');
});
