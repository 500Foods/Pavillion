#ifndef PAV_TEXT_STATS_H
#define PAV_TEXT_STATS_H

/* Word count of the whole text, and an English Flesch–Kincaid grade.
   *grade is -1 when the estimate is not made. The sample is the first
   2000 words. Returns 0, or -1 when text is NULL. */
int pav_text_stats(const char *text, int *words, int *grade);

#endif
