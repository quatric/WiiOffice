#pragma once

/* where the character before or after byte i starts; a letter may take several bytes */
static inline int char_left(const char *t, int i)
{
    while (i > 0 && (t[--i] & 0xC0) == 0x80) {
    }
    return i;
}

static inline int char_right(const char *t, int i)
{
    if (!t[i]) return i;
    while ((t[++i] & 0xC0) == 0x80) {
    }
    return i;
}
