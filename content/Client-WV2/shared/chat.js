/**
 * What the chat shows: what the world's events mean in words, and lines of text with their emoji.
 * Shared by the MUD and the Basic client.
 *
 * A line is a list of parts. What other people wrote (a name, or what they say) is a part { theirs: '...' }, so that
 * a page can keep it apart: it may run from right to left.
 */

/** Kinds of talk, as the engine numbers them (tcSay and so on in vwcommon/vwsysex.idl). */
export const TALK = Object.freeze({
  SAY: 0, EMOTE: 1, THINK: 2, WHISPER: 3, ANNOUNCE: 4, GESTURE: 5, SHOUT: 6, REPORT: 7, ACTION: 8,
});

/** Kinds of report (VWR_ERROR and so on in vwcommon/vwobject.idl). A whisper comes as a page. */
const REPORT = Object.freeze({ ERROR: -1, PROMPT: 3, PERFLOG: 4, PAGE: 5 });

const nameOf = (x) => (x && typeof x === 'object' ? x.name || '' : String(x ?? ''));
const sameName = (a, b) => a.toLowerCase() === b.toLowerCase();

/** A template string for a line: what is put into it is somebody else's. */
export function line(strings, ...values) {
  const parts = [strings[0]];
  values.forEach((v, i) => parts.push({ theirs: String(v ?? '') }, strings[i + 1]));
  return parts.filter((p) => p !== '');
}

/** The line as plain text. */
export const plain = (parts) => [].concat(parts).map((p) => (typeof p === 'object' ? p.theirs : p)).join('');

function describeTalk(args) {
  if (!Array.isArray(args) || args.length < 3) return null;
  const who = nameOf(args[0]) || 'Someone';
  const text = String(args[2] ?? '');
  if (!text) return null;
  switch (Number(args[3] ?? TALK.SAY)) {
    case TALK.EMOTE:
    case TALK.GESTURE: return { line: line`${who} ${text}`, kind: 'emote' };
    case TALK.THINK: return { line: line`${who} thinks, "${text}"`, kind: 'emote' };
    case TALK.WHISPER: return { line: line`${who} whispers, "${text}"`, kind: 'whisper' };
    case TALK.ANNOUNCE: return { line: line`${who} announces, "${text}"`, kind: '' };
    case TALK.SHOUT: return { line: line`${who} shouts, "${text}"`, kind: '' };
    case TALK.REPORT:
    case TALK.ACTION: return { line: line`${text}`, kind: 'system' };
    default: return { line: line`${who} says, "${text}"`, kind: '' };
  }
}

/**
 * What an event of the world (OnUIEvent) means for somebody in the chat, or null if it means nothing to them.
 *
 * line, kind   a line for the chat, and how it looks
 * refresh      who or what is in the room has changed, or what the user carries, or which room it is
 * look         the name of a thing or person to describe ("More about" in its menu)
 * whisperTo    the name of the person that the user wants to whisper to
 *
 * The names of the events are in vwcommon/vwevents.h. Worlds can send events of their own; those are for the
 * world's own pages, not for the chat.
 */
export function describeEvent(ev, me = '') {
  const from = ev?.fromName || '';
  const what = nameOf(ev?.args);
  const says = (parts, more = {}) => ({ line: parts, kind: 'system', ...more });
  switch (ev?.name) {
    case 'OnTell':
      return describeTalk(ev.args);

    case 'OnEnterRoom':         // the engine itself tells who goes through which portal, as an action
    case 'OnLeaveRoom':
    case 'OnContentEnter':
    case 'OnContentLeave':
    case 'OnNameChanged':
      return { refresh: true };
    case 'OnEnterWorld':
      return sameName(from, me) ? { refresh: true } : says(line`${from} has connected.`, { refresh: true });
    case 'OnLeaveWorld':
      return sameName(from, me) ? null : says(line`${from} has disconnected.`, { refresh: true });

    case 'OnEnterInventory':
      return says(line`You now have ${what}.`, { refresh: true });
    case 'OnLeaveInventory':
      return says(line`You no longer have ${what}.`, { refresh: true });

    case 'IgnoredUser':
      return says(line`You are ignoring ${what}.`);
    case 'UnignoredUser':
      return says(line`You are no longer ignoring ${what}.`);
    case 'IgnoredByUser':
      return says(line`${what} is ignoring you.`);
    case 'UnignoredByUser':
      return says(line`${what} is no longer ignoring you.`);
    case 'PortalDestinationNotSet':
      return says(line`${from} doesn't lead anywhere yet.`);
    case 'PortalDestinationInvalid':
      return says(line`Where ${from} leads to is no longer there.`);
    case 'MUDReport':
      return says(line`${what}`);
    case 'ShowHTML': {
      // An avatar's Alert, Confirm and Prompt come this way, with what they say among the window's arguments.
      const asked = Array.isArray(ev.args) ? ev.args[4] : null;
      return Array.isArray(asked) && asked[2] ? says(line`${asked[2]}`) : null;
    }

    case 'OnMoreAbout':
      return { look: what || from };
    case 'OnShowProfile':
      return { look: from };
    case 'OnWhisper':
      return { whisperTo: from };
    default:
      return null;
  }
}

