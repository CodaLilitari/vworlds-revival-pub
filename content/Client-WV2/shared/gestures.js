/**
 * Which gesture of an avatar goes with what somebody says: "hello", a smiley, an emoji. The English words are the
 * classic client's (content/Client/Text/MUD/Scripts/mudchat.vbs); the others are Russian and Ukrainian.
 * When several fit, the first gesture in this list wins.
 */
const WORDS = {
  WAVE: 'wave|waves|bye|hello|hi|goodbye|👋|' +
    'привет|здравствуй|здравствуйте|до свидания|машет|привіт|вітаю|бувай|до побачення|махає',
  TURN: 'turn around|turns around|оборачивается|обертається',
  SMILE: 'happy|:)|:-)|smile|smiles|🙂|☺|😊|😀|😃|😄|улыбается|усміхається|посміхається',
  LAUGH: 'laugh|laughs|lol|😂|🤣|😆|смеётся|смеется|сміється',
  FLIRT: 'flirt|flirts|😉|😘|😍|флиртует|фліртує',
  SHRUG: 'shrug|shrugs|🤷|пожимает плечами|знизує плечима',
  BLUSH: 'blush|blushes|😳|краснеет|червоніє',
  ANGRY: 'angry|mad|sad|:(|:-(|🙁|😠|😡|злится|злиться',
  SLEEP: 'sleep|sleeps|😴|💤|спит|спить',
  'TRICK 3': 'pose|poses|позирует|позує',
  'TRICK 1': 'action|act',
};

const PATTERNS = Object.entries(WORDS).map(([gesture, words]) => {
  const any = words.split('|').map((word) => {
    const plain = word.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
    // A word has to stand alone, in any alphabet. Smileys and emoji count wherever they are.
    return /^\p{L}/u.test(word) ? `(?<![\\p{L}\\p{N}_])${plain}(?![\\p{L}\\p{N}_])` : plain;
  });
  // The Russian for "bye" also means "while", so it has to come last.
  if (gesture === 'WAVE') any.push('(?<!\\p{L})пока[\\s!.)]*$');
  return [gesture, new RegExp(any.join('|'), 'iu')];
});

/** The gesture's name, as the engine's DoNamedGesture takes it, or null. */
export function detectGesture(text) {
  const said = String(text ?? '');
  return PATTERNS.find(([, pattern]) => pattern.test(said))?.[0] ?? null;
}
