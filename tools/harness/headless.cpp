/***********************************************************************************
  Headless frontend for Snes9x 1.53 (pocket-botanica test harness).

  Emulates a fixed number of frames with no display/sound, then dumps the
  last rendered framebuffer (16bpp RGB555, SNES resolution) to a raw file.
  The raw file is converted to PNG offline with Python/PIL.

  Build:  g++ -O2 -std=c++11 -I. -Iapu -Ifilter headless.cpp <core objects> -lm
 ***********************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "snes9x.h"
#include "memmap.h"
#include "dma.h"
#include "apu/apu.h"
#include "gfx.h"
#include "snapshot.h"
#include "controls.h"
#include "cheats.h"
#include "movie.h"
#include "logger.h"
#include "display.h"
#include "conffile.h"

static char		base_dir[4096];
static char		rom_filename[4096];
static int		target_frames = 900;

/* Input injection (optional 4th CLI arg: script file).
 * Line format:  <frame> [BUTTON ...] [DUMP=<path>]
 *   BUTTON  sets the injected button mask (replaces previous; unlisted = released)
 *   DUMP=   dump the most recent framebuffer to <path> at that frame
 * Lines starting with '#' are comments. */
uint16 g_headless_buttons = 0;

#define MAX_SCRIPT_EVENTS 512
static int	script_frame[MAX_SCRIPT_EVENTS];
static uint16 script_mask[MAX_SCRIPT_EVENTS];
static char	script_dump[MAX_SCRIPT_EVENTS][512];
static int	script_count = 0;

static int parse_button (const char *s, int len)
{
	char tmp[16];
	if (len <= 0 || len >= (int) sizeof(tmp)) return 0;
	memcpy(tmp, s, len);
	tmp[len] = 0;
	if (!strcasecmp(tmp, "A"))      return SNES_A_MASK;
	if (!strcasecmp(tmp, "B"))      return SNES_B_MASK;
	if (!strcasecmp(tmp, "X"))      return SNES_X_MASK;
	if (!strcasecmp(tmp, "Y"))      return SNES_Y_MASK;
	if (!strcasecmp(tmp, "L"))      return SNES_TR_MASK;
	if (!strcasecmp(tmp, "R"))      return SNES_TL_MASK;
	if (!strcasecmp(tmp, "START"))  return SNES_START_MASK;
	if (!strcasecmp(tmp, "SELECT")) return SNES_SELECT_MASK;
	if (!strcasecmp(tmp, "UP"))     return SNES_UP_MASK;
	if (!strcasecmp(tmp, "DOWN"))   return SNES_DOWN_MASK;
	if (!strcasecmp(tmp, "LEFT"))   return SNES_LEFT_MASK;
	if (!strcasecmp(tmp, "RIGHT"))  return SNES_RIGHT_MASK;
	fprintf(stderr, "unknown button token '%s'\n", tmp);
	return 0;
}

static void load_input_script (const char *path)
{
	FILE *fp = fopen(path, "r");
	if (!fp)
	{
		fprintf(stderr, "cannot open input script %s\n", path);
		return;
	}
	char line[1024];
	while (fgets(line, sizeof(line), fp) && script_count < MAX_SCRIPT_EVENTS)
	{
		char *p = line;
		while (*p == ' ' || *p == '\t') p++;
		if (*p == '\0' || *p == '\n' || *p == '#') continue;

		int frame = atoi(p);
		while (*p >= '0' && *p <= '9') p++;
		uint16 mask = 0;
		char dump[512] = "";

		while (*p && *p != '\n')
		{
			while (*p == ' ' || *p == '\t') p++;
			if (*p == '\0' || *p == '\n') break;

			char *tok = p;
			char *sp = strchr(p, ' ');
			char *nl = strchr(p, '\n');
			int len;
			if (sp && (!nl || sp < nl)) { len = sp - p; p = sp + 1; }
			else if (nl)               { len = nl - p; p = nl + 1; }
			else                        { len = strlen(p); p += len; }

			if (strncasecmp(tok, "DUMP=", 5) == 0)
			{
				int dlen = len - 5;
				if (dlen >= 0 && dlen < (int) sizeof(dump))
				{
					memcpy(dump, tok + 5, dlen);
					dump[dlen] = 0;
				}
			}
			else
			{
				mask |= (uint16) parse_button(tok, len);
			}
		}

		script_frame[script_count] = frame;
		script_mask[script_count] = mask;
		strcpy(script_dump[script_count], dump);
		script_count++;
	}
	fclose(fp);
	fprintf(stderr, "loaded %d input script event(s) from %s\n", script_count, path);
}

static uint16	*captured = NULL;
static int		captured_w = 0, captured_h = 0;
int			g_snes9x_dbg_one_shot = 0;
int			g_snes9x_dbg_text1 = 0;
static int		frame_count = 0;
/* PB_AUDIO=<path.wav>: capture SPC output (16-bit stereo 32 kHz) to a WAV
 * instead of muting. The resampler is drained once per frame after
 * S9xMainLoop(); the RIFF/data sizes are patched in at exit. */
static FILE		*audio_wav = NULL;
static long		audio_pcm_bytes = 0;
unsigned long	S9xTraceFrame = 0;	/* synced with frame_count for ppu.cpp/dma.cpp traces */
extern unsigned long long g_s9x_op_count;	/* defined in cpuexec.cpp */
extern unsigned long long g_s9x_fn[8];
extern unsigned long long g_s9x_nmi_idle;
extern unsigned long long g_s9x_nmi_cv;
struct s9x_trace_ent { unsigned long long v; };  /* 8 B/entry, matches the fwrite below */
extern s9x_trace_ent g_s9x_trace[];
extern unsigned long long g_s9x_trace_idx;
extern unsigned int g_s9x_trace_frame;
extern int g_s9x_trace_on;
/* PC histograms (work-frame vs idle-frame), defined here, used in cpuexec.cpp */
unsigned long g_s9x_hist_work[131072];
unsigned long g_s9x_hist_idle[131072];
extern unsigned long *g_s9x_hist;

