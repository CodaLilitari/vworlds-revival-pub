/**
 * Shared JSON-RPC client bridge for V-Worlds WebView2 front-ends.
 * Talks to native C++ VWorldsBridge over chrome.webview.postMessage / message events.
 */

export const BRIDGE_METHODS = Object.freeze([
  'getConfig',
  'connect',
  'connectLocal',
  'disconnect',
  'getRoomSnapshot',
  'say',
  'emote',
  'whisper',
  'doGesture',
  'moveTo',
  'usePortal',
  'takeThing',
  'dropThing',
  'getThingMenu',
  'invokeThingMenuItem',
  'getProperty',
  'setProperty',
  'listWorldTree',
  'inspectThing',
  'listAvatars',
  'createAvatar',
  'getAvatarSpritePreview',
  'setSoundEnabled',
  'setCamera',
  'setEditMode',
  'viewportRect',
  'evalScript',
]);

export const BRIDGE_EVENTS = Object.freeze([
  'OnConnect',
  'OnDisconnect',
  'OnUserConnect',
  'OnUserDisconnect',
  'OnUserReconnect',
  'OnTrace',
  'OnReport',
  'OnUIEvent',
]);

export const GESTURE_LIST = Object.freeze([
  { id: 'WAVE', label: 'Wave' },
  { id: 'SMILE', label: 'Smile' },
  { id: 'LAUGH', label: 'Laugh' },
  { id: 'FLIRT', label: 'Flirt' },
  { id: 'SHRUG', label: 'Shrug' },
  { id: 'BLUSH', label: 'Blush' },
  { id: 'ANGRY', label: 'Frown' },
  { id: 'SLEEP', label: 'Sleep' },
  { id: 'TURN', label: 'Turn' },
  { id: 'TRICK 3', label: 'Pose' },
  { id: 'TRICK 1', label: 'Act' },
]);

export function parseCsv(text) {
  const rows = [];
  let row = [];
  let field = '';
  let inQuotes = false;
  const s = String(text ?? '');
  for (let i = 0; i < s.length; i += 1) {
    const ch = s[i];
    if (inQuotes) {
      if (ch === '"') {
        if (s[i + 1] === '"') {
          field += '"';
          i += 1;
        } else {
          inQuotes = false;
        }
      } else {
        field += ch;
      }
    } else if (ch === '"') {
      inQuotes = true;
    } else if (ch === ',') {
      row.push(field.trim());
      field = '';
    } else if (ch === '\r') {
      // handled on \n or standalone
      if (s[i + 1] !== '\n') {
        row.push(field.trim());
        if (row.some((v) => v.length > 0)) rows.push(row);
        row = [];
        field = '';
      }
    } else if (ch === '\n') {
      row.push(field.trim());
      if (row.some((v) => v.length > 0)) rows.push(row);
      row = [];
      field = '';
    } else {
      field += ch;
    }
  }
  row.push(field.trim());
  if (row.some((v) => v.length > 0)) rows.push(row);
  if (rows.length === 0) return { headers: [], records: [] };
  const headers = rows[0];
  const records = rows.slice(1).map((cols) => {
    const rec = {};
    headers.forEach((h, idx) => {
      rec[h] = cols[idx] ?? '';
    });
    return rec;
  });
  return { headers, records };
}

/** The worlds in a directory's answer (tools/dirserv): a line for each, with its address, its name and how many are there. */
export function parseDirectory(text) {
  return String(text ?? '').split(/\r?\n/).filter((l) => l.trim()).map((l) => {
    const [url, name, users] = l.split('\t').map((x) => x.trim());
    const slash = url.lastIndexOf('/');
    const world = url.slice(slash + 1);
    return { server: slash > 0 ? url.slice(0, slash) : 'localhost', world, name: name || world, users: Number(users) || 0 };
  });
}

export function createPrefsStore(namespace = 'vworlds.wv2') {
  const mem = new Map();
  const hasLS = typeof globalThis.localStorage !== 'undefined';
  return {
    get(key, fallback = null) {
      const k = `${namespace}.${key}`;
      try {
        const raw = hasLS ? globalThis.localStorage.getItem(k) : mem.get(k);
        return raw === null || raw === undefined ? fallback : JSON.parse(raw);
      } catch {
        return fallback;
      }
    },
    set(key, value) {
      const k = `${namespace}.${key}`;
      const raw = JSON.stringify(value);
      try {
        if (hasLS) globalThis.localStorage.setItem(k, raw);
        else mem.set(k, raw);
      } catch {
        mem.set(k, raw);
      }
    },
  };
}

