# Changelog

## v1.0.0 (2026-12-21)

The first release of Games Console, which turns the Atari ST into a games console
playing the collection SidecarTridge publishes.

### The menu

- Browse by letter through each game's title screen: a rail of the letters, a row of
  tiles, and the focused game's picture with its year, publisher and crackers' disk. A
  letter or digit key jumps to its row. Tab searches by title, F2 picks a random game,
  and F1 turns the music on or off and remembers it.
- A game's page shows its title, screenshots and crackers' menu, the machines it plays
  on and its disks. Fire on *play* copies the disks and starts the game.
- The `*` row holds the game you last played, and the menu starts there after a game.
- On power-on the SidecarTridge logo bounces in with a jingle; any key skips it.
- Hints under the row show a first-time user the controls. Problems are explained in
  plain words: no card, a full card, no Wi-Fi, firmware too old for the catalogue.
- Chip music plays while you browse, from tunes the host publishes or the firmware's
  own. Each menu action has its own sound.

### Games

- The disks play through the Drives Emulator's floppy emulation (md-drives-emulator
  v1.2.2), each game from its own copy on the card, so saves are kept.
- SELECT puts the next disk of a set in drive A, and the green LED blinks its number.
  The LED also flickers while the floppy is read or written.
- To come back to the menu, reset the ST.

### Downloads and the card

- Uses the Wi-Fi network set up in Booster; the catalogue is downloaded over plain
  HTTP.
- What the screen shows is downloaded first, then the games ahead in the direction you
  browse, then the rest of the catalogue in the background. The background walk
  resumes where it stopped after a power-on or a game.
- Two files download at once. Each file is checked against its CRC-32 before it gets
  its final name, so a file under its final name is always complete.
- The card is a cache kept in step with the host: a changed game's files are replaced,
  and the oldest files are deleted when the card has less than `CACHEFREE` MB free. A game's
  disk copies are never removed.
- Measured on the device while filling an empty card: about 2 files a second, with the menu
  at 21–23 frames a second. At rest the menu runs at 50 frames a second.

### Machines

- Tested on an ST (TOS 1.04) and a Mega STE (TOS 2.06, 8 MHz).
- The display is set to 50 Hz on every machine, including those with a 60 Hz US TOS,
  where a frame did not fit in a VBL and the music played 20% too fast.
- On an STE or a Mega STE the blitter copies the screen; elsewhere the 68000 does.

### For developers

- `tools/dev/swd.py` asks md-console to leave the card alone before it flashes, halts
  or restarts the RP, so the card stays in.
- `swd.py frames`, `downloads` and `card` show where each frame's time, each file's
  time and the card's time go.

---

md-console starts from md-framebuffer-template v1.1.0. That template's history follows.

## v1.1.0 (2026-09-30)

### Sound

- The sound never tears and never repeats. The ST plays one VBL of samples per slice of
  the audio buffer and tells the RP which slice it plays; the RP writes only the slices
  ahead, from a timer interrupt, so a slow frame no longer holds the sound back. Before,
  the ST replayed a stale 20 ms of sound about four times a second even at 50 frames a
  second, and the last sample or two of every frame came from the next one.
- An app may take up to 80 ms between two calls to `audio_render_frame()`; a sample
  reaches the speaker at most 120 ms after its fill callback made it
  (`AUDIO_FIFO_SLICES`). When nothing is ready the last sample is held, never stale
  sound, and `audioUnderruns` counts it.

### Two profiles: 50 fps, or 25 fps with rich sound

- Apps choose at compile time between 50 frames a second with the sound as before (the YM at
  5,585 Hz, the DMA chip at 12,517 Hz), the default, and 25 frames a second with four times the
  YM's rate and twice the DMA chip's (21,943 Hz and 25,033 Hz): `APP_PROFILE=PROFILE_25FPS` when
  building (`rp/src/include/profile.h`). Story games with rich sound get the second; the ST
  keeps about 5 ms of each 25 fps frame free on a plain ST, and a mouse moved fast costs no
  frame there. The ST code is the same for both; `fb_publish()` paces the app at the profile's
  rate, and `.YMS` files and the built-in jingle keep their 5,585 Hz (the RP resamples them).
- The audio buffer in the cartridge window grows to 4 KB, the DMA ring in the ST's RAM to 4 KB
  (`$6F000`): `APP_FREE` starts at `$FA5180` (about 12.4 KB).
- The ST's stopwatch (`TIME_STUDY` in `userfw.s`, off by default) replaces the slack report:
  MFP Timer-A at 4 µs a tick, reported at points of the ST's loop on one timeline;
  `tools/dev/swd.py stopwatch` prints them.