/* --- clean-build stubs -----------------------------------------------------
 * The perf-investigation counters above were defined by patches to
 * cpuexec.cpp/ppu.cpp/dma.cpp made during the 60 Hz renderer work; those
 * patches were never vendored (the core is stock 1.53 per README). The
 * weak definitions below let this frontend link against the UNPATCHED
 * core: every trace env var (OPS/TRACE/TRACER/REGTRACE) then reads inert
 * zeros instead of crashing at link time. If a patched core IS linked,
 * its strong definitions win and the instrumentation works as before. */
__attribute__((weak)) unsigned long long g_s9x_op_count = 0;
__attribute__((weak)) unsigned long long g_s9x_fn[8] = { 0 };
__attribute__((weak)) unsigned long long g_s9x_nmi_idle = 0;
__attribute__((weak)) unsigned long long g_s9x_nmi_cv = 0;
__attribute__((weak)) s9x_trace_ent g_s9x_trace[1 << 20] = { { 0 } };
__attribute__((weak)) unsigned long long g_s9x_trace_idx = 0;
__attribute__((weak)) unsigned int g_s9x_trace_frame = 0;
__attribute__((weak)) int g_s9x_trace_on = 0;
__attribute__((weak)) unsigned long *g_s9x_hist = NULL;
/* -------------------------------------------------------------------------- */

/* ------------------------------------------------------------------ */
/* File / directory helpers                                            */
/* ------------------------------------------------------------------ */

const char * S9xGetDirectory (enum s9x_getdirtype type)
{
	return base_dir;
}

const char * S9xGetFilename (const char *fname, enum s9x_getdirtype type)
{
	static char buf[4096];
	snprintf(buf, sizeof(buf), "%s/%s", base_dir, fname ? fname : "");
	return buf;
}

const char * S9xGetFilenameInc (const char *fname, enum s9x_getdirtype type)
{
	static char buf[4096];
	snprintf(buf, sizeof(buf), "%s/%s", base_dir, fname ? fname : "");
	return buf;
}

const char * S9xChooseFilename (bool8 load)
{
	return NULL;
}

const char * S9xBasename (const char *path)
{
	const char *s = strrchr(path, '/');
	return s ? s + 1 : path;
}

const char * S9xStringInput (const char *message)
{
	return NULL;
}

const char * S9xSelectFilename (const char *def, const char *dir1, const char *ext1, const char *title)
{
	return NULL;
}

bool8 S9xOpenSnapshotFile (const char *path, bool8 write, STREAM *fp)
{
	*fp = fopen(path, write ? "wb" : "rb");
	return *fp ? TRUE : FALSE;
}

void S9xCloseSnapshotFile (STREAM fp)
{
	if (fp)
		fclose(fp);
}

void S9xMessage (int type, int number, const char *message)
{
	if (message)
		fprintf(stderr, "[s9x type=%d num=%d] %s\n", type, number, message);
}

/* ------------------------------------------------------------------ */
/* Display                                                             */
/* ------------------------------------------------------------------ */

