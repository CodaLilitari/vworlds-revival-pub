import {
  GESTURE_LIST,
  VWorldsBridgeClient,
  bindViewportObserver,
  createPrefsStore,
} from '../shared/bridge.js';

const bridge = new VWorldsBridgeClient();
const prefs = createPrefsStore('vworlds.wv2.basic');

const els = {
  status: document.getElementById('status-pill'),
  viewportSlot: document.getElementById('viewport-slot'),
  viewportPlaceholder: document.getElementById('viewport-placeholder'),
  chatLog: document.getElementById('chat-log'),
  chatForm: document.getElementById('chat-form'),
  chatInput: document.getElementById('chat-input'),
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
let openDialogCount = 0;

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

function appendChat(text, cls = '') {
  const p = document.createElement('p');
  p.className = `log-line ${cls}`.trim();
  p.textContent = text;
  els.chatLog.appendChild(p);
  els.chatLog.scrollTop = els.chatLog.scrollHeight;
}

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
        ? [...(snapshot?.things || []), ...(snapshot?.portals || [])]
        : snapshot?.inventory || [];

  for (const item of items) {
    const li = document.createElement('li');
    li.textContent = item.name || `#${item.id}`;
    li.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      showContextMenu(e.clientX, e.clientY, item.name);
    });
    li.addEventListener('dblclick', () => {
      if (item.isPortal) {
        bridge.call('usePortal', { name: item.name }).then(renderSnapshot).catch((err) => {
          appendChat(`Portal error: ${err.message}`, 'error');
        });
      }
    });
    els.sidebarList.appendChild(li);
  }

  // Update whisper selector
  const prev = els.whisperTarget.value;
  els.whisperTarget.innerHTML = '<option value="">Room (Say)</option>';
  for (const person of snapshot?.people || []) {
    if (person.name === snapshot?.user?.name) continue;
    const opt = document.createElement('option');
    opt.value = person.name;
    opt.textContent = `Whisper: ${person.name}`;
    if (person.name === prev) opt.selected = true;
    els.whisperTarget.appendChild(opt);
  }
}

function renderSnapshot(snap) {
  snapshot = snap;
  if (!snap || !snap.connected) {
    els.status.textContent = 'Disconnected';
    els.status.classList.remove('online');
    els.btnDisconnect.disabled = true;
    drawSelfPreview('Offline');
    renderSidebar();
    return;
  }
  els.status.textContent = `${snap.user?.name || 'User'} @ ${snap.worldName || 'World'} (${snap.room?.name || 'Room'})`;
  els.status.classList.add('online');
  els.btnDisconnect.disabled = false;
  drawSelfPreview(snap.user?.name || 'Explorer');
  renderSidebar();
}

async function showContextMenu(x, y, targetName) {
  els.ctxMenu.innerHTML = '';
  let items = [];
  try {
    items = await bridge.call('getThingMenu', { target: targetName });
  } catch {
    items = [];
  }
  if (!items || items.length === 0) {
    items = [
      { name: 'Examine', method: '__examine__', enabled: true },
      { name: 'Whisper', method: '__whisper__', enabled: true },
    ];
  }
  for (const it of items) {
    const btn = document.createElement('button');
    btn.textContent = it.name;
    btn.disabled = it.enabled === false;
    btn.addEventListener('click', async () => {
      hideContextMenu();
      if (it.method === '__examine__') {
        const info = await bridge.call('inspectThing', { target: targetName }).catch(() => null);
        if (info) appendChat(`${info.name}: ${info.description || '(no description)'}`, 'system');
      } else if (it.method === '__whisper__') {
        els.whisperTarget.value = targetName;
        els.chatInput.focus();
      } else {
        await bridge.call('invokeThingMenuItem', { target: targetName, item: it.method || it.name })
          .catch((err) => appendChat(`Action failed: ${err.message}`, 'error'));
      }
    });
    els.ctxMenu.appendChild(btn);
  }
  els.ctxMenu.style.left = `${Math.min(x, window.innerWidth - 180)}px`;
  els.ctxMenu.style.top = `${Math.min(y, window.innerHeight - 160)}px`;
  els.ctxMenu.hidden = false;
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
      appendChat(`Gesture failed: ${err.message}`, 'error');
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
      await bridge.call('whisper', { target, text });
      appendChat(`(to ${target}) ${text}`, 'whisper');
    } else if (isEmote) {
      await bridge.call('emote', { text });
    } else {
      await bridge.call('say', { text });
    }
  } catch (err) {
    appendChat(`Send failed: ${err.message}`, 'error');
  }
}

