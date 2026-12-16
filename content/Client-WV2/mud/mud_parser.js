/**
 * Pure ES6 V-Worlds MUD command parser matching content/Client/Text/MUD/Scripts/mudchat.vbs.
 * Exported as a standalone module so Node/Vitest/unittest harnesses can verify every command.
 */

export const DIRECTION_ALIASES = Object.freeze({
  n: 'North',
  north: 'North',
  s: 'South',
  south: 'South',
  e: 'East',
  east: 'East',
  w: 'West',
  west: 'West',
  ne: 'Northeast',
  northeast: 'Northeast',
  nw: 'Northwest',
  northwest: 'Northwest',
  se: 'Southeast',
  southeast: 'Southeast',
  sw: 'Southwest',
  southwest: 'Southwest',
  u: 'Up',
  up: 'Up',
  d: 'Down',
  down: 'Down',
});

export const GESTURE_KEYWORDS = Object.freeze([
  ['wave', 'WAVE'],
  ['waves', 'WAVE'],
  ['bye', 'WAVE'],
  ['hello', 'WAVE'],
  ['hi', 'WAVE'],
  ['goodbye', 'WAVE'],
  ['turn around', 'TURN'],
  ['turns around', 'TURN'],
  ['happy', 'SMILE'],
  [':)', 'SMILE'],
  [':-)', 'SMILE'],
  ['smile', 'SMILE'],
  ['smiles', 'SMILE'],
  ['laugh', 'LAUGH'],
  ['laughs', 'LAUGH'],
  ['lol', 'LAUGH'],
  ['flirt', 'FLIRT'],
  ['flirts', 'FLIRT'],
  ['shrug', 'SHRUG'],
  ['shrugs', 'SHRUG'],
  ['blush', 'BLUSH'],
  ['blushes', 'BLUSH'],
  ['angry', 'ANGRY'],
  ['mad', 'ANGRY'],
  ['sad', 'ANGRY'],
  [':(', 'ANGRY'],
  [':-(', 'ANGRY'],
  ['sleep', 'SLEEP'],
  ['sleeps', 'SLEEP'],
  ['pose', 'TRICK 3'],
  ['poses', 'TRICK 3'],
  ['action', 'TRICK 1'],
  ['act', 'TRICK 1'],
]);

export const MUD_HELP_TEXT = [
  'VWorlds WebView2 MUD Client — Commands:',
  '  LOOK [name]            Describe the current room or inspect an object/person',
  '  SAY <text> | "<text>   Speak to everyone in the room',
  '  TELL <user> <text>     Whisper privately to another avatar',
  '  EMOTE <text> | :<text> Express an action',
  '  GO <dir|portal>        Move through a portal (or shorthand N/S/E/W/NE/NW/SE/SW/U/D)',
  '  TAKE <name> / DROP <n> Pick up or drop an object',
  '  INVENTORY (I)          List what you are carrying',
  '  @THINGS                List all people, objects, and portals in the current room',
  '  @LIST ROOMS            List rooms in the world',
  '  !<script> | ;<script>  Evaluate a script command via QuickJS-ng',
  '  HELP                   Show this command summary',
].join('\n');

export function detectGesture(text) {
  const lower = String(text ?? '').toLowerCase();
  for (const [kw, gesture] of GESTURE_KEYWORDS) {
    if (kw.includes(' ') || kw.includes(':') || kw.includes(';')) {
      if (lower.includes(kw)) return gesture;
    } else {
      const re = new RegExp(`\\b${kw}\\b`, 'i');
      if (re.test(lower)) return gesture;
    }
  }
  return null;
}

export function parseMudCommand(rawInput) {
  const text = String(rawInput ?? '').trim();
  if (!text) return { verb: 'EMPTY' };

  // Script evaluation shortcuts: `!code` (mudchat.vbs) or `;code`
  if (text.startsWith('!') || text.startsWith(';')) {
    const code = text.slice(1).trim();
    return { verb: 'EVAL', code, language: 'vbscript' };
  }

  // `"` shortcut for SAY
  if (text.startsWith('"')) {
    const message = text.slice(1).trim();
    return { verb: 'SAY', text: message, gesture: detectGesture(message) };
  }

  // `:` shortcut for EMOTE
  if (text.startsWith(':')) {
    const message = text.slice(1).trim();
    return { verb: 'EMOTE', text: message, gesture: detectGesture(message) };
  }

  const spaceIdx = text.search(/\s/);
  const head = (spaceIdx < 0 ? text : text.slice(0, spaceIdx)).toLowerCase();
  const rest = spaceIdx < 0 ? '' : text.slice(spaceIdx + 1).trim();

  if (head === 'help' || head === '?') {
    return { verb: 'HELP' };
  }
  if (head === 'look' || head === 'l') {
    return { verb: 'LOOK', target: rest };
  }
  if (head === 'say') {
    return { verb: 'SAY', text: rest, gesture: detectGesture(rest) };
  }
  if (head === 'emote' || head === 'me') {
    return { verb: 'EMOTE', text: rest, gesture: detectGesture(rest) };
  }
  if (head === 'tell' || head === 'whisper' || head === 'w') {
    if (head === 'w' && !rest) {
      return { verb: 'GO', target: DIRECTION_ALIASES.w };
    }
    const sep = rest.search(/\s/);
    if (sep < 0) return { verb: 'TELL', target: rest, text: '' };
    return {
      verb: 'TELL',
      target: rest.slice(0, sep),
      text: rest.slice(sep + 1).trim(),
    };
  }
  if (head === 'go' || head === 'move') {
    const dir = DIRECTION_ALIASES[rest.toLowerCase()];
    return { verb: 'GO', target: dir || rest };
  }
  if (DIRECTION_ALIASES[head] && !rest) {
    return { verb: 'GO', target: DIRECTION_ALIASES[head] };
  }
  if (head === 'inventory' || head === 'inv' || head === 'i') {
    return { verb: 'INVENTORY' };
  }
  if (head === 'take' || head === 'get') {
    return { verb: 'TAKE', target: rest };
  }
  if (head === 'drop') {
    return { verb: 'DROP', target: rest };
  }
  if (head === '@things') {
    return { verb: 'AT_THINGS' };
  }
  if (head === '@list') {
    return { verb: 'AT_LIST', kind: rest.toLowerCase() || 'rooms' };
  }
  if (head === '@create') {
    const sep = rest.search(/\s/);
    const kind = (sep < 0 ? rest : rest.slice(0, sep)).toLowerCase();
    const name = sep < 0 ? '' : rest.slice(sep + 1).trim();
    return { verb: 'AT_CREATE', kind, name };
  }
  if (head === '@destroy') {
    const sep = rest.search(/\s/);
    const kind = (sep < 0 ? rest : rest.slice(0, sep)).toLowerCase();
    const name = sep < 0 ? '' : rest.slice(sep + 1).trim();
    return { verb: 'AT_DESTROY', kind, name };
  }

  // Fallback: treat unrecognized input as SAY (or report unknown verb)
  return { verb: 'UNKNOWN', raw: text, head, rest };
}