/** The line for a report (OnReport): a whisper, an error, or something a script prints. Null for the rest. */
export function describeReport(data) {
  const text = String(data?.text ?? '').trim();
  const level = Number(data?.level ?? 0);
  if (!text || level === REPORT.PERFLOG || level === REPORT.PROMPT) return null;
  if (level === REPORT.PAGE) return { line: line`${text}`, kind: 'whisper' };
  return { line: line`${text}`, kind: level === REPORT.ERROR ? 'error' : 'system' };
}

/**
 * Connects a page to what happens in the world.
 *
 * me()               the name of the user's avatar, from the moment that the page logs on
 * show(line, kind)   adds a line to the chat
 * refresh()          asks what is in the room now
 * look(name), whisperTo(name)   see describeEvent
 */
export function followWorld(bridge, { me, show, refresh, look, whisperTo }) {
  bridge.on('OnUIEvent', (ev) => {
    const seen = describeEvent(ev, me());
    if (seen?.line) show(seen.line, seen.kind);
    if (seen?.refresh) refresh();
    // The engine tells that somebody has come or gone a moment before its lists have them so, and nothing when they do.
    if (seen?.refresh && /^On(Enter|Leave)World$/.test(ev.name)) {
      for (const later of [1000, 3000]) setTimeout(refresh, later);
    }
    if (seen?.look) look(seen.look);
    if (seen?.whisperTo) whisperTo(seen.whisperTo);
  });
  bridge.on('OnReport', (data) => {
    const seen = describeReport(data);
    if (seen) show(seen.line, seen.kind);
  });
  bridge.on('OnUserConnect', refresh);
  bridge.on('OnUserDisconnect', refresh);
}

/** A function that runs fn once, a moment after the last of several calls. */
export function soon(fn, ms = 200) {
  let timer = 0;
  return () => {
    clearTimeout(timer);
    timer = setTimeout(fn, ms);
  };
}

// One emoji as people see it, however many characters it takes: a skin tone, a family, a flag, a keycap. Signs that
// are ordinary text unless U+FE0F follows (the copyright sign, for one) stay text.
const EMOJI = new RegExp(
  '\\p{Regional_Indicator}{2}|[0-9#*]\\uFE0F?\\u20E3|' +
  '(?:\\p{Emoji_Modifier_Base}\\p{Emoji_Modifier}|\\p{Extended_Pictographic}\\uFE0F|\\p{Emoji_Presentation})' +
  '(?:\\u200D\\p{Extended_Pictographic}(?:\\p{Emoji_Modifier}|\\uFE0F)?)*[\\u{E0020}-\\u{E007F}]*', 'gu');

/** The text in parts, each { text, emoji }: emoji one by one, and what is between them. */
export function splitEmoji(text) {
  const all = String(text ?? '');
  const parts = [];
  let end = 0;
  for (const m of all.matchAll(EMOJI)) {
    if (m.index > end) parts.push({ text: all.slice(end, m.index), emoji: false });
    parts.push({ text: m[0], emoji: true });
    end = m.index + m[0].length;
  }
  if (end < all.length) parts.push({ text: all.slice(end), emoji: false });
  return parts;
}

function nodes(text) {
  return splitEmoji(text).map((part) => {
    if (!part.emoji) return document.createTextNode(part.text);
    const span = document.createElement('span');
    span.className = 'emoji';
    span.textContent = part.text;
    return span;
  });
}

/** Fills an element with text whose emoji can be seen on a dark page (class emoji). */
export function putText(element, text) {
  element.replaceChildren(...nodes(text));
}

const MOST_LINES = 2000;

/** Adds a line (text, or a list of parts) to a chat log. Whoever has scrolled up to read something stays there. */
export function appendLine(log, parts, kind = '') {
  const atEnd = log.scrollHeight - log.scrollTop - log.clientHeight < 40;
  const p = document.createElement('p');
  p.className = `log-line ${kind}`.trim();
  for (const part of [].concat(parts)) {
    if (typeof part === 'object') putText(p.appendChild(document.createElement('bdi')), part.theirs);
    else p.append(...nodes(part));
  }
  log.appendChild(p);
  while (log.childElementCount > MOST_LINES) log.firstElementChild.remove();
  if (atEnd) log.scrollTop = log.scrollHeight;
}
