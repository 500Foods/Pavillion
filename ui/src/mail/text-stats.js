/* Count the whole plain part. Limit the cost of the English Flesch–Kincaid
   estimate on long threads. Function words are a hint, not language detection. */
const SAMPLE_WORDS = 2000;
const ENGLISH = /^(?:a|an|and|are|as|at|be|by|for|from|has|have|he|in|is|it|of|on|or|our|she|that|the|this|to|was|we|will|with|you|your)$/i;

function syllables(word) {
  // Count vowel groups, dropping a silent final e but keeping "table".
  const stem = /[^aeiouy]le$/i.test(word) ? word : word.replace(/e$/i, "");
  return Math.max(1, stem.match(/[aeiouy]+/gi)?.length || 0);
}

export function textStats(text) {
  let words = 0;
  let sentences = 0;
  let inSentence = false;
  let lettersOnly = 0;
  let hints = 0;
  let sounds = 0;
  const tokens = /[\p{L}\p{N}][\p{L}\p{M}\p{N}]*(?:['’-][\p{L}\p{N}][\p{L}\p{M}\p{N}]*)*|[.!?](?=\s|$)/gu;
  let match;
  while ((match = tokens.exec(text)) !== null) {
    const token = match[0];
    if (/^[.!?]/.test(token)) {
      if (words <= SAMPLE_WORDS && inSentence) {
        sentences += 1;
        inSentence = false;
      }
      continue;
    }
    words += 1;
    if (words > SAMPLE_WORDS) {
      continue;
    }
    inSentence = true;
    if (/^[a-z'’-]+$/i.test(token)) {
      lettersOnly += 1;
      sounds += syllables(token);
      if (ENGLISH.test(token)) {
        hints += 1;
      }
    }
  }
  const sample = Math.min(words, SAMPLE_WORDS);
  if (sample < 20 || sentences < 2 || lettersOnly < sample * 0.9 || hints < sample * 0.1) {
    return { words, grade: null };
  }
  const level = 0.39 * (sample / sentences) + 11.8 * (sounds / lettersOnly) - 15.59;
  return { words, grade: Math.max(1, Math.round(level)) };
}