export class VWorldsBridgeClient {
  constructor(transport = null) {
    this._nextId = 1;
    this._pending = new Map();
    this._listeners = new Map();
    this._transport = transport;
    this._isLiveHost = Boolean(
      !transport &&
      typeof globalThis.window !== 'undefined' &&
      globalThis.window.chrome &&
      globalThis.window.chrome.webview
    );

    if (this._isLiveHost) {
      globalThis.window.chrome.webview.addEventListener('message', (ev) => {
        const payload = typeof ev.data === 'string' ? JSON.parse(ev.data) : ev.data;
        this._handleIncoming(payload);
      });
    }
  }

  get isLiveHost() {
    return this._isLiveHost;
  }

  on(eventName, handler) {
    if (!this._listeners.has(eventName)) {
      this._listeners.set(eventName, new Set());
    }
    this._listeners.get(eventName).add(handler);
    return () => this._listeners.get(eventName)?.delete(handler);
  }

  _emit(eventName, data) {
    const handlers = this._listeners.get(eventName);
    if (handlers) {
      for (const h of handlers) h(data);
    }
    const wildcard = this._listeners.get('*');
    if (wildcard) {
      for (const h of wildcard) h({ event: eventName, data });
    }
  }

  _handleIncoming(msg) {
    if (!msg || typeof msg !== 'object') return;
    if (msg.type === 'response' && msg.id !== undefined) {
      const entry = this._pending.get(msg.id);
      if (!entry) return;
      this._pending.delete(msg.id);
      if (msg.ok) entry.resolve(msg.result);
      else entry.reject(new Error(msg.error || 'VWorldsBridge RPC failed'));
      return;
    }
    if (msg.type === 'event' && msg.event) {
      this._emit(msg.event, msg.data);
    }
  }

  call(method, params = {}) {
    const id = this._nextId++;
    const packet = { id, method, params };
    if (this._transport) {
      return Promise.resolve(this._transport(packet));
    }
    if (!this._isLiveHost) {
      return Promise.reject(
        new Error(`WebView2 host unavailable for '${method}' (preview mode)`)
      );
    }
    return new Promise((resolve, reject) => {
      this._pending.set(id, { resolve, reject });
      globalThis.window.chrome.webview.postMessage(packet);
    });
  }

  notifyViewportRect(rect) {
    // Send logical CSS pixels: webclient-wv2's Win32 frame is DPI-virtualized,
    // so SetWindowPos expects logical client coordinates (1:1 with CSS px).
    const msg = {
      type: 'viewportRect',
      x: Math.round(rect.x || 0),
      y: Math.round(rect.y || 0),
      width: Math.round(rect.width || 0),
      height: Math.round(rect.height || 0),
      visible: Boolean(rect.visible),
    };
    if (this._transport) {
      this._transport(msg);
    } else if (this._isLiveHost) {
      globalThis.window.chrome.webview.postMessage(msg);
    }
    return msg;
  }
}

export function bindViewportObserver(element, bridge, isBlockedFn = () => false) {
  if (!element || !bridge) return () => {};
  const sync = () => {
    const blocked = Boolean(isBlockedFn());
    if (blocked) {
      bridge.notifyViewportRect({ x: 0, y: 0, width: 0, height: 0, visible: false });
      return;
    }
    const r = element.getBoundingClientRect();
    bridge.notifyViewportRect({
      x: r.left,
      y: r.top,
      width: r.width,
      height: r.height,
      visible: r.width > 4 && r.height > 4,
    });
  };
  let ro = null;
  if (typeof globalThis.ResizeObserver === 'function') {
    ro = new globalThis.ResizeObserver(sync);
    ro.observe(element);
  }
  if (typeof globalThis.window !== 'undefined') {
    globalThis.window.addEventListener('resize', sync);
  }
  sync();
  return {
    sync,
    disconnect() {
      if (ro) ro.disconnect();
      if (typeof globalThis.window !== 'undefined') {
        globalThis.window.removeEventListener('resize', sync);
      }
    },
  };
}