els.chatForm.addEventListener('submit', (e) => {
  e.preventDefault();
  sendChat(false);
});
els.btnEmote.addEventListener('click', () => sendChat(true));
els.chatInput.addEventListener('keydown', (e) => {
  if (e.key === 'Enter' && e.shiftKey) {
    e.preventDefault();
    sendChat(true);
  }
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
    const snap = await bridge.call('connect', {
      server: els.inServer.value.trim() || 'localhost',
      world: els.inWorld.value.trim(),
      user: els.inUser.value.trim() || 'Explorer',
      password: els.inPass.value,
    });
    renderSnapshot(snap);
    appendChat(`Connected to ${snap.worldName} as ${snap.user?.name}.`, 'system');
  } catch (err) {
    appendChat(`Log on failed: ${err.message}`, 'error');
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
    const text = await resp.text();
    let entries = [];
    try {
      const parsed = JSON.parse(text);
      entries = Array.isArray(parsed) ? parsed : parsed.worlds || [];
    } catch {
      entries = text.split(/\r?\n/).filter(Boolean).map((line) => ({ name: line.trim(), server: 'localhost' }));
    }
    els.dirStatus.textContent = `${entries.length} world(s) listed.`;
    for (const w of entries) {
      const li = document.createElement('li');
      li.textContent = `${w.name} (${w.server || 'localhost'})`;
      li.addEventListener('click', () => {
        els.inServer.value = w.server || 'localhost';
        els.inWorld.value = w.name;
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
  appendChat(res?.applied ? `Camera: ${CAMERA_VIEWS[next]}.` : 'There is no camera to move yet.', 'system');
});

els.btnDisconnect.addEventListener('click', async () => {
  await bridge.call('disconnect').catch(() => {});
  renderSnapshot({ connected: false });
});

// Incoming events
bridge.on('OnUIEvent', (ev) => {
  const who = ev?.fromName || 'World';
  const name = ev?.name || '';
  if (name === 'OnTell' && Array.isArray(ev?.args) && ev.args.length >= 3) {
    const speaker = ev.args[0]?.name || who;
    const text = String(ev.args[2] ?? '');
    const talkType = Number(ev.args[3] ?? 0);
    if (!text) return;
    if (talkType === 1) appendChat(`${speaker} ${text}`, 'emote');
    else if (talkType === 3) appendChat(`${speaker} whispers, "${text}"`, 'whisper');
    else if (talkType === 6) appendChat(`${speaker} shouts, "${text}"`);
    else appendChat(`${speaker} says, "${text}"`);
    return;
  }
  const fmtArg = (a) =>
    a && typeof a === 'object' ? (a.name || a.text || JSON.stringify(a)) : String(a ?? '');
  const arg = Array.isArray(ev?.args) ? ev.args.map(fmtArg).join(' ') : fmtArg(ev?.args);
  if (name === 'Say' || name === 'Tell') appendChat(`${who}: ${arg}`);
  else if (name === 'Emote') appendChat(`${who} ${arg}`, 'emote');
  else if (name === 'Whisper') appendChat(`${who} whispers: ${arg}`, 'whisper');
});
bridge.on('OnUserConnect', () => bridge.call('getRoomSnapshot').then(renderSnapshot).catch(() => {}));
bridge.on('OnUserDisconnect', () => bridge.call('getRoomSnapshot').then(renderSnapshot).catch(() => {}));
bridge.on('OnReport', (d) => appendChat(`[Report] ${d?.text || ''}`, 'system'));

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
    const snap = await bridge.call('connect', {
      server: cfg.server,
      world: cfg.world,
      user: cfg.user,
    }).catch((err) => {
      appendChat(`Auto-connect failed: ${err.message}`, 'error');
      return null;
    });
    if (snap) renderSnapshot(snap);
  }
}).catch(() => {
  appendChat('Basic 3D client loaded in preview mode (no WebView2 host attached).', 'system');
});