void S9xPutImage (int width, int height)
{
	if (width <= 0 || height <= 0)
		return;

	if (!captured || captured_w < width || captured_h < height)
	{
		free(captured);
		captured_w = width;
		captured_h = height;
		captured = (uint16 *) malloc((size_t) width * height * sizeof(uint16));
	}

	/* GFX.Pitch is in BYTES (2 per 16bpp pixel) */
	for (int y = 0; y < height; y++)
		memcpy(captured + (size_t) y * captured_w,
		       GFX.Screen + (size_t) y * (GFX.Pitch >> 1),
		       (size_t) width * sizeof(uint16));

	frame_count++;
	S9xTraceFrame++;

	/* E5: VRAM + OAM + CGRAM + ScreenColors + framebuffer snapshot at render
	 * time. Snapshot frames: comma-separated list in PB_E5_FRAMES, default
	 * "45,60,85". The .fb dump uses the same raw format as the scene-script
	 * DUMP= files, so screen pixels and VRAM/OAM are perfectly correlated. */
	{
		static int snap_frames[32];
		static int snap_nframes = 0;
		static int snap_init = 0;
		if (!snap_init)
		{
			snap_init = 1;
			const char *env = getenv("PB_E5_FRAMES");
			if (!env)
				env = "45,60,85";
			const char *p = env;
			while (*p && snap_nframes < 32)
			{
				snap_frames[snap_nframes++] = (int) strtol(p, (char **) &p, 10);
				if (*p == ',')
					p++;
			}
		}
		for (int i = 0; i < snap_nframes; i++)
		{
			if (snap_frames[i] != frame_count)
				continue;
			char pv[64];
			FILE *pf;

			snprintf(pv, sizeof(pv), "/tmp/opencode/pv_%03d.raw", frame_count);
			pf = fopen(pv, "wb");
			if (pf) { fwrite(Memory.VRAM, 1, 0x10000, pf); fclose(pf); }

			snprintf(pv, sizeof(pv), "/tmp/opencode/pv_%03d.oa", frame_count);
			pf = fopen(pv, "wb");
			if (pf) { fwrite(PPU.OAMData, 1, 512, pf); fclose(pf); }

			snprintf(pv, sizeof(pv), "/tmp/opencode/pv_%03d.cg", frame_count);
			pf = fopen(pv, "wb");
			if (pf) { fwrite(PPU.CGDATA, 2, 256, pf); fclose(pf); }

			snprintf(pv, sizeof(pv), "/tmp/opencode/pv_%03d.sc", frame_count);
			pf = fopen(pv, "wb");
			if (pf) { fwrite(IPPU.ScreenColors, 2, 256, pf); fclose(pf); }

			snprintf(pv, sizeof(pv), "/tmp/opencode/pv_%03d.fb", frame_count);
			pf = fopen(pv, "wb");
			if (pf) { fwrite(captured, 2, (size_t) captured_w * captured_h, pf); fclose(pf); }
		}
	}

	/* #30: DSP voice state dump (voice 0 vs voice 1, etc.). Frames: PB_DSP_FRAMES
	 * (comma-separated). Prints voll/volr/pitchl/pitchh/srcn/adsr0/adsr1/gain
	 * plus the DSP's internal envelope level (dsp_envx_value) per voice. */
	{
		static int dsp_frames[32];
		static int dsp_nframes = 0;
		static int dsp_init = 0;
		if (!dsp_init)
		{
			dsp_init = 1;
			const char *env = getenv("PB_DSP_FRAMES");
			if (env)
			{
				const char *p = env;
				while (*p && dsp_nframes < 32)
				{
					dsp_frames[dsp_nframes++] = (int) strtol(p, (char **) &p, 10);
					if (*p == ',')
						p++;
				}
			}
		}
		for (int i = 0; i < dsp_nframes; i++)
		{
			if (dsp_frames[i] != frame_count)
				continue;
			fprintf(stderr, "PB_DSP frame %d:\n", frame_count);
			for (int v = 0; v < 8; v++)
			{
				fprintf(stderr,
					"  voice %d: voll=%3d volr=%3d pitch=%04X srcn=%2d adsr0=%02X adsr1=%02X gain=%02X envx=%3d outx=%02X\n",
					v,
					spc_core->dsp_reg_value(v, 0x00),
					spc_core->dsp_reg_value(v, 0x01),
					(spc_core->dsp_reg_value(v, 0x03) << 8) | spc_core->dsp_reg_value(v, 0x02),
					spc_core->dsp_reg_value(v, 0x04),
					spc_core->dsp_reg_value(v, 0x05),
					spc_core->dsp_reg_value(v, 0x06),
					spc_core->dsp_reg_value(v, 0x07),
					spc_core->dsp_envx_value(v),
					spc_core->dsp_reg_value(v, 0x09));
			}
		}
	}
}

void S9xDeinitDisplay (void) {}
void S9xTextMode (void) {}
void S9xGraphicsMode (void) {}
void S9xSetPalette (void) {}
void S9xToggleSoundChannel (int c) {}
void S9xSetTitle (const char *string) {}

/* Display refresh hooks (gfx.cpp) */
bool8 S9xInitUpdate (void) { return TRUE; }
bool8 S9xDeinitUpdate (int width, int height) { S9xPutImage(width, height); return TRUE; }
bool8 S9xContinueUpdate (int width, int height) { return TRUE; }

void S9xSyncSpeed (void)
{
	if (Settings.SoundSync)
		while (!S9xSyncSound())
			usleep(0);
}

void S9xAutoSaveSRAM (void)
{
	Memory.SaveSRAM(S9xGetFilename(".srm", SRAM_DIR));
}

const char * S9xChooseMovieFilename (bool8 read_only)
{
	return NULL;
}

void S9xParsePortConfig (ConfigFile &conf, int pass) {}

void S9xExit (void)
{
	S9xMovieShutdown();
	S9xSetSoundMute(TRUE);
	Settings.StopEmulation = TRUE;
	Memory.SaveSRAM(S9xGetFilename(".srm", SRAM_DIR));
	S9xSaveCheatFile(S9xGetFilename(".cht", CHEAT_DIR));
	S9xResetSaveTimer(FALSE);
}

/* Path utilities (ported from unix/unix.cpp) */
void _splitpath (const char *path, char *drive, char *dir, char *fname, char *ext)
{
	*drive = 0;

	const char *slash = strrchr(path, SLASH_CHAR),
	           *dot   = strrchr(path, '.');

	if (dot && slash && dot < slash)
		dot = NULL;

	if (!slash)
	{
		*dir = 0;
		strcpy(fname, path);
		if (dot)
		{
			fname[dot - path] = 0;
			strcpy(ext, dot + 1);
		}
		else
			*ext = 0;
	}
	else
	{
		strcpy(dir, path);
		dir[slash - path] = 0;
		strcpy(fname, slash + 1);
		if (dot)
		{
			fname[dot - slash - 1] = 0;
			strcpy(ext, dot + 1);
		}
		else
			*ext = 0;
	}
}

void _makepath (char *path, const char *drive, const char *dir, const char *fname, const char *ext)
{
	if (dir && *dir)
	{
		strcpy(path, dir);
		strcat(path, SLASH_STR);
	}
	else
		*path = 0;

	strcat(path, fname);

	if (ext && *ext)
	{
		strcat(path, ".");
		strcat(path, ext);
	}
}
void S9xProcessEvents (bool8 block) {}
void S9xInitInputDevices (void) {}

/* ------------------------------------------------------------------ */
/* Command-line (unused - the ROM path is passed to main directly)     */
/* ------------------------------------------------------------------ */

