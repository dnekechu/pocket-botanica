/*===============================================================================
 * POCKET BOTANICA - MUSIC LAB
 *
 * A minimal playground ROM for auditioning music tracks before they are
 * integrated into the game. Every .it listed in AUDIOFILES (Makefile) becomes
 * one module in the soundbank; A/B switch between tracks at runtime via
 * spcLoad(). Use it to compare instruments, waveforms, envelopes, tempos and
 * whole songs back-to-back in one emulator session.
 *
 * Boot order mirrors game/src/main.c: spcBoot() clears NMITIMEN (disabling
 * NMI), so it must run BEFORE setMode(), which re-enables NMI + auto-joypad.
 * Calling spcBoot() again later would hang WaitForVBlank().
 *===============================================================================*/
#include <snes.h>
#include "soundbank.h"

extern char SOUNDBANK__;

/* ---- track table: keep in sync with AUDIOFILES in the Makefile ---- */
static const u16 track_mods[] = { MOD_POCKET_BOTANICA_GARDEN, MOD_DAWN_FLUTE, MOD_POLLEN };
static const char *track_names[] = {
    "Garden Within",
    "First Light (flute)",
    "Pollen Resur. (original)",
};
#define NTRACKS ((u8)(sizeof(track_mods) / sizeof(track_mods[0])))

static u8 cur_track = 0;

static void draw_screen(void)
{
    u8 i;
    u16 *map = (u16 *)scr_txt_font_map;
    u16 n = 0x800 / 2;

    /* consoleDrawText() overwrites from the given column but never clears the
     * line, so a stale '>' marker or trailing characters from the previous
     * track list would linger when the selector moves. Wipe the RAM tilemap
     * first (same trick the game's text_overlay() uses). consoleDrawText()
     * below re-sets scr_txt_dirty, and consoleVblank DMAs the fresh map to
     * VRAM (0x5800) on the next vblank. */
    while (n != 0) { *map++ = 0; n--; }

    consoleDrawText(4, 1,  "POCKET BOTANICA");
    consoleDrawText(4, 2,  "MUSIC LAB");
    consoleDrawText(2, 4,  "--------------------------");

    for (i = 0; i < NTRACKS; i++) {
        if (i == cur_track)
            consoleDrawText(1, 6 + i * 2, "> [%d] %s", i, track_names[i]);
        else
            consoleDrawText(3, 6 + i * 2, "  [%d] %s", i, track_names[i]);
    }

    consoleDrawText(2, 14, "A: next track");
    consoleDrawText(2, 15, "B: prev track");
    consoleDrawText(2, 17, "(loading takes a moment)");
    /* No consoleUpdate() here: it DMAs the tilemap to a hard-coded VRAM
     * 0x0800 and clears scr_txt_dirty, which would starve the consoleVblank
     * NMI -- the thing that actually refreshes our visible map at 0x5800.
     * consoleDrawText() already marked the map dirty; the next vblank NMI
     * DMAs it to txt_vram_bg (0x5800, set via consoleSetTextMapPtr). */
}

static void load_track(u8 idx)
{
    cur_track = idx % NTRACKS;

    /* pvsneslib's spcLoad/spcFlush do a word-by-word APU handshake with the
     * SPC, and every library sample runs them with NMI disabled (spcBoot()
     * clears NMITIMEN and nothing re-enables it until setMode()). Running the
     * transfer with NMI live corrupts the driver, so: NMI off for the whole
     * load. Write the exact 8-bit value (bit 0 = auto-joypad stays on) —
     * never a read-modify-write: TCC compiles &= on a vuint8 into a 16-bit
     * LDA.L/STA.L pair that also touches WRIO ($4201). Reading REG_RDNMI
     * (0x4210) first clears a pending NMI flag — the same trick nmiSet()
     * uses — so a stale flag can't fire the instant we re-enable. */
    (void)REG_RDNMI;
    REG_NMITIMEN = INT_JOYPAD_ENABLE;         /* NMI off */

    spcLoad(track_mods[cur_track]);   /* may take some time to execute */
    spcPlay(0);
    spcSetModuleVolume(100);
    /* NOTE: do NOT call spcFlush() here. pvsneslib's spcFlush routes a
     * non-empty FIFO through spcFlush1's `jsr spcProcessMessages`, but
     * spcProcessMessages' epilogue is PLB/PLP/RTL -- balanced ONLY when it
     * is entered by branch from spcProcess() (which shares its PHP/PHB
     * prologue). Reached via JSR it pops the JSR return address plus
     * spcFlush's own bank/status bytes and RTLs to garbage -> stack
     * corruption -> BRK storm at boot. The main loop's spcProcess() drains
     * the queued CMD_PLAY/CMD_VOLUME safely on the next frame (this is
     * exactly what game/src/main.c does -- it never calls spcFlush). */

    REG_NMITIMEN = INT_VBLENABLE | INT_JOYPAD_ENABLE;   /* NMI back on */

    draw_screen();
}

int main(void)
{
    u8 a_held = 0, b_held = 0;

    /* Console init: clears VRAM, inits OAM, hooks consoleVblank NMI. */
    consoleInit();

    /* SPC driver before setMode (see header comment). */
    spcBoot();
    spcSetBank(&SOUNDBANK__);

    /* Text UI with the library's built-in font, bound to the same VRAM
     * layout the game uses (font tiles 0x5000, visible text map 0x5800).
     * Order matters:
     *  - consoleSetTextGfxPtr: where consoleInitDefaultText DMAs the font.
     *  - consoleSetTextMapPtr: where the consoleVblank NMI DMAs the RAM
     *    tilemap (scr_txt_font_map) each frame consoleDrawText marks it
     *    dirty. The hardware BG1 map pointer (bgSetMapPtr below) must match.
     *  - consoleInitDefaultText also force-blanks the screen; the final
     *    setScreenOn() restores it once every upload is done. */
    consoleSetTextGfxPtr(0x5000);
    consoleSetTextMapPtr(0x5800);
    consoleInitDefaultText(0);

    /* Hardware BG setup. setMode writes REG_BGMODE, which carries the BMV
     * tilemap-base bits, so bgSetGfxPtr/bgSetMapPtr MUST run AFTER it or
     * their pointers are wiped. BG1 is the text layer -- never disable it
     * (only BG3, index 2). setMode also re-enables the NMI + auto-joypad
     * that spcBoot() disabled. */
    setMode(BG_MODE1, 0);
    bgSetGfxPtr(0, 0x5000);               /* BG1 font tiles */
    bgSetMapPtr(0, 0x5800, SC_32x32);     /* BG1 text map   */
    bgSetDisable(2);                      /* BG3 off; BG1+BG2+OBJ on */
    setScreenOn();

    load_track(0);

    while (1)
    {
        u16 pads = padsCurrent(0);

        /* edge-detect so holding A doesn't rapid-fire track loads */
        if (pads & KEY_A) {
            if (!a_held) { a_held = 1; load_track(cur_track + 1); }
        } else {
            a_held = 0;
        }

        if (pads & KEY_B) {
            if (!b_held) { b_held = 1; load_track(cur_track + NTRACKS - 1); }
        } else {
            b_held = 0;
        }

        spcProcess();                 /* MUST run every frame */
        WaitForVBlank();
    }
    return 0;
}