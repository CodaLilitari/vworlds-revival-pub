/**
 * The emoji picker of the chat: search in English, Russian and Ukrainian, groups, recent ones and skin tones.
 * The pictures are the system's own font, so what it can't draw isn't offered.
 */

import { EMOJI, EMOJI_GROUPS } from './emoji-data.js';

const TONES = ['', '🏻', '🏼', '🏽', '🏾', '🏿'];
const TONE_SLOT = '\uFFFC';
const MOST_RECENT = 27;
const MOST_FOUND = 90;

const fold = (s) => String(s ?? '').toLowerCase().normalize('NFD').replace(/\p{M}/gu, '');

/** The emoji of an entry in the chosen skin tone (0 to 5), if it comes in skin tones. */
export function inTone(entry, tone) {
  return tone > 0 && entry[5] ? entry[5].replaceAll(TONE_SLOT, TONES[tone]) : entry[0];
}

let index = null;

/** Entries whose name or words begin with every word of the query; the closest names come first. */
export function findEmoji(query, entries = EMOJI) {
  const asked = String(query ?? '').trim();
  if (!asked) return [];
  const words = fold(asked).split(/\s+/);
  if (!index) {
    index = new Map(EMOJI.map((e) => [e, { name: fold(e[2]), words: fold(`${e[2]} ${e[3]}`).split(/[\s:,-]+/) }]));
  }
  const found = [];
  for (const entry of entries) {
    const known = index.get(entry);
    let rank;
    if (entry[4] === asked || entry[0] === asked) rank = 0;
    else if (!words.every((w) => known.words.some((k) => k.startsWith(w)))) continue;
    else if (known.name === words.join(' ')) rank = 1;
    else if (known.name.startsWith(words[0])) rank = 2;
    else if (words.every((w) => known.words.includes(w))) rank = 3;
    else rank = 4;
    found.push([rank, entry]);
  }
  return found.sort((a, b) => a[0] - b[0]).map((f) => f[1]);
}

// What this computer can draw. A colour emoji looks the same whatever colour the text has; a missing one doesn't.
// Emoji come in yearly versions, so one of each version tells about the others. One made of several emoji that the
// font doesn't know as a whole shows up as all of them side by side, which makes it wide.
function makeSupport() {
  const probes = [[17, '🫪'], [16, '🫩'], [15, '🫨'], [14, '🫠'], [13, '🥲'], [12, '🥱'], [11, '🥰'], [5, '🤩'], [3, '🤣']];
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = 24;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  if (!ctx) return () => true;
  ctx.font = '18px "Segoe UI Emoji", "Noto Color Emoji", "Apple Color Emoji", sans-serif';
  ctx.textBaseline = 'top';
  const drawn = (text, colour) => {
    ctx.clearRect(0, 0, 24, 24);
    ctx.fillStyle = colour;
    ctx.fillText(text, 0, 0);
    return ctx.getImageData(0, 0, 24, 24).data;
  };
  const inColour = (text) => {
    const black = drawn(text, '#000');
    const red = drawn(text, '#f00');
    return black.some((v) => v) && black.every((v, i) => v === red[i]);
  };
  const newest = probes.find(([, emoji]) => inColour(emoji))?.[0] ?? 0;
  const one = ctx.measureText('😀').width;
  return (entry) => {
    if (newest && Math.floor(entry[6]) > newest) return false;
    return !entry[0].includes('\u200D') || ctx.measureText(entry[0]).width < one * 1.6;
  };
}

/**
 * Puts a picker into a panel, above its chat line.
 *
 * input    the chat line that the emoji go into
 * button   opens and closes the picker
 * panel    the element that the picker covers (it has to be positioned)
 * prefs    a store of createPrefsStore, for the recent emoji and the skin tone
 */
