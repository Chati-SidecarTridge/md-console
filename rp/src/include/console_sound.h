/**
 * File: console_sound.h
 * Description: md-console's sound on the ST's YM2149: chiptunes from the
 *              card in a random order, and the menu's sounds over them. A
 *              timer interrupt follows the ST's VBLs and sends one frame of
 *              registers through the cartridge's register ring every VBL;
 *              the main loop keeps a queue of the tune's frames topped up.
 */
#ifndef CONSOLE_SOUND_H
#define CONSOLE_SOUND_H

#include <stdbool.h>

#include "console_ym.h"

/* The ring empty, the chip the RP's (CART_YM_MODE_REGISTERS), the tunes on
 * the card counted, the interrupt started. After console_content_init(). */
void console_sound_init(void);

/* From the main loop, every frame: the tune's queue topped up from the card,
 * the next tune opened at the end of one, a new ST session noticed. */
void console_sound_poll(void);

/* A menu sound (console_ym.h), from the next VBL. */
void console_sound_effect(console_sound_t sound, int arg);

/* The music on or off: it fades out, then waits where it was; it fades in
 * from there. */
void console_sound_music(bool on);
/* The same at once, without the fade: the intro's silence at power-on. */
void console_sound_music_now(bool on);
bool console_sound_music_on(void);

/* The M key: the music off or on, and the choice saved in the app's
 * settings, so the next power-on starts the same way. */
void console_sound_toggle_music(void);

/* "name, author" of the tune that started playing less than six seconds
 * ago, or NULL. */
const char *console_sound_credit(void);

/* The tune playing's credit shown again for its full time: after the
 * power-on intro, which hid it. */
void console_sound_credit_again(void);

/* The next tune not on the card yet, while one plays (the lowest of the
 * download's wants): false when none is wanted. */
#include "console_sync.h"
bool console_sound_wanted(console_want_t *w);
/* A wanted file arrived: the next missing tune is looked for again. */
/* The tunes' list was replaced (a catalogue update): the wanted tune's entry
 * is looked up again, its size and CRC may have changed. */
void console_sound_tunes_changed(void);
void console_sound_arrived(const char *path);

#endif /* CONSOLE_SOUND_H */
