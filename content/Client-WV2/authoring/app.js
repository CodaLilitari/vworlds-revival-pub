import { VWorldsBridgeClient, parseCsv } from '../shared/bridge.js';

const bridge = new VWorldsBridgeClient();
const els = {
  status: document.getElementById('status-pill'),
  inServer: document.getElementById('in-server'),
  inWorld: document.getElementById('in-world'),
  inUser: document.getElementById('in-user'),
  btnConnect: document.getElementById('btn-connect'),
  btnEditMode: document.getElementById('btn-edit-mode'),
  btnRefresh: document.getElementById('btn-refresh'),
  treeList: document.getElementById('tree-list'),
  inspectorTitle: document.getElementById('inspector-title'),
  inspectorId: document.getElementById('inspector-id'),
  propTbody: document.getElementById('prop-tbody'),
  propEditForm: document.getElementById('prop-edit-form'),
  propName: document.getElementById('prop-name'),
  propVal: document.getElementById('prop-val'),
  kitUrl: document.getElementById('kit-url'),
  btnLoadKit: document.getElementById('btn-load-kit'),
  kitThead: document.getElementById('kit-thead'),
  kitTbody: document.getElementById('kit-tbody'),
  scriptLang: document.getElementById('script-lang'),
  consoleLog: document.getElementById('console-log'),
  consoleForm: document.getElementById('console-form'),
  consoleInput: document.getElementById('console-input'),
};

let editMode = false;
let selectedTarget = 'Global';

function logConsole(text, cls = '') {
  const p = document.createElement('p');
  p.className = `log-line ${cls}`.trim();
  p.textContent = text;
  els.consoleLog.appendChild(p);
  els.consoleLog.scrollTop = els.consoleLog.scrollHeight;
}

function appendTreeNode(node, depth = 0) {
  const li = document.createElement('li');
  li.style.paddingLeft = `${8 + depth * 14}px`;
  li.textContent = `${node.name || '(unnamed)'}`;
  const kind = document.createElement('span');
  kind.style.color = 'var(--muted)';
  kind.style.fontSize = '11px';
  kind.textContent = node.kind || (node.id ? `#${node.id}` : 'World');
  li.appendChild(kind);

  const key = node.id ? String(node.id) : node.name || 'Global';
  if (key === selectedTarget) li.classList.add('selected');
  li.addEventListener('click', () => {
    selectedTarget = key;
    document.querySelectorAll('#tree-list li').forEach((n) => n.classList.remove('selected'));
    li.classList.add('selected');
    inspectTarget(key);
  });
  els.treeList.appendChild(li);

  for (const child of node.children || []) {
    appendTreeNode(child, depth + 1);
  }
}

async function refreshTree() {
  try {
    const tree = await bridge.call('listWorldTree');
    els.treeList.innerHTML = '';
    if (tree && tree.name) {
      appendTreeNode(tree, 0);
    }
  } catch (err) {
    logConsole(`Tree refresh failed: ${err.message}`, 'error');
  }
}

async function inspectTarget(target) {
  try {
    const info = await bridge.call('inspectThing', { target });
    els.inspectorTitle.textContent = `Inspector: ${info?.name || target}`;
    els.inspectorId.textContent = info?.id ? `ID #${info.id}` : '';
    els.propTbody.innerHTML = '';
    for (const p of info?.properties || []) {
      const tr = document.createElement('tr');
      const tdName = document.createElement('td');
      tdName.textContent = p.name;
      const tdVal = document.createElement('td');
      tdVal.textContent = typeof p.value === 'object' ? JSON.stringify(p.value) : String(p.value ?? '');
      const tdAct = document.createElement('td');
      const btn = document.createElement('button');
      btn.textContent = 'Edit';
      btn.addEventListener('click', () => {
        els.propName.value = p.name;
        els.propVal.value = tdVal.textContent;
        els.propVal.focus();
      });
      tdAct.appendChild(btn);
      tr.append(tdName, tdVal, tdAct);
      els.propTbody.appendChild(tr);
    }
  } catch (err) {
    logConsole(`Inspect '${target}' failed: ${err.message}`, 'error');
  }
}

els.propEditForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const prop = els.propName.value.trim();
  const raw = els.propVal.value;
  if (!prop) return;
  let value = raw;
  if (raw === 'true') value = true;
  else if (raw === 'false') value = false;
  else if (raw !== '' && !Number.isNaN(Number(raw))) value = Number(raw);
  try {
    await bridge.call('setProperty', { target: selectedTarget, property: prop, value });
    logConsole(`Set ${selectedTarget}.${prop} = ${JSON.stringify(value)}`, 'system');
    inspectTarget(selectedTarget);
  } catch (err) {
    logConsole(`setProperty failed: ${err.message}`, 'error');
  }
});

els.btnConnect.addEventListener('click', async () => {
  try {
    const snap = await bridge.call('connect', {
      server: els.inServer.value.trim() || 'localhost',
      world: els.inWorld.value.trim() || 'Gallery',
      user: els.inUser.value.trim() || 'Author',
    });
    els.status.textContent = `${snap.user?.name} @ ${snap.worldName}`;
    els.status.classList.add('online');
    await refreshTree();
    await inspectTarget('Global');
  } catch (err) {
    logConsole(`Connect failed: ${err.message}`, 'error');
  }
});

els.btnEditMode.addEventListener('click', async () => {
  editMode = !editMode;
  els.btnEditMode.textContent = `Edit Mode: ${editMode ? 'On' : 'Off'}`;
  await bridge.call('setEditMode', { enabled: editMode }).catch(() => {});
});

els.btnRefresh.addEventListener('click', refreshTree);

els.btnLoadKit.addEventListener('click', async () => {
  try {
    const resp = await fetch(els.kitUrl.value.trim());
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    const csv = parseCsv(await resp.text());
    els.kitThead.innerHTML = '';
    els.kitTbody.innerHTML = '';
    const hdrRow = document.createElement('tr');
    for (const h of csv.headers) {
      const th = document.createElement('th');
      th.textContent = h;
      hdrRow.appendChild(th);
    }
    els.kitThead.appendChild(hdrRow);
    for (const rec of csv.records) {
      const tr = document.createElement('tr');
      for (const h of csv.headers) {
        const td = document.createElement('td');
        td.textContent = rec[h] || '';
        tr.appendChild(td);
      }
      els.kitTbody.appendChild(tr);
    }
    logConsole(`Loaded ${csv.records.length} CSV kit rows.`, 'system');
  } catch (err) {
    logConsole(`CSV load failed: ${err.message}`, 'error');
  }
});

els.consoleForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const code = els.consoleInput.value.trim();
  if (!code) return;
  els.consoleInput.value = '';
  const language = els.scriptLang.value;
  logConsole(`[${language}] >> ${code}`, 'echo');
  try {
    const res = await bridge.call('evalScript', { code, language });
    logConsole(`=> ${JSON.stringify(res?.value)}`, 'system');
  } catch (err) {
    logConsole(`Error: ${err.message}`, 'error');
  }
});

logConsole('V-Worlds Authoring Explorer ready (QuickJS-ng console + fetch CSV kit loader).', 'system');
bridge.call('getConfig').then((cfg) => {
  if (cfg.server) els.inServer.value = cfg.server;
  if (cfg.world) els.inWorld.value = cfg.world;
  if (cfg.user) els.inUser.value = cfg.user;
}).catch(() => {});
