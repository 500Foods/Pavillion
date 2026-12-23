/* Word count and Flesch–Kincaid grade. Matches ui/src/mail/text-stats.js. */

#include "pav_text_stats.h"

#include <ctype.h>
#include <string.h>

#define SAMPLE_WORDS 2000

static int utf8_next(const char **p, unsigned *cp) {
    const unsigned char *s = (const unsigned char *)*p;
    unsigned c;

    if (s[0] == '\0') {
        return 0;
    }
    if (s[0] < 0x80) {
        *cp = s[0];
        *p += 1;
        return 1;
    }
    if ((s[0] & 0xe0) == 0xc0 && s[1] != '\0' && (s[1] & 0xc0) == 0x80) {
        c = ((unsigned)(s[0] & 0x1f) << 6) | (unsigned)(s[1] & 0x3f);
        *cp = c;
        *p += 2;
        return 1;
    }
    if ((s[0] & 0xf0) == 0xe0 && s[1] != '\0' && s[2] != '\0' && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
        c = ((unsigned)(s[0] & 0x0f) << 12) | ((unsigned)(s[1] & 0x3f) << 6) | (unsigned)(s[2] & 0x3f);
        *cp = c;
        *p += 3;
        return 1;
    }
    if ((s[0] & 0xf8) == 0xf0 && s[1] != '\0' && s[2] != '\0' && s[3] != '\0' && (s[1] & 0xc0) == 0x80 &&
        (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80) {
        c = ((unsigned)(s[0] & 0x07) << 18) | ((unsigned)(s[1] & 0x3f) << 12) | ((unsigned)(s[2] & 0x3f) << 6) |
            (unsigned)(s[3] & 0x3f);
        *cp = c;
        *p += 4;
        return 1;
    }
    *cp = s[0];
    *p += 1;
    return 1;
}

static int is_word_char(unsigned cp) {
    if (cp < 0x80) {
        return isalnum((int)cp) ? 1 : 0;
    }
    return 1;
}

static int is_join(unsigned cp) {
    return cp == '\'' || cp == '-' || cp == 0x2019;
}

static int is_space(unsigned cp) {
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f' || cp == '\v';
}

static int english_hint(const char *word) {
    static const char *const words[] = {"a",    "an",  "and", "are", "as",   "at",  "be",   "by",  "for", "from",
                                        "has",  "have", "he",  "in",  "is",   "it",  "of",   "on",  "or",  "our",
                                        "she",  "that", "the", "this", "to",  "was", "we",   "will", "with", "you",
                                        "your"};
    size_t i;
    char fold[16];
    size_t n = 0;

    if (word == NULL) {
        return 0;
    }
    while (word[n] != '\0' && n + 1 < sizeof(fold)) {
        fold[n] = (char)tolower((unsigned char)word[n]);
        n++;
    }
    if (word[n] != '\0') {
        return 0;
    }
    fold[n] = '\0';
    for (i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        if (strcmp(fold, words[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int syllables(const char *word) {
    char stem[128];
    size_t n = 0;
    size_t i;
    int groups = 0;
    int in_vowel = 0;
    int keep_le = 0;

    if (word == NULL || word[0] == '\0') {
        return 1;
    }
    while (word[n] != '\0' && n + 1 < sizeof(stem)) {
        stem[n] = (char)tolower((unsigned char)word[n]);
        n++;
    }
    stem[n] = '\0';
    if (n >= 3 && stem[n - 2] == 'l' && stem[n - 1] == 'e' && strchr("aeiouy", stem[n - 3]) == NULL) {
        keep_le = 1;
    }
    if (!keep_le && n > 0 && stem[n - 1] == 'e') {
        stem[n - 1] = '\0';
        n--;
    }
    for (i = 0; i < n; i++) {
        if (strchr("aeiouy", stem[i]) != NULL) {
            if (!in_vowel) {
                groups++;
                in_vowel = 1;
            }
        } else {
            in_vowel = 0;
        }
    }
    return groups < 1 ? 1 : groups;
}

static int ascii_letters_word(const char *word) {
    size_t i;

    if (word == NULL || word[0] == '\0') {
        return 0;
    }
    for (i = 0; word[i] != '\0'; i++) {
        unsigned char c = (unsigned char)word[i];

        if (isalpha(c) || c == '\'' || c == '-') {
            continue;
        }
        if (c == 0xe2 && (unsigned char)word[i + 1] == 0x80 && (unsigned char)word[i + 2] == 0x99) {
            i += 2;
            continue;
        }
        return 0;
    }
    return 1;
}

static void take_token(const char **p, char *token, size_t token_n) {
    size_t n = 0;

    token[0] = '\0';
    while (**p != '\0') {
        unsigned cp = 0;
        const char *start = *p;
        const char *next = *p;

        if (!utf8_next(&next, &cp)) {
            break;
        }
        if (is_word_char(cp)) {
            size_t clen = (size_t)(next - start);

            if (n + clen < token_n) {
                memcpy(token + n, start, clen);
                n += clen;
                token[n] = '\0';
            }
            *p = next;
            continue;
        }
        if (is_join(cp)) {
            unsigned after = 0;
            const char *after_p = next;

            if (utf8_next(&after_p, &after) && is_word_char(after)) {
                size_t jlen = (size_t)(next - start);

                if (n + jlen < token_n) {
                    memcpy(token + n, start, jlen);
                    n += jlen;
                    token[n] = '\0';
                }
                *p = next;
                continue;
            }
        }
        break;
    }
}

int pav_text_stats(const char *text, int *words_out, int *grade_out) {
    const char *p;
    int words = 0;
    int sentences = 0;
    int in_sentence = 0;
    int letters_only = 0;
    int hints = 0;
    int sounds = 0;
    int sample;

    if (text == NULL || words_out == NULL || grade_out == NULL) {
        return -1;
    }
    p = text;
    while (*p != '\0') {
        unsigned cp = 0;
        const char *start = p;

        if (!utf8_next(&p, &cp)) {
            break;
        }
        if (cp == '.' || cp == '!' || cp == '?') {
            unsigned next = 0;
            const char *look = p;
            int end = !utf8_next(&look, &next);

            if (words <= SAMPLE_WORDS && in_sentence && (end || is_space(next))) {
                sentences += 1;
                in_sentence = 0;
            }
            continue;
        }
        if (!is_word_char(cp)) {
            continue;
        }
        p = start;
        {
            char token[128];

            take_token(&p, token, sizeof(token));
            words += 1;
            if (words > SAMPLE_WORDS) {
                continue;
            }
            in_sentence = 1;
            if (ascii_letters_word(token)) {
                letters_only += 1;
                sounds += syllables(token);
                if (english_hint(token)) {
                    hints += 1;
                }
            }
        }
    }
    *words_out = words;
    sample = words < SAMPLE_WORDS ? words : SAMPLE_WORDS;
    if (sample < 20 || sentences < 2 || letters_only < sample * 0.9 || hints < sample * 0.1) {
        *grade_out = -1;
        return 0;
    }
    {
        double level =
            0.39 * ((double)sample / (double)sentences) + 11.8 * ((double)sounds / (double)letters_only) - 15.59;
        int grade = (int)(level + (level >= 0 ? 0.5 : -0.5));

        if (grade < 1) {
            grade = 1;
        }
        *grade_out = grade;
    }
    return 0;
}