void S9xExtraUsage (void) {}
void S9xParseArg (char **argv, int &i, int argc) {}
void S9xExtraDisplayUsage (void) {}
void S9xParseDisplayArg (char **argv, int &i, int argc) {}

/* ------------------------------------------------------------------ */
/* Sound (disabled)                                                    */
/* ------------------------------------------------------------------ */

bool8 S9xOpenSoundDevice (void)
{
	return FALSE;
}

/* ------------------------------------------------------------------ */
/* Controls (no input)                                                 */
/* ------------------------------------------------------------------ */

bool S9xPollButton (uint32 id, bool *pressed)
{
	*pressed = false;
	return true;
}

bool S9xPollAxis (uint32 id, int16 *value)
{
	*value = 0;
	return true;
}

bool S9xPollPointer (uint32 id, int16 *x, int16 *y)
{
	*x = 160;
	*y = 100;
	return true;
}

void S9xHandlePortCommand (s9xcommand_t cmd, int16 data1, int16 data2) {}
void S9xHandleDisplayCommand (s9xcommand_t cmd, int16 data1, int16 data2) {}

char * S9xGetDisplayCommandName (s9xcommand_t cmd) { return (char *) ""; }
char * S9xGetPortCommandName (s9xcommand_t cmd) { return (char *) ""; }

bool S9xMapDisplayInput (const char *n, s9xcommand_t *cmd) { return false; }
bool8 S9xMapInput (const char *name, s9xcommand_t *cmd) { return FALSE; }
s9xcommand_t S9xGetPortCommandT (const char *name) { return s9xcommand_t(); }

void S9xSetupDefaultKeymap (void) {}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

/* Ported from unix/unix.cpp: set up controllers based on NSRT header. */
static void NSRTControllerSetup (void)
{
	if (!strncmp((const char *) Memory.NSRTHeader + 24, "NSRT", 4))
	{
		S9xSetController(0, CTL_JOYPAD, 0, 0, 0, 0);
		S9xSetController(1, CTL_JOYPAD, 1, 0, 0, 0);

		switch (Memory.NSRTHeader[29])
		{
			case 0x00:
				break;
			case 0x10:
				S9xSetController(0, CTL_MOUSE, 0, 0, 0, 0);
				break;
			case 0x01:
				S9xSetController(1, CTL_MOUSE, 1, 0, 0, 0);
				break;
			case 0x11:
				S9xSetController(0, CTL_MOUSE, 0, 0, 0, 0);
				S9xSetController(1, CTL_MOUSE, 1, 0, 0, 0);
				break;
		}
	}
}

static void dump_raw (const char *path)
{
	FILE *fp = fopen(path, "wb");
	if (!fp)
	{
		fprintf(stderr, "cannot open %s for writing\n", path);
		return;
	}
	/* header: W H (4 bytes each, little-endian) then RGB555 rows */
	uint32 w = captured_w, h = captured_h;
	fwrite(&w, 4, 1, fp);
	fwrite(&h, 4, 1, fp);
	fwrite(captured, sizeof(uint16), (size_t) captured_w * captured_h, fp);
	fclose(fp);
	fprintf(stderr, "wrote %s (%dx%d)\n", path, captured_w, captured_h);
}