### STE DMA sound

- On an STE or a Mega STE the sound plays through the DMA sound chip: 8-bit at 12,517 Hz, no
  interrupt per sample. The ST copies each VBL's samples into a ring in its RAM (below the
  screen pages); Timer-B stays off, which gives the ST 1.6 ms of every frame back: a mouse moved
  fast no longer costs frames there. A plain ST or Mega ST plays through the YM as before, from
  the same firmware.
- Apps give 8-bit PCM at any rate (`audio_play_pcm_loop()`, `audio_set_pcm_callback()`) or YM
  pairs as before; either plays on both outputs, converted on the RP. `audio_prefer_ym()` keeps
  an STE on the YM; `tools/wav_to_ym4.py --mode pcm` writes PCM headers.

### Games

- Two small games, on the public APIs only, as the reference for starting a game: Arena (the
  joystick: grab gems, shoot enemies, three lives) and Zap (the mouse: the left button zaps
  enemies, the right one takes gems; the HUD lights L and R while they are held). They are
  entries 6 and 7 of the demo menu, and `examples/mini_game` builds a firmware that boots
  straight into one. They draw again only what moved, and compute their tune and sound
  effects as they play.
- `tools/png_to_bitmap.py` turns an indexed PNG (16 colours, one of them transparent) into
  `FB_BITMAP`s for `fb_blit()` / `fb_blit_key()`, a whole image or cut into tiles, with its
  palette for `palette_set()`. Plain Python, no Pillow.
- The demo menu is centred on the screen.

### Blitter

- On an STE or a Mega STE the blitter copies each frame to the screen instead of the 68000,
  which gives the ST about 1.4 ms of every frame back (measured on a Mega STE). Where the YM plays the sound (a plain
  ST, a Mega ST fitted with a blitter) the 68000 still copies: the blitter holds the CPU off,
  and the YM's samples come late and sound rough. `fb_set_copy_mode()` picks either; the
  blitter on a Mega ST gives an app without sound about 3 ms more.
- The ST reports whether it has a blitter (`st_session_features()`).

### Mouse and joysticks

- Apps get the mouse and both joysticks next to the keyboard, decoded on the RP: pick an
  input mode with `ikbd_set_input_mode()` (keyboard only, the default; mouse; mouse and
  joystick 1; two joysticks) and read `ikbd_read_mouse()` / `ikbd_read_joystick()` once a
  frame. Clicks and fire presses shorter than a frame are never missed. The mode survives an
  ST reset and a keyboard unplugged and plugged back in; keys held when it went away are
  released.
- The RP now sends the IKBD its commands: the ST passes on whatever the RP puts in the
  cartridge window (`ikbd_send_commands()` for other settings). At boot the ST no longer
  switches the mouse and joysticks off itself.
- Bytes lost between the keyboard and the app are detected (the ST reports how many it read
  every frame) and never turn mouse data into keys.
- A new menu entry, the input test, shows the mouse, both joysticks, the keys and the
  counters of the input path.
- Every IKBD byte costs the ST an interrupt. With the full-screen blit and the sound, a mouse
  moved fast makes the frame rate dip to 30-40 a second; the sound stays clean.
  The ST's stopwatch (`TIME_STUDY` in `userfw.s`) measures how much of each frame the ST has left.
- The release of keypad Enter is no longer dropped.

### For developers

- `tools/dev/`: build, flash and verify the RP from the host through a Raspberry Pi Debug Probe,
  capture its debug console, read its counters and heap while it runs, grab the framebuffer as a
  PNG (what the ST shows, one frame or two consecutive ones), press SELECT, and explain a crash
  or halt it for a postmortem. In debug builds a mailbox lets the host type on the ST's keyboard
  and send the app commands (`devhooks.h`), and `swd.py ikbd-log` records the keyboard's byte
  stream. `tools/dev/README.md` describes them.
- Host tests: `make -C tests/host test` checks the pure logic on the host, and CI runs it on
  every pull request: the blits' clipping, the framebuffer layout from the chunky buffer to
  the ST's screen, the agreement of the ST's and the RP's copies of every shared constant, the
  sample converter, the audio slices, the DMA sound output and the IKBD decoder.
- The cartridge window's layout lives in one m68k include, `inc/sidecart_layout.s`, which
  `main.s` and `userfw.s` share; `userfw.s` no longer repeats its addresses.

## v1.0.0beta (2026-06-04)

First release of md-framebuffer-template.