export function createEmojiPicker({ input, button, panel, prefs }) {
  const make = (tag, className, props = {}) => Object.assign(document.createElement(tag), { className, ...props });
  const root = make('div', 'emoji-picker', { hidden: true });
  root.setAttribute('role', 'dialog');
  root.setAttribute('aria-label', 'Emoji');
  const bar = make('div', 'emoji-bar');
  const search = make('input', 'emoji-search', { type: 'text', placeholder: 'Search emoji', autocomplete: 'off' });
  search.setAttribute('aria-label', 'Search emoji');
  const toneButton = make('button', 'emoji-tone', { type: 'button', title: 'Skin tone' });
  const tabs = make('div', 'emoji-tabs');
  const grid = make('div', 'emoji-grid');
  const label = make('div', 'emoji-label');
  label.setAttribute('aria-live', 'polite');
  bar.append(search, tabs, toneButton);
  root.append(bar, grid, label);
  panel.appendChild(root);
  button.setAttribute('aria-expanded', 'false');

  let canDraw = null;
  let tone = Number(prefs?.get('emojiTone', 0)) || 0;
  let group = 0;

  const recent = () => {
    const kept = prefs?.get('emojiRecent', []) ?? [];
    return Array.isArray(kept) ? kept.filter((e) => typeof e === 'string') : [];
  };
  const remember = (emoji) => prefs?.set('emojiRecent',
    [emoji, ...recent().filter((e) => e !== emoji)].slice(0, MOST_RECENT));

  function insert(emoji) {
    const from = input.selectionStart ?? input.value.length;
    input.setRangeText(emoji, from, input.selectionEnd ?? from, 'end');
    input.dispatchEvent(new Event('input', { bubbles: true }));
    remember(emoji);
  }

  function show(items) {
    grid.replaceChildren(...items.map(([emoji, name]) => {
      const b = make('button', 'emoji', { type: 'button', textContent: emoji, title: name });
      b.setAttribute('aria-label', name || emoji);
      b.addEventListener('click', (e) => {
        insert(emoji);
        // The mouse can go on picking; the keyboard goes back to the text.
        if (e.detail === 0) close();
        else input.focus();
      });
      for (const event of ['mouseenter', 'focus']) b.addEventListener(event, () => { label.textContent = name; });
      return b;
    }));
    grid.scrollTop = 0;
    label.textContent = items.length ? '' : 'No emoji found';
  }

  function render() {
    toneButton.textContent = `✋${TONES[tone]}`;
    const query = search.value.trim();
    [...tabs.children].forEach((t, i) => t.classList.toggle('active', !query && i === group));
    if (query) {
      show(findEmoji(query).filter(canDraw).slice(0, MOST_FOUND).map((e) => [inTone(e, tone), e[2]]));
    } else if (group === 0) {
      const names = new Map(EMOJI.map((e) => [e[0], e[2]]));
      const items = recent().map((e) => [e, names.get(e) ?? '']);
      const some = EMOJI.filter((e) => e[1] === 0 && canDraw(e)).slice(0, MOST_RECENT).map((e) => [e[0], e[2]]);
      show(items.length ? items : some);
    } else {
      show(EMOJI.filter((e) => e[1] === group - 1 && canDraw(e)).map((e) => [inTone(e, tone), e[2]]));
    }
  }

  for (const [i, [name, icon]] of [['Recent', '🕘'], ...EMOJI_GROUPS].entries()) {
    const t = make('button', 'emoji', { type: 'button', textContent: icon, title: name });
    t.setAttribute('aria-label', name);
    t.addEventListener('click', () => { group = i; search.value = ''; render(); });
    tabs.appendChild(t);
  }

  function open() {
    canDraw ??= makeSupport();
    root.hidden = false;
    button.setAttribute('aria-expanded', 'true');
    search.value = '';
    render();
    search.focus();
  }

  function close(refocus = true) {
    if (root.hidden) return;
    root.hidden = true;
    button.setAttribute('aria-expanded', 'false');
    if (refocus) input.focus();
  }

  button.addEventListener('click', () => (root.hidden ? open() : close()));
  toneButton.addEventListener('click', () => {
    tone = (tone + 1) % TONES.length;
    prefs?.set('emojiTone', tone);
    render();
  });
  search.addEventListener('input', render);
  root.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') {
      e.stopPropagation();
      close();
      return;
    }
    if (e.key === 'Enter' && e.target === search) {
      e.preventDefault();
      if (search.value.trim()) grid.firstElementChild?.click();
      return;
    }
    const step = { ArrowRight: 1, ArrowLeft: -1, ArrowDown: 0, ArrowUp: 0 }[e.key];
    if (step === undefined) return;
    const all = [...grid.children];
    const at = all.indexOf(document.activeElement);
    if (at < 0) {
      if (e.target === search && e.key === 'ArrowDown') { e.preventDefault(); all[0]?.focus(); }
      return;
    }
    e.preventDefault();
    const row = all.filter((b) => b.offsetTop === all[0].offsetTop).length || 1;
    const to = at + (step || (e.key === 'ArrowDown' ? row : -row));
    if (to < 0) search.focus();
    else all[Math.min(to, all.length - 1)]?.focus();
  });
  document.addEventListener('pointerdown', (e) => {
    if (!root.hidden && !root.contains(e.target) && !button.contains(e.target) && e.target !== input) close(false);
  });
  return { open, close, get isOpen() { return !root.hidden; } };
}
