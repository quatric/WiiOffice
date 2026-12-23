/* the characters offered by the Symbol menus */
#pragma once

#define NSYMBOLS 14

static const int symbol_cp[NSYMBOLS] = {0xA9, 0xAE, 0x2122, 0x20AC, 0xA3,   0xA5,   0xB0,
                                        0xB1, 0xD7, 0xF7,   0xBD,   0x2192, 0x2022, 0x2026};
static const char *const symbol_name[NSYMBOLS] = {
    "\u00a9  Copyright", "\u00ae  Registered", "\u2122  Trademark",     "\u20ac  Euro",    "\u00a3  Pound",
    "\u00a5  Yen",       "\u00b0  Degree",     "\u00b1  Plus or minus", "\u00d7  Times",   "\u00f7  Divide",
    "\u00bd  Half",      "\u2192  Arrow",      "\u2022  Bullet",        "\u2026  Ellipsis"};

/* the character as UTF-8; out needs 4 bytes (all of these are below U+10000) */
static inline void symbol_utf8(int cp, char out[4])
{
    int n = 0;
    if (cp < 0x80)
        out[n++] = cp;
    else if (cp < 0x800) {
        out[n++] = 0xC0 | (cp >> 6);
        out[n++] = 0x80 | (cp & 0x3F);
    } else {
        out[n++] = 0xE0 | (cp >> 12);
        out[n++] = 0x80 | ((cp >> 6) & 0x3F);
        out[n++] = 0x80 | (cp & 0x3F);
    }
    out[n] = 0;
}