/* Extra state dump (debug): <path>.vram (64K), <path>.cgram (512B) */
static void dump_state (const char *path)
{
	char p[600];
	FILE *fp;

	snprintf(p, sizeof(p), "%s.vram", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(Memory.VRAM, 1, 0x10000, fp); fclose(fp); }

	snprintf(p, sizeof(p), "%s.cgram", path);
	fp = fopen(p, "wb");
	if (fp)
	{
		for (int i = 0; i < 256; i++)
		{
			uint16 v = PPU.CGDATA[i];
			fwrite(&v, 2, 1, fp);
		}
		fclose(fp);
	}

	/* E3: WRAM source buffer (bank 7E) around the text map scratch area */
	snprintf(p, sizeof(p), "%s.wram", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(&Memory.RAM[0x0000], 1, 0xA000, fp); fclose(fp); }

	/* E3: live DMA channel state (FillRAM has no $43xx mirror in this fork) */
	{
		int ch;
		for (ch = 0; ch < 8; ch++)
			fprintf(stderr,
			    "[dma] ch%d mode=%02X dst=%02X cnt=%04X src=%04X bank=%02X %s%s ind=%d do=%d\n",
			    ch, (unsigned) DMA[ch].TransferMode, (unsigned) DMA[ch].BAddress,
			    (unsigned) DMA[ch].TransferBytes, (unsigned) DMA[ch].AAddress,
			    (unsigned) DMA[ch].ABank,
			    DMA[ch].AAddressFixed ? "fix" : (DMA[ch].AAddressDecrement ? "dec" : "inc"),
			    DMA[ch].ReverseTransfer ? "ppu2cpu" : "",
			    (int) DMA[ch].HDMAIndirectAddressing, (int) DMA[ch].DoTransfer);
	}

	/* E1: raw register mirror ($38-3F color math, $2100-213F PPU,
	 * $4200-421F CPU I/O (NMITIMEN/HDMA enable+table), $4300-437F DMA
	 * channels). Fixed order/offsets for ctl-vs-cur diffing. */
	snprintf(p, sizeof(p), "%s.regs", path);
	fp = fopen(p, "wb");
	if (fp)
	{
		static const unsigned rng[][2] = {
			{ 0x0038, 8 }, { 0x2100, 64 }, { 0x4200, 32 }, { 0x4300, 128 }
		};
		unsigned k;
		for (k = 0; k < 4; k++)
			fwrite(&Memory.FillRAM[rng[k][0]], 1, rng[k][1], fp);
		fclose(fp);
	}

	/* E5: OAM contents + $2140-217F registers (state not covered by .regs) */
	snprintf(p, sizeof(p), "%s.oam", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(PPU.OAMData, 1, sizeof(PPU.OAMData), fp); fclose(fp); }

	snprintf(p, sizeof(p), "%s.regs2", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(&Memory.FillRAM[0x2140], 1, 64, fp); fclose(fp); }

	/* E5: full PPU/IPPU struct dump (renderer's true state) */
	snprintf(p, sizeof(p), "%s.ppu", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(&PPU, 1, sizeof(PPU), fp); fclose(fp); }

	snprintf(p, sizeof(p), "%s.ippu", path);
	fp = fopen(p, "wb");
	if (fp) { fwrite(&IPPU, 1, sizeof(IPPU), fp); fclose(fp); }

	snprintf(p, sizeof(p), "%s.dsp", path);
	fp = fopen(p, "wb");
	if (fp)
	{
		for (int v = 0; v < 8; v++)
			for (int r = 0; r < 10; r++)
				fputc(spc_core->dsp_reg_value(v, r), fp);
		fclose(fp);
	}
	fprintf(stderr, "[dsp] v0 vol=%d/%d pitch=%d src=%d envx=%d outx=%d | 2140=%02X %02X %02X %02X\n",
	        spc_core->dsp_reg_value(0, 0), spc_core->dsp_reg_value(0, 1),
	        spc_core->dsp_reg_value(0, 2) | (spc_core->dsp_reg_value(0, 3) << 8),
	        spc_core->dsp_reg_value(0, 4), spc_core->dsp_reg_value(0, 8),
	        spc_core->dsp_reg_value(0, 9),
	        (unsigned) Memory.FillRAM[0x2140], (unsigned) Memory.FillRAM[0x2141],
	        (unsigned) Memory.FillRAM[0x2142], (unsigned) Memory.FillRAM[0x2143]);

	fprintf(stderr,
	        "[state] PC=%06X wait=%d bgmode=%d bright=%02X blank=%d BG0 map=%04X chr=%04X BG1 map=%04X chr=%04X objbase=%04X\n",
	        (unsigned) Registers.PBPC, (int) CPU.WaitingForInterrupt,
	        (int) PPU.BGMode, (unsigned) PPU.Brightness, (int) PPU.ForcedBlanking,
	        (unsigned) PPU.BG[0].NameBase, (unsigned) PPU.BG[0].SCBase,
	        (unsigned) PPU.BG[1].NameBase, (unsigned) PPU.BG[1].SCBase,
	        (unsigned) PPU.OBJNameBase);
}

/* ------------------------------------------------------------------ */
/* Framebuffer (mirrors unix/x11.cpp InitGUI)                          */
/* ------------------------------------------------------------------ */

static uint8 *snes_buffer = NULL;

void S9xInitDisplay (int argc, char **argv)
{
	GFX.Pitch = SNES_WIDTH * 2 * 2;
	snes_buffer = (uint8 *) calloc(GFX.Pitch * ((SNES_HEIGHT_EXTENDED + 4) * 2), 1);
	if (!snes_buffer)
	{
		fprintf(stderr, "framebuffer alloc failed\n");
		exit(1);
	}
	GFX.Screen = (uint16 *) (snes_buffer + (GFX.Pitch * 2 * 2));

	S9xGraphicsInit();
}

int main (int argc, char **argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: %s <rom.sfc> <frames> <out.raw>\n", argv[0]);
		return 1;
	}

	strncpy(rom_filename, argv[1], sizeof(rom_filename) - 1);
	target_frames = atoi(argv[2]);
	if (target_frames <= 0)
		target_frames = 900;

	char *out_path = argv[3];

	if (argc > 4)
		load_input_script(argv[4]);

	const char *dir = getenv("HOME");
	snprintf(base_dir, sizeof(base_dir), "%s/.snes9x-headless", dir ? dir : "/tmp");
	mkdir(base_dir, 0755);

	/* Same defaults the unix frontend sets (minus input devices). */
	ZeroMemory(&Settings, sizeof(Settings));
	Settings.MouseMaster = TRUE;
	Settings.SuperScopeMaster = TRUE;
	Settings.JustifierMaster = TRUE;
	Settings.MultiPlayer5Master = TRUE;
	Settings.FrameTimePAL = 20000;
	Settings.FrameTimeNTSC = 16667;
	Settings.SixteenBitSound = TRUE;
	Settings.Stereo = TRUE;
	Settings.SoundPlaybackRate = 32000;
	Settings.SoundInputRate = 32000;
	Settings.SupportHiRes = TRUE;
	Settings.Transparency = TRUE;
	Settings.AutoDisplayMessages = FALSE;
	Settings.InitialInfoStringTimeout = 120;
	Settings.HDMATimingHack = 100;
	Settings.BlockInvalidVRAMAccessMaster = getenv("ALLOW_INVALID_VRAM") ? FALSE : TRUE;
	Settings.WrongMovieStateProtection = TRUE;
	Settings.DumpStreamsMaxFrames = -1;
	Settings.StretchScreenshots = 1;
	Settings.SnapshotScreenshots = FALSE;
	Settings.SkipFrames = 0;
	Settings.TurboSkipFrames = 15;
	Settings.CartAName[0] = 0;
	Settings.CartBName[0] = 0;

	CPU.Flags = 0;

#ifdef GFX_MULTI_FORMAT
	S9xSetRenderPixelFormat(RGB555);
#endif
	S9xInitDisplay(argc, argv);

	if (!Memory.Init() || !S9xInitAPU())
	{
		fprintf(stderr, "memory init failure\n");
		return 1;
	}

	S9xInitSound(100, 0);
	S9xSetSoundMute(TRUE);

	/* PB_AUDIO=<path.wav>: capture the SPC mix to a WAV instead of muting. */
	{
		const char *audio_path = getenv("PB_AUDIO");
		if (audio_path && *audio_path)
		{
			/* S9xSetSoundMute(FALSE) would be overridden by the no-sound-device
			 * guard (!spc::sound_enabled -> Mute=TRUE), so set the flag direct. */
			Settings.Mute = FALSE;
			audio_wav = fopen(audio_path, "wb");
			if (!audio_wav)
			{
				fprintf(stderr, "cannot open PB_AUDIO file %s\n", audio_path);
				return 1;
			}
			unsigned char hdr[44];
			memset(hdr, 0, sizeof(hdr));
			memcpy(hdr, "RIFF", 4);
			memcpy(hdr + 8, "WAVEfmt ", 8);
			hdr[16] = 16;                         /* fmt chunk size */
			hdr[20] = 1;                          /* format: PCM */
			hdr[22] = 2;                          /* channels */
			hdr[24] = 0x00; hdr[25] = 0x7D;       /* 32000 Hz */
			hdr[28] = 0x00; hdr[29] = 0xF4; hdr[30] = 0x01; /* 128000 B/s */
			hdr[32] = 4;                          /* block align */
			hdr[34] = 16;                         /* bits */
			memcpy(hdr + 36, "data", 4);
			fwrite(hdr, 1, 44, audio_wav);
			fprintf(stderr, "audio capture -> %s\n", audio_path);
		}
	}

	if (!Memory.LoadROM(rom_filename))
	{
		fprintf(stderr, "Error opening the ROM file: %s\n", rom_filename);
		Memory.Deinit();
		S9xDeinitAPU();
		return 1;
	}

	fprintf(stderr, "ROM loaded: %s\n", Memory.ROMName);

	NSRTControllerSetup();
	Memory.LoadSRAM(S9xGetFilename(".srm", SRAM_DIR));
	S9xLoadCheatFile(S9xGetFilename(".cht", CHEAT_DIR));

	S9xGraphicsMode();
	S9xSetTitle("Pocket Botanica headless");

	for (int f = 0; f < target_frames && !Settings.StopEmulation; f++)
	{
		/* E6: font-format calibration — write a known 32-byte tile into the
		 * text-layer font area (tile 0 @ 0xA000) plus a gray-ramp palette,
		 * then let f=89 CACHEFLUSH force re-decode and the capture reveal
		 * the exact byte->pixel mapping. PASS=1: nibble order + byte roles
		 * within a row; PASS=2: which byte pair feeds which row. */
		if (f == 85 && getenv("PATCH_FONTTEST"))
		{
			int pass = atoi(getenv("PASS") ? getenv("PASS") : "1");
			for (int i = 0; i < 16; i++) {
				uint16 g = (uint16)((i << 10) | (i << 5) | i);
				PPU.CGDATA[i] = g;
				IPPU.ScreenColors[i] = g;
			}
			uint8 tile[32];
			memset(tile, 0, 32);
			if (pass == 1) {
				for (int r = 0; r < 8; r++) {
					tile[2*r]     = (uint8)((1 << 4) | 2);
					tile[2*r + 1] = (uint8)((3 << 4) | 4);
					tile[2*r + 16] = (uint8)((5 << 4) | 6);
					tile[2*r + 17] = (uint8)((7 << 4) | 8);
				}
			} else {
				for (int r = 0; r < 8; r++) {
					uint8 v = (uint8)(((r + 1) << 4) | (r + 1));
					tile[2*r] = tile[2*r + 1] = tile[2*r + 16] = tile[2*r + 17] = v;
				}
			}
			memcpy(Memory.VRAM + 0xA000, tile, 32);
			fprintf(stderr, "[fonttest] pass=%d tile @0xA000, ramp CGRAM 0-15\n", pass);
		}
		/* E5: at frame 89, optionally force tile-cache re-decode and/or
		 * scribble maps, to isolate stale-cache vs dead-fetch. */
		if (f == 89)
		{
			if (getenv("PATCH_TXT"))
				for (int i = 0; i < 0x400; i++)
					Memory.VRAM[0xB000 + i] = 0x01;
			if (getenv("PATCH_ART"))
				for (int i = 0; i < 0x400; i++)
					Memory.VRAM[0xD000 + i] = 0x01;
			if (getenv("CACHEFLUSH"))
			{
				memset(IPPU.TileCached[TILE_4BIT], 0, MAX_4BIT_TILES);
				memset(IPPU.TileCached[TILE_2BIT], 0, MAX_2BIT_TILES);
				memset(IPPU.TileCached[TILE_8BIT], 0, MAX_8BIT_TILES);
				memset(IPPU.TileCached[TILE_4BIT_EVEN], 0, MAX_4BIT_TILES);
				memset(IPPU.TileCached[TILE_4BIT_ODD], 0, MAX_4BIT_TILES);
				fprintf(stderr, "[cache] flushed tile flags\n");
			}
			if (getenv("PATCH_TILE0"))
			{
				memset(Memory.VRAM + 0x2000, 0xFF, 0x4000);
				extern int g_snes9x_dbg_one_shot;
				g_snes9x_dbg_one_shot = 1;
				fprintf(stderr, "[cache] art tiles 0x2000-0x5FFF = FF\n");
			}
			if (getenv("PATCH_FONTTEST"))
			{
				extern int g_snes9x_dbg_text1;
				g_snes9x_dbg_text1 = 1;   /* arm probes AFTER cache flush */
				fprintf(stderr, "[fonttest] probes armed\n");
			}
			fprintf(stderr, "[patch] txt=%d art=%d\n",
			    getenv("PATCH_TXT") != NULL, getenv("PATCH_ART") != NULL);
		}
		for (int e = 0; e < script_count; e++)
		{
			if (script_frame[e] == f)
			{
				/* DUMP-only events (mask 0 but a dump path present) must not
				 * clobber the held button mask: they share the frame slot with
				 * button events and would zero the press mid-frame. */
				if (script_mask[e] || !script_dump[e][0])
				{
					g_headless_buttons = script_mask[e];
					fprintf(stderr, "[hook] f=%d set mask=%04X\n", f, (unsigned)script_mask[e]);
				}
			}
		}
		unsigned long long op0 = g_s9x_op_count;
		g_s9x_trace_frame = (unsigned int)f;
		g_s9x_trace_on = getenv("TRACER") ? 1 : 0;
		/* HIST: classify this frame as work (main loop iterated) or idle
		 * (no iteration) by watching the iter probe cell at $7E:8008. */
		{
			unsigned int it = Memory.RAM[0x8008] | ((unsigned int)Memory.RAM[0x8009] << 8);
			static int have_prev = 0, prev_it = 0;
			if (!have_prev) { have_prev = 1; prev_it = (int)it; }
			g_s9x_hist = (it != (unsigned int)prev_it) ? g_s9x_hist_work : g_s9x_hist_idle;
			prev_it = (int)it;
		}
		S9xMainLoop();
		if (audio_wav)
		{
			/* Drain the resampler into the WAV. UNITS: S9xGetSampleCount()
			 * and the S9xMixSamples() count are both in 16-bit SHORTS
			 * (stereo frame = 2 shorts), matching the FMOD callback's
			 * len>>1 convention. dbuf is int16[32768] = 32768 shorts. */
			static int16_t dbuf[32768];
			int shorts = S9xGetSampleCount();
			if (shorts > 0)
			{
				if (shorts > 32768)
					shorts = 32768;
				if (S9xMixSamples((uint8_t *)dbuf, shorts))
				{
					fwrite(dbuf, 2, (size_t)shorts, audio_wav);
					audio_pcm_bytes += (long)shorts * 2;
				}
			}
		}
		if (getenv("NDBG"))
			fprintf(stderr, "NDBG f=%d nmi_idle=%llu nmi_cv=%llu wfi=%d ch0=%02X ch1=%02X\n",
			        f, g_s9x_nmi_idle, g_s9x_nmi_cv,
			        (int)CPU.WaitingForInterrupt,
			        (unsigned)Memory.FillRAM[0x4300], (unsigned)Memory.FillRAM[0x4308]);
		if (getenv("OPS"))
			fprintf(stderr, "OPS f=%d ops=%llu\n", f, g_s9x_op_count - op0);
		/* HANG-DBG: diagnose a CPU trapped in the empty interrupt stub (0x008421) */
		{
			static int hang_shown = 0;
			static int hang_count = 0;
			static int c6_shown = 0;
			static uint32 last_pc = 0;
			uint32 pc = Registers.PBPC;
			/* boot-time watcher: nmi_handler + NMITIMEN on selected frames */
			if (f == 22 || f == 23 || f == 24)
			{
				uint32 spw = Registers.S.W;
				int blk = (int)((spw >> 12) & 0xFFF);
				uint8 *stkM = Memory.Map[blk] + (spw & 0xFFF);
				uint8 *stkW = Memory.WriteMap[blk] + (spw & 0xFFF);
				fprintf(stderr,
				    "[NMI-DBG] f=%d PC=%06X SP.W=%04X blk=%03X Map=%p WMap=%p RAM=%p\n",
				    f, pc, spw, blk, (void *) Memory.Map[blk],
				    (void *) Memory.WriteMap[blk], (void *) Memory.RAM);
				fprintf(stderr, "  [STK] Map:");
				for (int i = 0; i < 12; i++)
					fprintf(stderr, " %02X", stkM[i]);
				fprintf(stderr, "\n  [STK] WMap:");
				for (int i = 0; i < 12; i++)
					fprintf(stderr, " %02X", stkW[i]);
				fprintf(stderr, "\n  [RAM] 00:");
				for (int i = 0; i < 8; i++)
					fprintf(stderr, " %02X", Memory.RAM[i]);
				fprintf(stderr, "  7F00:");
				for (int i = 0; i < 8; i++)
					fprintf(stderr, " %02X", Memory.RAM[0x7F00 + i]);
				fprintf(stderr, "\n");
			}
			/* XFER: first frame the PC leaves bank-0 code space */
			if ((pc & 0xFF0000) != 0 && (last_pc & 0xFF0000) == 0 && last_pc != 0)
			{
				fprintf(stderr,
				    "[XFER] f=%d %06X -> %06X  nmiZP=%02X 4200=%02X SP=%02X\n",
				    f, last_pc, pc, Memory.FillRAM[0x31],
				    Memory.FillRAM[0x4200], Registers.S.B.l);
				/* dump stack: 0x01C0-0x01FF (top of stack region) */
				for (int b = 0xC0; b < 0x100; b += 16)
				{
					fprintf(stderr, "  [STK] %02X:", b);
					for (int i = 0; i < 16; i++)
						fprintf(stderr, " %02X", Memory.RAM[0x0100 + b + i]);
					fprintf(stderr, "\n");
				}
			}
			last_pc = pc;
			if ((pc & 0xFF0000) >= 0xC00000 && !c6_shown)
			{
				c6_shown = 1;
				int blk = (int)((((pc >> 16) & 0xFF) << 4) | ((pc >> 12) & 0xF));
				uint8 *bp = Memory.Map[blk] + (pc & 0xFFF);
				fprintf(stderr, "[C6-DBG] f=%d PC=%06X blk=%04X:", f, pc, blk);
				for (int i = 0; i < 32; i++)
					fprintf(stderr, " %02X", bp[i]);
				fprintf(stderr, "\n");
			}
			if (Registers.PBPC == 0x008421)
			{
				hang_count++;
				if (!hang_shown)
				{
					hang_shown = 1;
					fprintf(stderr,
					    "[HANG-DBG] f=%d PC=%06X P=%02X SP=%04X NMI=%d IRQ=%d 4200=%02X\n",
					    f, (unsigned) Registers.PBPC, (unsigned) Registers.P.B.l,
					    (unsigned) Registers.S.B.l, (int) CPU.NMILine, (int) CPU.IRQLine,
					    (unsigned) Memory.FillRAM[0x4200]);
					for (int i = 0; i < 16; i++)
						fprintf(stderr, "  [HANG-DBG] sp%02X: %02X\n", i,
						    Memory.FillRAM[0x0100 + ((Registers.S.B.l + i) & 0xFF)]);
					for (int v = 0xFFC0; v < 0x10000; v += 2)
						fprintf(stderr, "  [HANG-DBG] vec%04X: %04X\n", v,
						    Memory.FillRAM[v] | (Memory.FillRAM[v + 1] << 8));
				}
			}
			else if (hang_count && f % 60 == 0)
			{
				fprintf(stderr, "[HANG-DBG] f=%d entries=%d PC=%06X\n",
				    f, hang_count, (unsigned) Registers.PBPC);
			}
		}
		if (getenv("OPS") && (f == 80 || f == 120 || f == 160 || f == 200))
			fprintf(stderr,
			    "FNCHK f=%d total=%llu panel=%llu commit=%llu dma=%llu "
			    "overlay=%llu memset=%llu title=%llu hub=%llu\n",
			    f, g_s9x_op_count, g_s9x_fn[0], g_s9x_fn[1],
			    g_s9x_fn[2], g_s9x_fn[3], g_s9x_fn[4], g_s9x_fn[5],
			    g_s9x_fn[6]);
		if (getenv("TRACE") && f < 700)
			fprintf(stderr, "f=%d PC=%06X wait=%d 4200=%02X inidisp=%02X\n",
			        f, (unsigned) Registers.PBPC, (int) CPU.WaitingForInterrupt,
			        (unsigned) Memory.FillRAM[0x4200], (unsigned) PPU.Brightness);
		for (int e = 0; e < script_count; e++)
		{
			if (script_frame[e] == f && script_dump[e][0])
			{
				dump_raw(script_dump[e]);
				dump_state(script_dump[e]);
			}
		}
		if (f % 300 == 0 && f > 0)
			fprintf(stderr, "...frame %d\n", f);
	}

	fprintf(stderr, "emulated %d frames, %d rendered\n", target_frames, frame_count);
	dump_raw(out_path);
	if (getenv("HIST"))
	{
		FILE *hf = fopen("/tmp/opencode/art/hist_work.bin", "wb");
		if (hf) { fwrite(g_s9x_hist_work, sizeof(unsigned long), 131072, hf); fclose(hf); }
		hf = fopen("/tmp/opencode/art/hist_idle.bin", "wb");
		if (hf) { fwrite(g_s9x_hist_idle, sizeof(unsigned long), 131072, hf); fclose(hf); }
		fprintf(stderr, "histograms dumped\n");
	}
	if (getenv("TRACER"))
	{
		FILE *hf = fopen("/tmp/opencode/art/trace.bin", "wb");
		if (hf) {
			unsigned long long n = g_s9x_trace_idx < (1ULL << 20) ? g_s9x_trace_idx : (1ULL << 20);
			fwrite(g_s9x_trace, 8, (size_t)n, hf);
			fclose(hf);
			fprintf(stderr, "trace dumped: %llu entries\n", n);
		}
	}

	if (audio_wav)
	{
		unsigned char h[4];
		unsigned long tot;
		tot = (unsigned long)(audio_pcm_bytes + 36);
		h[0] = tot & 0xFF; h[1] = (tot >> 8) & 0xFF;
		h[2] = (tot >> 16) & 0xFF; h[3] = (tot >> 24) & 0xFF;
		fseek(audio_wav, 4, SEEK_SET); fwrite(h, 1, 4, audio_wav);
		tot = (unsigned long)audio_pcm_bytes;
		h[0] = tot & 0xFF; h[1] = (tot >> 8) & 0xFF;
		h[2] = (tot >> 16) & 0xFF; h[3] = (tot >> 24) & 0xFF;
		fseek(audio_wav, 40, SEEK_SET); fwrite(h, 1, 4, audio_wav);
		fclose(audio_wav);
		fprintf(stderr, "audio captured: %ld bytes (%.1f s)\n",
		    audio_pcm_bytes, (double)audio_pcm_bytes / 128000.0);
	}

	S9xDeinitAPU();
	Memory.Deinit();
	return 0;
}
