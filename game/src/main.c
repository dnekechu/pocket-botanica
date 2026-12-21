/*---------------------------------------------------------------------------------

    Pocket Botanica - Core Game Loop v0.5
    Location system + Hub + Daily cycle + Sleep/Save (C89 compliant)

    v0.5 additions (per IMPLEMENTATION_SPEC.md):
      - Arrange mode: slot grid, move/swap plants, plant from seed stock,
        adjacency bonus display
      - Water mode: once-per-day watering, growth stages 0->3, mature
        plants yield 1 seed of their species, +1 dew per plant + per
        same-species adjacency pair
      - Shop mode: 5 random items per visit, buy seeds/equipment,
        sell duplicate seeds at half price
      - Encyclopedia: 40 species in 8 sets, discovered tracking,
        paged list + detail screen
      - L/R travel between unlocked locations + location reveal banner
      - STATE_TRANSITION now actually used (forest "clear cut" -> hub)
      - Title screen save-slot select; SAVE_SIZE matches the real struct
        size (was 148 vs 205, truncating saves)

    5 growing locations: Windowsill -> Office -> Patio -> Basement -> Greenhouse
    6 menu options: Arrange, Water, Shop, Encyclopedia, Forest, Sleep
    Day-based growth (Stardew-style)
    2 save slots, manual "Go To Sleep"

---------------------------------------------------------------------------------*/
#include <snes.h>
#include <snes/input.h>
#include <string.h>

#include "soundbank.h"
#include "res/ui_tiles.inc"
#include "res/windowsill.inc"
#include "res/title_bg.inc"
#include "res/forest_clearing.inc"
#include "res/forest_objs.inc"
#include "res/succulent_01.inc"
#include "res/clearcut_banner.inc"
#include "res/goodnight_banner.inc"
#ifdef HAVE_CATALOG_BG
#include "res/catalog_bg.inc"
#endif
#ifdef HAVE_BASEMENT_BG
#include "res/basement_bg.inc"
#endif
#ifdef HAVE_OFFICE_BG
#include "res/office_bg.inc"
#endif
#ifdef HAVE_PATIO_BG
#include "res/patio_bg.inc"
#endif
#ifdef HAVE_GREENHOUSE_BG
#include "res/greenhouse_bg.inc"
#endif
#ifdef HAVE_SLEEP_CABIN
#include "res/sleep_cabin.inc"
#endif
#ifdef HAVE_PLANT_SHEET
#include "res/plant_stages_a.inc"
#include "res/plant_stages_b.inc"
#endif
#ifdef HAVE_DROPS_SHEET
#include "res/water_objs.inc"
#endif
#ifdef HAVE_WOOD_TILES
#include "res/ui_wood.inc"
#endif

extern char SOUNDBANK__;

/*===============================================================================
 * Constants
=================================================================================*/

#define NUM_LOCATIONS  5
#define MAX_PLANTS     64
#define NUM_SPECIES    40
#define NUM_SETS       8
#define SET_SIZE       5
#define MENU_COUNT     6

/*===============================================================================
 * VRAM layout (word addresses, 0x0000-0x7FFF).
 *
 * BG character bases must be 0x1000-word aligned (4-bit register field), and
 * BG tilemap bases must be 0x400-word aligned. Nothing may reach 0x8000: the
 * PPU address is 15 bits, so 0x8000 wraps to 0x0000. Large uploads (title,
 * hub art, font, sprites) are always performed with the screen force-blanked
 * because the PPU ignores VRAM writes during active display.
 *
 *   0x0000-0x01FF  water droplet/splash OBJ tiles (HAVE_DROPS_SHEET only;
 *                  2 sprites, 1 KB, OBJ palette group 1). The Clear Cut
 *                  banner (256 tiles, 0x0000-0x0FFF, transition only)
 *                  shares this base; uploading it invalidates the drop
 *                  set (see clearcut_gfx_load).
 *   0x0800-0x0FFF  plant sprite tiles (OBJ name base 0; OAM tile number 128;
 *                  the 32-sprite plant sheet is exactly 4 KB here)
 *   0x1000-0x4FFF  title background tiles AND location (hub) background
 *                  tiles, time-shared. The title is shown once at boot and
 *                  never re-entered, and both screens re-upload tiles+map+
 *                  palette on every entry, so the hub art may overwrite the
 *                  title region (and vice-versa) without conflict.
 *   0x5000-0x5600  console font tiles (96 glyphs, chars 0x20-0x7F). The
 *                  binary font in res/ui_tiles.inc is DMA'd over the
 *                  library default at init (see main()).
 *   0x6300-0x6440  panel box + dither + health-pip + header tiles
 *                  (20 tiles; the panel lives in the text tilemap
 *                  itself, like v0.6)
 *   0x5800-0x5C00  console text tilemap (what BG1 displays)
 *   0x6800-0x6C00  background tilemap (title and hub share it)
 *   0x7800-0x7C00  throwaway text tilemap (NMI writes here; see text_commit)
 ===============================================================================*/
#define VRAM_SPRITE_TILES  0x0800   /* forest OBJ set base */
#define VRAM_PLANT_TILES    0x0080   /* plant window base: past the 8
                                      * droplet tiles at 0x0000 */
#define VRAM_DROP_TILES    0x0000   /* word addr; OAM tile number 0 */
#define VRAM_TITLE_TILES   0x1000
#define VRAM_ART_TILES     0x1000   /* time-shared with the title region (see above) */
#define VRAM_FONT_TILES    0x5000
/* Wood-backed header glyphs (39 tiles, ui_font_wood_bin): words
 * 0x6000-0x6270, in the free gap between the text map (0x5800-0x5FFF)
 * and the art map (0x6800). Must be at/above the BG1 tile base
 * (0x5000, bgSetGfxPtr): a tile at 0x4800 is unreachable from the text
 * layer (negative tile index) - glyphs fetched from wrong VRAM (Dec 20).
 * Text-layer tile index = VRAM_HEADER_FONT_IDX + charset index. */
#define VRAM_HEADER_FONT_TILES 0x6000
#define VRAM_HEADER_FONT_IDX   ((VRAM_HEADER_FONT_TILES - VRAM_FONT_TILES) / 16)
/* Panel tiles live in the text tilemap itself (see BOX_TILE_BASE),
 * DMA'd to VRAM_BOX_TILES. The text layer fetches 4bpp 32-byte tiles
 * (TileShift=5), and ui_font_bin/ui_box_tiles are generated in exactly
 * that format (gen_ui_tiles.py) -- same packing as the .pic sheets.
 * VRAM_BOX_TILES sits in the free gap after the header font (0x6270)
 * and before the art map (0x6800): 18 tiles = 288 words, ending at
 * 0x6420. The re-stamp dmaCopyVram() after each bgInitTileSet() is
 * belt-and-braces in case a future art upload grows into this region. */
#ifdef HAVE_WOOD_TILES
#define VRAM_WOOD_TILES   0x6C00   /* wood texture tiles (after art map) */
#define WOOD_TOP_BASE     448      /* text-layer index: (0x6C00-0x5000)/16 */
#define WOOD_MID_BASE     480      /* +32 top tiles */
#define WOOD_BOT_BASE     488      /* +8 mid tiles */
#endif
#define VRAM_BOX_TILES     0x6300   /* word addr of ui_box_tiles */
#define BOX_TILE_BASE      304      /* text-layer tile index of ui_box_tiles[0] */
#define VRAM_TEXT_MAP      0x5800
#define VRAM_ART_MAP       0x6800
#define VRAM_TEXT_SCRATCH  0x7800

/* OAM tile number for the first sprite tile: VRAM byte offset / 16 */
#define SPRITE_TILE_BASE   (VRAM_SPRITE_TILES / 16)

/* Forest OBJ sheet (res/forest_objs.png: tree | stump, 32x16). gfx4snes
 * packs sprite k into 8x8-tile slots 2k, 2k+1 (top strips) and 16+2k,
 * 17+2k (bottom strips) of its 1024 B block, so the stump (sprite 1)
 * starts at tile slot 2. pvsneslib's gfxoffset is in 32-byte TILE units
 * (oamSet writes it straight into OAM byte 2), so the stump is +2, not
 * +4: the old +4 pointed into the block's zero padding and chopped trees
 * vanished instead of leaving a stump (ISSUES #31). */
#define FOREST_TREE_GFX    SPRITE_TILE_BASE
#define FOREST_STUMP_GFX   (SPRITE_TILE_BASE + 2)

/* Slot grid geometry (text grid + sprite placement) */
#define GRID_COLS      4
#define GRID_ROWS      5

/* Shop */
#define SHOP_STOCK     5
#define SHOP_POOL_SIZE 44

/* Vesey's Catalog (formerly Encyclopedia): one species per page, browsed
 * with D-pad L/R page flips. */

/* Location IDs */
typedef enum {
    LOC_WINDOWSILL  = 0,
    LOC_OFFICE      = 1,
    LOC_PATIO       = 2,
    LOC_BASEMENT    = 3,
    LOC_GREENHOUSE  = 4
} location_id_t;

/* Hub screen modes (menu sub-screens) */
typedef enum {
    HUB_MODE_MAIN    = 0,
    HUB_MODE_ARRANGE = 1,
    HUB_MODE_WATER   = 2,
    HUB_MODE_SHOP    = 3,
    HUB_MODE_ENC     = 4
} hub_mode_t;

/* Arrange substates (SPEC 1) */
#define ARRANGE_IDLE    0
#define ARRANGE_SELECT  1
#define ARRANGE_PLACE   2
#define ARRANGE_PLANT   3

/* Water substates (SPEC 2) */
#define WATER_INIT      0
#define WATER_ANIM      1
#define WATER_RESULT    2

/* Transition types */
#define TRANS_CLEARCUT  0

/* Location unlock thresholds (day count) */
static const u8 location_unlock_day[NUM_LOCATIONS] = { 1, 10, 25, 2, 100 };

/* Location slot counts: 4 per location (one row of GRID_COLS) keeps
 * each shelf tidy and centered on its background art. */
static const u8 location_slots[NUM_LOCATIONS] = { 4, 4, 4, 4, 4 };

/* Menu IDs */
typedef enum {
    MENU_ARRANGE  = 0,
    MENU_WATER    = 1,
    MENU_SHOP     = 2,
    MENU_ENC      = 3,
    MENU_FOREST   = 4,
    MENU_SLEEP    = 5
} menu_id_t;

/* Menu text */
static const char *menu_text[MENU_COUNT] = {
    "Arrange", "Water", "Shop", "Vesey's", "Forest", "Sleep"
};

/* Location names */
static const char *location_name[NUM_LOCATIONS] = {
    "Windowsill Hub",
    "Office Grow Station",
    "Patio Trolley",
    "Basement Grow Room",
    "The Greenhouse"
};

/* Short names for the one-row wood header banner (hub main). */
static const char *loc_short[NUM_LOCATIONS] = {
    "WINDOWSILL", "OFFICE", "PATIO", "BASEMENT", "GREENHOUSE"
};

/* Species names */
static const char *species_name[NUM_SPECIES] = {
    "Aloe", "Barrel Cactus", "Bird's Nest", "Blue Star", "Burro's Tail",
    "Crown of Thorns", "Dragon Tree", "Elephant Bush", "Echeveria", "Fastian",
    "Giant's Spine", "Haworthia", "Ice Plant", "Jude Plant", "Kalanchoe",
    "Lithops", "Mammoth Pine", "Nerve Plant", "Ox-Tongue", "Panda Plant",
    "Queen Victoria", "Rosette", "Snake Plant", "String of Hearts",
    "Trailing Donkey", "Unicorn Plant", "Variegated", "Wishbone",
    "Xerosiphobes", "Yucca", "Zebra Plant", "African Milk", "Bunny Ear",
    "Copper Spots", "Devil's Backbone", "Elephant Foot", "Fairy Wings",
    "Ghost Plant", "Hens & Chicks", "Ivory Tree"
};

/* Species short descriptions (encyclopedia, SPEC 4) */
static const char *species_desc[NUM_SPECIES] = {
    "Staple rosette. Easy.",
    "Round and cheerful.",
    "Tufted little crown.",
    "Cool blue rosette.",
    "Trailing coin beads.",
    "Spiky but sweet.",
    "Tall succulent tree.",
    "Dense green foliage.",
    "Classic layered rosette.",
    "Fast and friendly.",
    "Bold giant ribs.",
    "Striped and tidy.",
    "Pale, icy leaves.",
    "Glossy lucky jade.",
    "Drooping flower buds.",
    "Looks like a pebble.",
    "Chunky pine scales.",
    "Variegated nerves.",
    "Broad, bold leaves.",
    "Fuzzy panda fur.",
    "Elegant crown.",
    "Perfect spiral form.",
    "Tall upright blades.",
    "Tiny heart leaves.",
    "Long ear-like dangles.",
    "Mystic single horn.",
    "Painted two tones.",
    "Lucky little bones.",
    "Rare desert ghost.",
    "Sharp fan of spines.",
    "Striped like a zebra.",
    "Oozes milky sap.",
    "Soft rounded ears.",
    "Shiny copper freckles.",
    "Wavy red stems.",
    "Giant knobbly tuber.",
    "Delicate wing leaves.",
    "Fades to silver.",
    "Clutches of rosettes.",
    "Slow ivory trunk."
};

/* Growth stage labels - same vocabulary as the Catalog art captions
 * (stage 0 is a leaf cutting rooting its own roots). */
static const char *stage_text[4] = { "Leaf", "Sprout", "Young", "Bloom" };

/* Bug 1 fix: slot positions moved to file scope (were static inside
 * hub_update, risking duplicate symbols if copied to other functions). */
/* Per-location slot geometry: 4 slots, one row. Column centers and
 * pot-base y (sprite BOTTOM) come from the user's hitbox marks
 * (Dec 21; see the note at the tables below). Windowsill: single row
 * on the tabletop strip, base y=144. Basement: pot base y=111, on
 * the tray surface clear of the front plank lip (y 121..129). The
 * pre-hitbox measured values (Windowsill y=138, Basement y=112)
 * are superseded. Basement centers were previously
 * {70,108,148,186} (spacing 40, centered on x=128). Locations without
 * art yet use the Windowsill geometry. User hitbox marks (Dec 21,
 * artwork_source/*_hitbox_base.png diffed pixel-for-pixel against
 * game/res/): bottom line = pot-base y, centers = horizontal
 * placement; box widths/heights ignored (32px sprites dominate).
 * Windowsill: centers {57,105,157,206} @ y=144 (bottoms 143-145).
 * Basement: centers {74,107,149,185} @ y=111 (all bottoms 111). */
static const s16 loc_slot_x[NUM_LOCATIONS][4] = {
    { 57, 105, 157, 206 }, { 57, 105, 157, 206 }, { 57, 105, 157, 206 },
    { 74, 107, 149, 185 }, { 57, 105, 157, 206 }
};
static const s16 loc_slot_y[NUM_LOCATIONS] = { 144, 144, 144, 111, 144 };

static s16 loc_slot_x_at(u8 loc, u8 col)
{
    if (loc >= NUM_LOCATIONS) loc = 0;
    if (col >= GRID_COLS) col = GRID_COLS - 1;
    return loc_slot_x[loc][col];
}

static s16 loc_slot_y_at(u8 loc)
{
    if (loc >= NUM_LOCATIONS) loc = 0;
    return loc_slot_y[loc];
}


/*===============================================================================
 * Save data structure (205 bytes per slot)
=================================================================================*/

typedef struct {
    /* Format identity (review R-04): magic + version invalidate SRAM written
     * by any other build and give future migrations a hook. Bump
     * SAVE_VERSION on every layout change. */
    u16   magic;
    u8    version;

    /* Player state */
    u16   dew;
    u16   day;
    u16   total_dew;
    u8    current_loc;
    u8    pad0;

    /* Plants (64 slots) */
    u8    plants[MAX_PLANTS];
    u8    stages[MAX_PLANTS];

    /* Unlock tracking */
    u8    discovered[5];
    u8    loc_unlocked;
    u8    seen_mask;   /* locations whose reveal banner was shown (R-09) */
    u8    fertilizer;

    /* Inventory (equipment counts) */
    u8    pots_owned;
    u8    soils_owned;
    u8    scenery_owned;

    /* Seed stock */
    u8    seed_stock[NUM_SPECIES];

    /* Today's tracking (watered_today = per-location bitmask) */
    u8    watered_today;

    /* Metadata */
    u8    pad1[7];
    u8    checksum;
} savegame_t;

#define SAVE_MAGIC   0x5042u   /* 'PB' */
#define SAVE_VERSION 4u        /* v0.14: all locations capped at 4 slots;
                                  slot offsets shift again; old saves reset */

/* Fix: SAVE_SIZE must match the real struct size. v0.4 used 148,
 * which truncated the SRAM copy at scenery_owned, silently losing seed stock,
 * watered_today and the checksum on every save. */
#define SAVE_SIZE      ((u16)sizeof(savegame_t))

/* Static save buffers (2 slots) */
static savegame_t saves[2];

/* Forest tree grid positions: inside the clearing of the forest-clearing
 * background (open grass measured at y 96..168 / x 48..208 in 256x224
 * screen space), two staggered rows so the ring of background trees stays
 * visible around them (user report 2026-12-11: old positions put the
 * sprites on top of the background forestry). */
static const s16 forest_tree_x[8] = { 60, 100, 140, 180, 76, 116, 156, 188 };
static const s16 forest_tree_y[8] = { 104, 104, 104, 104, 136, 136, 136, 136 };

/* Health pips live on the text layer (BG1), one 8x8 tile per pip, in the
 * row just below each tree sprite. y 104/136 + 16 => tile rows 15/19; the
 * tree x values are chosen so x is 4 mod 8, which centers the 3-pip run
 * (24px) under the 16px sprite on the 8px map grid. Both rows hold nothing
 * but pips, so a redraw erases them wholesale first. */
#define PIP_ROW_BACK   15
#define PIP_ROW_FRONT  19

/*===============================================================================
 * Game state
=================================================================================*/

typedef enum {
    STATE_TITLE      = 0,
    STATE_HUB        = 1,
    STATE_FOREST     = 2,
    STATE_SLEEP      = 3,
    STATE_TRANSITION = 4
} game_state_t;

static u8 game_state = STATE_TITLE;
static savegame_t *save = &saves[0];
static u8 save_slot = 0;
static u8 menu_cursor = MENU_ARRANGE;
static u8 hub_mode = HUB_MODE_MAIN;

/* Arrange mode state (SPEC 1) */
static u8 arrange_sub = ARRANGE_IDLE;
static u8 arrange_cur = 0;    /* grid cursor slot */
static u8 arrange_src = 0;    /* slot being moved (or -1 when planting) */
static u8 arrange_seed_cur = 0; /* index into in-stock seed list */

/* Water mode state (SPEC 2) */
static u8 water_sub = WATER_INIT;
static u8 water_timer = 0;
static u8 water_count = 0;
static u8 water_dew = 0;
static u8 water_seeds = 0;

/* Shop (SPEC 3) */
typedef enum {
    ITEM_SEED = 0,
    ITEM_POT,
    ITEM_SOIL,
    ITEM_FERT,
    ITEM_SCEN
} shop_type_t;

typedef struct {
    u8 type;
    u8 id;
    u8 price;
    u8 stock;
} shop_item_t;

/* Shop catalog: 40 seeds (price 1-3) + 4 equipment items (SPEC 3) */
static const shop_item_t shop_pool[SHOP_POOL_SIZE] = {
    { ITEM_SEED,  0, 1, 3 }, { ITEM_SEED,  1, 2, 3 }, { ITEM_SEED,  2, 3, 3 },
    { ITEM_SEED,  3, 1, 3 }, { ITEM_SEED,  4, 2, 3 }, { ITEM_SEED,  5, 3, 3 },
    { ITEM_SEED,  6, 1, 3 }, { ITEM_SEED,  7, 2, 3 }, { ITEM_SEED,  8, 3, 3 },
    { ITEM_SEED,  9, 1, 3 }, { ITEM_SEED, 10, 2, 3 }, { ITEM_SEED, 11, 3, 3 },
    { ITEM_SEED, 12, 1, 3 }, { ITEM_SEED, 13, 2, 3 }, { ITEM_SEED, 14, 3, 3 },
    { ITEM_SEED, 15, 1, 3 }, { ITEM_SEED, 16, 2, 3 }, { ITEM_SEED, 17, 3, 3 },
    { ITEM_SEED, 18, 1, 3 }, { ITEM_SEED, 19, 2, 3 }, { ITEM_SEED, 20, 3, 3 },
    { ITEM_SEED, 21, 1, 3 }, { ITEM_SEED, 22, 2, 3 }, { ITEM_SEED, 23, 3, 3 },
    { ITEM_SEED, 24, 1, 3 }, { ITEM_SEED, 25, 2, 3 }, { ITEM_SEED, 26, 3, 3 },
    { ITEM_SEED, 27, 1, 3 }, { ITEM_SEED, 28, 2, 3 }, { ITEM_SEED, 29, 3, 3 },
    { ITEM_SEED, 30, 1, 3 }, { ITEM_SEED, 31, 2, 3 }, { ITEM_SEED, 32, 3, 3 },
    { ITEM_SEED, 33, 1, 3 }, { ITEM_SEED, 34, 2, 3 }, { ITEM_SEED, 35, 3, 3 },
    { ITEM_SEED, 36, 1, 3 }, { ITEM_SEED, 37, 2, 3 }, { ITEM_SEED, 38, 3, 3 },
    { ITEM_SEED, 39, 1, 3 },
    { ITEM_POT,  0, 5, 4 },
    { ITEM_SOIL, 0, 3, 4 },
    { ITEM_FERT, 0, 4, 3 },
    { ITEM_SCEN, 0, 2, 4 }
};

static const char *equip_name[4]  = { "Terracotta Pot", "Rich Soil", "Fertilizer", "Scenery Piece" };
/* Short labels for the shop's right-hand list (must fit at column 18) */
static const char *equip_short[4] = { "Pot", "Soil", "Fert", "Decor" };
static const char *equip_desc[4]  = { "Sturdy +1 slot pot.", "+1 growth per water.", "Boosts adjacency bonus.", "Cosmetic charm." };

static shop_item_t shop_items[SHOP_STOCK];
static u8 shop_cursor = 0;
static char shop_msg[32];

/* Vesey's Catalog (SPEC 4): one species per page */
static u8 enc_page = 0;     /* 0..NUM_SPECIES-1 */

/* Forest minigame state */
static u8 forest_tree_count = 0;
static u8 forest_health[8];
static u8 forest_alive[8];
static s8 forest_target = -1;

/* Transition state (Bug 6: now actually entered) */
static u8 transition_timer = 0;
static u8 transition_dest = STATE_HUB;
static u8 transition_type = TRANS_CLEARCUT;
/* spcLoad() is asynchronous and slow (~100+ frames for a module), so
 * the Clear Cut jingle load can be interrupted by the hub load if the
 * transition exits early. jingle_wait holds the banner until the
 * jingle has had time to load and play before the countdown/A-skip
 * arms. */
static u8 jingle_wait = 0;
static u8 transition_dew = 0;

/* Location reveal banner (SPEC 5) */
static u8 reveal_timer = 0;
static u8 reveal_loc = 0;
static u8 reveal_new = 0;

/* Music flag */
static u8 music_playing = 0;
/* Module currently loaded in the SPC (MOD_* from soundbank.h). The forest
 * mini-game swaps in the original unused title track; hub restores the
 * theme (ISSUES #24). */
static u8 music_module = 0;

/* Title screen sub-state */
static u8 title_substate = 0;
static u8 title_cursor = 0;

/* Sleep screen sub-state */
static u8 sleep_substate = 0;
static u8 sleep_timer = 0;

/* Forest sub-state */
static u8 forest_substate = 0;

/* Hub dirty flag (re-render BG only once) */
static u8 hub_dirty = 1;

/* Bug 3 fix: sprite gfx uploaded once, not per-plant / per-frame */
static u8 plant_gfx_loaded = 0;   /* plant palette + OBSEL uploaded */
static u8 plant_win_valid = 0;    /* plant_win_idx[] mirrors VRAM window */
static u8 drop_gfx_loaded = 0;

/* Any competing OBJ set upload clobbers the plant window: drop both
 * flags so the next plant draw re-uploads palette and tiles. */
static void plant_invalidate(void)
{
    plant_gfx_loaded = 0;
    plant_win_valid = 0;
}

/* Hub sprite paging: 8 OAM plant slots per page; locations with >8 slots
 * page with the D-pad (L/R shoulders still travel). */
static u8 hub_page = 0;

/*===============================================================================
 * Forward declarations
=================================================================================*/
static u8 get_slot_offset(u8 loc);
static void new_save(void);
static void hub_exit_to_main(void);
static void enter_hub(void);
static void load_location_bg(u8 loc);
static void plant_gfx_load(void);
static void drop_gfx_load(void);
static void text_overlay(void);
static void draw_loc_sprites(u8 loc, u8 page);
static void travel_loc(s8 dir);

/* Hub mode dispatch (defined below, called from hub_update / hub_main_update) */
static void hub_main_update(void);
static void arrange_enter(void);
static void arrange_update(void);
static void water_enter(void);
static void water_update(void);
static void shop_enter(void);
static void shop_update(void);
static void enc_enter(void);
static void enc_update(void);
static void forest_enter(void);
static void sleep_enter(void);

/*===============================================================================
 * Helper functions
=================================================================================*/

/* Simple 16-bit LCG (mod 65536). The previous version used a 32-bit
 * multiplier but stored only the low 16 bits, so the state never exceeded
 * 0xFFFF and `>> 16` always returned 0 -> every "random" value was 0. */
static u16 rand_state = 12345;

static u16 rand_next(void)
{
    rand_state = (u16)(rand_state * 25173u + 13849u);
    return rand_state;
}

static u8 rand_range(u8 lo, u8 hi)
{
    /* High-bit extraction: the low bits of this LCG have period 2 (R-13). */
    return lo + (u8)((rand_next() >> 8) % (hi - lo + 1));
}

/* Seed per day, mixed with boot-time entropy (snes_vblank_count varies with
 * how fast the player reached the title) so two saves / new games in one
 * session don't start identical shop/forest streams (review R-13). */
static void seed_rng(void)
{
    rand_state = (u16)((save->day * 1000u + 42u) ^
                       ((u16)snes_vblank_count << 6));
}

/* Bitmask helpers */
static void set_bit(u8 *byte, u8 bit)
{
    *byte |= (1 << bit);
}


static u8 get_bit(u8 byte, u8 bit)
{
    return (byte >> bit) & 1;
}

static u8 popcount8(u8 b)
{
    u8 c = 0;
    while (b != 0) {
        c += (u8)(b & 1);
        b >>= 1;
    }
    return c;
}

/* Append an unsigned decimal to a NUL-terminated buffer (review R-11). */
static void str_append_u8(char *buf, u8 val)
{
    char tmp[4];
    u8 n = 0;
    u8 len = (u8)strlen(buf);

    do { tmp[n++] = (char)('0' + (val % 10)); val /= 10; } while (val);
    while (n) { buf[len++] = tmp[--n]; }
    buf[len] = 0;
}

/* Append an unsigned decimal at dst (not NUL-terminated); returns the
 * number of digits written. */
static u8 append_u16(char *dst, u16 val)
{
    char tmp[6];
    u8 n = 0;
    u8 cnt;
    do { tmp[n++] = (char)('0' + (val % 10)); val /= 10; } while (val);
    cnt = n;
    while (n) *dst++ = tmp[--n];
    return cnt;
}

/* Index into ui_font_wood_bin's charset " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:."
 * (gen_ui_tiles.py HEADER_CHARSET), or 0xFF for a char not in the set. */
static u8 header_char_index(u8 ch)
{
    if (ch == ' ') return 0;
    if (ch >= '0' && ch <= '9') return (u8)(1 + ch - '0');
    if (ch >= 'A' && ch <= 'Z') return (u8)(11 + ch - 'A');
    if (ch == ':') return 37;
    if (ch == '.') return 38;
    return 0xFF;
}

static void str_copy(char *dst, const char *src)
{
    while (*src != 0) {
        *dst++ = *src++;
    }
    *dst = 0;
}

static u8 is_discovered(u8 species)
{
    if (species >= NUM_SPECIES) return 0;
    return get_bit(save->discovered[species / 8], species % 8);
}

static void discover_species(u8 species)
{
    if (species >= NUM_SPECIES) return;
    set_bit(&save->discovered[species / 8], species % 8);
}

static u8 get_slot_offset(u8 loc)
{
    u8 offset = 0;
    u8 i;
    for (i = 0; i < loc; i++) {
        offset += location_slots[i];
    }
    return offset;
}

static u8 is_loc_unlocked(u8 loc)
{
    return get_bit(save->loc_unlocked, loc);
}

static void unlock_location(u8 loc)
{
    if (loc >= NUM_LOCATIONS) return;
    set_bit(&save->loc_unlocked, loc);
}

static u8 loc_plant_count(u8 loc)
{
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 i;
    u8 cnt = 0;
    for (i = 0; i < slots; i++) {
        if (save->plants[offset + i] != 0) cnt++;
    }
    return cnt;
}

/* Same-species neighbors (up/down/left/right) of one slot (SPEC 1) */
static u8 slot_adj_count(u8 loc, u8 slot)
{
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 sp = save->plants[offset + slot];
    u8 r, c, n;
    u8 cnt = 0;

    if (sp == 0) return 0;
    r = slot / GRID_COLS;
    c = slot % GRID_COLS;

    if (c > 0) {
        n = slot - 1;
        if (save->plants[offset + n] == sp) cnt++;
    }
    if (c + 1 < GRID_COLS && slot + 1 < slots) {
        n = slot + 1;
        if (save->plants[offset + n] == sp) cnt++;
    }
    if (r > 0) {
        n = slot - GRID_COLS;
        if (save->plants[offset + n] == sp) cnt++;
    }
    if (slot + GRID_COLS < slots) {
        n = slot + GRID_COLS;
        if (save->plants[offset + n] == sp) cnt++;
    }
    return cnt;
}

/* Unordered same-species adjacent pairs in a location (water dew bonus) */
static u8 loc_adj_pairs(u8 loc)
{
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 i;
    u8 cnt = 0;

    for (i = 0; i < slots; i++)
    {
        u8 sp = save->plants[offset + i];
        if (sp == 0) continue;
        if (i % GRID_COLS + 1 < GRID_COLS && i + 1 < slots &&
            save->plants[offset + i + 1] == sp)
            cnt++;
        if (i + GRID_COLS < slots && save->plants[offset + i + GRID_COLS] == sp)
            cnt++;
    }
    return cnt;
}

static u8 discovered_count(void)
{
    u8 i;
    u8 cnt = 0;
    for (i = 0; i < 5; i++) {
        cnt += popcount8(save->discovered[i]);
    }
    return cnt;
}

static u8 sets_complete(void)
{
    u8 s;
    u8 i;
    u8 cnt = 0;
    for (s = 0; s < NUM_SETS; s++)
    {
        u8 ok = 1;
        for (i = 0; i < SET_SIZE; i++) {
            if (!is_discovered(s * SET_SIZE + i)) ok = 0;
        }
        if (ok) cnt++;
    }
    return cnt;
}

static u8 seed_count_in_stock(void)
{
    u8 i;
    u8 cnt = 0;
    for (i = 0; i < NUM_SPECIES; i++) {
        if (save->seed_stock[i] > 0) cnt++;
    }
    return cnt;
}

static u8 nth_seed_in_stock(u8 n)
{
    u8 i;
    u8 cnt = 0;
    for (i = 0; i < NUM_SPECIES; i++)
    {
        if (save->seed_stock[i] == 0) continue;
        if (cnt == n) return i;
        cnt++;
    }
    return 0;
}

/* First 3 characters of a species name (compact grid codes) */
static void species_code(u8 sp, char *buf)
{
    const char *n = species_name[sp];
    buf[0] = n[0];
    buf[1] = n[1];
    buf[2] = n[2];
    buf[3] = 0;
}

static u8 calc_checksum(const savegame_t *s)
{
    u8 sum = 0;
    const u8 *bytes = (const u8 *)s;
    u16 i;
    for (i = 0; i < SAVE_SIZE - 1; i++) {
        sum += bytes[i];
    }
    return sum;
}

/*===============================================================================
 * Save/Load functions
=================================================================================*/

static void save_game(u8 slot)
{
    save->checksum = calc_checksum(save);
    if (slot == 0) {
        consoleCopySramWithOffset((u8 *)save, SAVE_SIZE, 0);
    } else {
        consoleCopySramWithOffset((u8 *)save, SAVE_SIZE, SAVE_SIZE);
    }
}

/* Clamp every field that indexes arrays or drives logic (review R-04): a
 * checksum-valid but foreign block must not index location_slots /
 * stage_text out of bounds. */
static void sanitize_save(void)
{
    u8 i;

    if (save->current_loc >= NUM_LOCATIONS) save->current_loc = 0;
    save->loc_unlocked &= (u8)((1 << NUM_LOCATIONS) - 1);
    save->seen_mask &= (u8)((1 << NUM_LOCATIONS) - 1);
    save->watered_today &= (u8)((1 << NUM_LOCATIONS) - 1);
    if (save->day == 0) save->day = 1;
    for (i = 0; i < MAX_PLANTS; i++)
    {
        if (save->plants[i] >= NUM_SPECIES) save->plants[i] = 0;
        if (save->stages[i] > 3) save->stages[i] = 3;
        /* Heal saves written before starter/planted species were marked
         * discovered (discover_species was Arrange-seed-only). */
        if (save->plants[i] != 0) discover_species(save->plants[i]);
    }
}

static void load_game(u8 slot)
{
    if (slot == 0) {
        consoleLoadSramWithOffset((u8 *)save, SAVE_SIZE, 0);
    } else {
        consoleLoadSramWithOffset((u8 *)save, SAVE_SIZE, SAVE_SIZE);
    }
    if (save->magic != SAVE_MAGIC || save->version != SAVE_VERSION ||
        save->checksum != calc_checksum(save)) {
        new_save();
    } else {
        sanitize_save();
    }
}

/* Probe a slot without touching the active save. Returns 0 when the slot
 * holds no valid save, otherwise the saved day count (clamped to 255). */
static u8 slot_probe_day(u8 slot)
{
    savegame_t probe;
    u8 *buf = (u8 *)&probe;
    u16 day;

    if (slot == 0) {
        consoleLoadSramWithOffset(buf, SAVE_SIZE, 0);
    } else {
        consoleLoadSramWithOffset(buf, SAVE_SIZE, SAVE_SIZE);
    }
    if (probe.magic != SAVE_MAGIC || probe.version != SAVE_VERSION ||
        probe.checksum != calc_checksum(&probe)) return 0;
    day = probe.day;
    if (day > 255) day = 255;
    return (u8)day;
}

static void new_save(void)
{
    u8 *bytes = (u8 *)save;
    u16 i;
    u8 offset;

    for (i = 0; i < SAVE_SIZE; i++) {
        bytes[i] = 0;
    }

    save->magic = SAVE_MAGIC;
    save->version = SAVE_VERSION;
    save->dew = 10;
    save->day = 1;
    save->total_dew = 0;
    save->current_loc = LOC_WINDOWSILL;
    save->loc_unlocked = 1;

    offset = get_slot_offset(LOC_WINDOWSILL);
    save->plants[offset + 0] = 1;      /* Barrel Cactus */
    save->stages[offset + 0] = 0;
    save->plants[offset + 1] = 8;      /* Echeveria */
    save->stages[offset + 1] = 0;
    discover_species(1);               /* starter plants are discovered */
    discover_species(8);

    save->seed_stock[1] = 3;
    save->seed_stock[8] = 3;
    save->checksum = calc_checksum(save);
}

/*===============================================================================
 * Background loading
=================================================================================*/

/* Scratch buffer for runtime-patched BG2 map (32x32 words = 2048 bytes) */
#define ART_MAP_MAX 2048
static u8 art_map_buf[ART_MAP_MAX];

/* Pristine BG2 map source + size, so text_overlay() can restore the map to
 * art-only every frame before text_panel() patches the current panel rects
 * (panels must never leak between screens or frames). */

/* Panel rects drawn this frame (see text_panel), so text_commit() can fill
 * leftover empty cells inside them (spaces / cleared cells) with the fill
 * tile after consoleDrawText() has written the glyph cells. */
static u8 panel_rects[8][4];
static u8 panel_nrects;
static u8 text_cleared;  /* text_overlay() wiped the map since last commit */

/*---------------------------------------------------------------------------
 * Retained-mode text layer (perf).
 *
 * The 32x32 text tilemap (scr_txt_font_map) persists in WRAM between frames.
 * A screen redraws it (text_overlay + text_panel + consoleDrawText) only when
 * its displayed content changes, signalled by text_gen != text_gen_drawn;
 * otherwise the whole clear + panel + text pass is skipped and text_commit()
 * skips the map DMA too (no dirty flags), so the main loop holds 60 Hz.
 * Previously every screen re-cleared the 2 KB map and re-stamped its static
 * panels every frame, overrunning the frame budget on panel-heavy screens
 * (save-slot ran at 30 Hz: memset ~3.1k + panel ~3.6k ops/frame on top of
 * ~7.9k ISR/loop ops).
 *
 * text_gen is bumped by:
 *   - text_screen_sync(): any change of game_state / title_substate / hub_mode
 *     (screen transitions - covers every enter/exit automatically),
 *   - a fresh button press in the active screen (input-driven changes such as
 *     a cursor move),
 *   - a timer crossing that shows/hides an element (e.g. the reveal banner).
 * Per-frame side effects (timer ticks) run OUTSIDE the gated render and
 * invalidate only on the crossing that changes what is on screen.
 *---------------------------------------------------------------------------*/
static u16 text_gen = 1;
static u16 text_gen_drawn = 0;

static void text_invalidate(void)
{
    text_gen++;
}

static u8 text_needs_draw(void)
{
    return (u8)(text_gen != text_gen_drawn);
}

/* Screen-identity tracker: invalidates the text layer whenever the active
 * screen changes so a newly entered screen always draws, even if no button
 * was pressed that frame. Called once per frame from the main loop. */
static u8 txt_id_gs = 0xFF;
static u8 txt_id_ts = 0xFF;
static u8 txt_id_hm = 0xFF;

static void text_screen_sync(void)
{
    if (game_state != txt_id_gs || title_substate != txt_id_ts ||
        hub_mode != txt_id_hm)
    {
        txt_id_gs = game_state;
        txt_id_ts = title_substate;
        txt_id_hm = hub_mode;
        text_invalidate();
    }
}


/* v0.5 rendering fix: copy a gfx4snes .map into scratch, patching every
 * tilemap word's palette field (bits 10-12) to palette group 1 so the
 * art uses CGRAM colors 16-31 instead of colliding with the text font
 * palette (colors 0-15). SNES BG tilemap word: bits 0-9 tile number,
 * bits 10-12 palette, bit 13 priority, bits 14-15 flip. */
static void map_copy_patch_pal(const u8 *src, u16 map_size)
{
    u16 i;
    u16 w;
    u16 n = map_size;

    if (n > ART_MAP_MAX) n = ART_MAP_MAX;

    for (i = 0; i + 1 < n; i += 2)
    {
        w = (u16)src[i] | ((u16)src[i + 1] << 8);
        w = (u16)((w & 0xE3FF) | 0x0400);   /* palette = 1 */
        art_map_buf[i] = (u8)(w & 0xFF);
        art_map_buf[i + 1] = (u8)(w >> 8);
    }
}

#ifdef HAVE_WOOD_TILES
/* Wood-plank header texture tiles (build_wood_tiles.py from the
 * Comfy-generated artwork_source/wood_plank.png). Uploaded wherever
 * the panel tiles are re-stamped; screen is force-blanked there. */
static void upload_wood_tiles(void)
{
    dmaCopyVram((u8 *)wood_top_tiles, VRAM_WOOD_TILES,
                sizeof(wood_top_tiles));
    dmaCopyVram((u8 *)wood_mid_tiles, (u16)(VRAM_WOOD_TILES + 32 * 16),
                sizeof(wood_mid_tiles));
    dmaCopyVram((u8 *)wood_bot_tiles, (u16)(VRAM_WOOD_TILES + 40 * 16),
                sizeof(wood_bot_tiles));
}
#endif

static void load_background(const void *tile_data, const void *pal_data,
                            const void *map_data, u16 til_size,
                            u16 pal_size, u16 map_size)
{
    /* Art on BG2 (mode 1: 16-color), palette group 1 (CGRAM 16-31),
     * tiles 0x1000 (time-shared with the title region), map 0x6800.
     * BG1 is the text layer.
     * The PPU ignores VRAM writes during active display, so the whole
     * upload runs with the screen force-blanked; setScreenOn() restores it
     * at the next vblank. */
    setScreenOff();

    bgInitTileSet(1, (void *)tile_data, (void *)pal_data, 1,
                  til_size, pal_size, BG_16COLORS, VRAM_ART_TILES);
    dmaCopyVram((u8 *)ui_box_tiles, VRAM_BOX_TILES, sizeof(ui_box_tiles));
#ifdef HAVE_WOOD_TILES
    upload_wood_tiles();
#endif
    map_copy_patch_pal((const u8 *)map_data, map_size);
    bgInitMapSet(1, art_map_buf, map_size, SC_32x32, VRAM_ART_MAP);
    bgSetEnable(1);                      /* sleep's clear_bg() disables BG2 */

    setScreenOn();
}

/* SPEC 5: per-location background switching. Windowsill and Basement
 * Grow Room have art; every other location falls back to Windowsill
 * until its tileset is produced. */
static void load_location_bg(u8 loc)
{
    switch (loc)
    {
        case LOC_WINDOWSILL:
            load_background(&windowsill_til, &windowsill_pal, &windowsill_map,
                            (&windowsill_tilend - &windowsill_til),
                            (&windowsill_palend - &windowsill_pal),
                            (u16)((u8 *)&windowsill_mapend - (u8 *)&windowsill_map));
            break;
#ifdef HAVE_BASEMENT_BG
        case LOC_BASEMENT:
            load_background(&basement_bg_til, &basement_bg_pal,
                            &basement_bg_map,
                            (&basement_bg_tilend - &basement_bg_til),
                            (&basement_bg_palend - &basement_bg_pal),
                            (u16)((u8 *)&basement_bg_mapend -
                                  (u8 *)&basement_bg_map));
            break;
#endif
#ifdef HAVE_OFFICE_BG
        case LOC_OFFICE:
            load_background(&office_bg_til, &office_bg_pal,
                            &office_bg_map,
                            (&office_bg_tilend - &office_bg_til),
                            (&office_bg_palend - &office_bg_pal),
                            (u16)((u8 *)&office_bg_mapend -
                                  (u8 *)&office_bg_map));
            break;
#endif
#ifdef HAVE_PATIO_BG
        case LOC_PATIO:
            load_background(&patio_bg_til, &patio_bg_pal,
                            &patio_bg_map,
                            (&patio_bg_tilend - &patio_bg_til),
                            (&patio_bg_palend - &patio_bg_pal),
                            (u16)((u8 *)&patio_bg_mapend -
                                  (u8 *)&patio_bg_map));
            break;
#endif
#ifdef HAVE_GREENHOUSE_BG
        case LOC_GREENHOUSE:
            load_background(&greenhouse_bg_til, &greenhouse_bg_pal,
                            &greenhouse_bg_map,
                            (&greenhouse_bg_tilend - &greenhouse_bg_til),
                            (&greenhouse_bg_palend - &greenhouse_bg_pal),
                            (u16)((u8 *)&greenhouse_bg_mapend -
                                  (u8 *)&greenhouse_bg_map));
            break;
#endif
        default:
            load_background(&windowsill_til, &windowsill_pal, &windowsill_map,
                            (&windowsill_tilend - &windowsill_til),
                            (&windowsill_palend - &windowsill_pal),
                            (u16)((u8 *)&windowsill_mapend - (u8 *)&windowsill_map));
            break;
    }
}

/*===============================================================================
 * Screen clearing helpers
=================================================================================*/

static void clear_oam(void)
{
    u8 i;
    for (i = 0; i < 64; i++) {
        oamSet(i * 4, 255, 255, 0, 0, 0, 0, 0);
        oamSetEx(i * 4, OBJ_SMALL, OBJ_HIDE);
    }
}

static void clear_bg(void)
{
    /* Disable the art layer (BG2). Never touch BG1: it is the text layer. */
    bgSetDisable(1);
}

/* One-time video setup.
 *  - hardware BG mode 1 (BG1/BG2 16-color, BG3 4-color, no BG4)
 *  - BG1 = text layer: font tiles 0x5000, text map 0x5800, palette group 0
 *  - BG2 = art layer:  tiles 0x1000 (title region, time-shared), map 0x6800,
 *    palette group 1
 *  - OBJ sprites on (setMode enables it in TM); sprite tiles 0x0800,
 *    sprite palette = OBJ group 0 (CGRAM 128-143)
 *  - BG3 disabled; BG1 + BG2 + OBJ remain enabled in REG_TM
 * setMode() also re-enables NMI + auto-joypad, which spcBoot() disabled.
 * The screen must still be force-blanked here: call setScreenOn() only
 * after every initial VRAM upload is finished. */
static void video_init(void)
{
    setMode(BG_MODE1, 0);
    bgSetGfxPtr(0, VRAM_FONT_TILES);             /* BG1 font tiles */
    bgSetMapPtr(0, VRAM_TEXT_MAP, SC_32x32);     /* BG1 text map */
    bgSetDisable(2);                             /* BG3 off; BG1+BG2+OBJ on */
}

/*===============================================================================
 * Text + sprite helpers
=================================================================================*/

/* Clear the RAM text tilemap. consoleDrawText() writes into
 * scr_txt_font_map and marks it dirty; consoleVblank (the NMI handler)
 * DMAs the whole map to VRAM once per frame. So the font and the hardware
 * pointers are initialised once, and per frame we only clear this buffer.
 * (The old code called consoleInitDefaultText() every frame, which forced
 * the screen blank and re-uploaded the font mid-frame -> flicker.) */
static void text_overlay(void)
{
    /* Clear the 2 KB map with memset (cheapest form of the clear; the old
     * hand loop cost the same but read worse). */
    memset(scr_txt_font_map, 0, 0x800);

    /* The panel lives in this map now, so clearing it also clears last
     * frame's panel cells; text_panel() re-patches whichever rects this
     * frame needs. */
    panel_nrects = 0;

    /* The cleared map must reach VRAM even on screens that draw no text
     * (e.g. the title, whose art has its own), so flag one commit. We
     * deliberately do NOT set scr_txt_dirty: that is the library's
     * "consoleDrawText ran" signal, and text_commit() uses it to decide
     * whether the map changed since the last commit. */
    text_cleared = 1;
}

/* Box tile indices are text-layer-relative; ui_box_tiles[] order (generated)
 * is FILL, TOP, BOT, LEFT, RIGHT, CTL, CTR, CBL, CBR, dither levels
 * D0-D1 (pixel-speckled, see dither_tile), PIP, HDR_TOP, HDR_FILL,
 * HDR_BOT, HDR_FILL_B, HDR_FILL_C, HDR_END at BOX_TILE_BASE..+17. */
#define BOX_FILL    (BOX_TILE_BASE + 0)
#define BOX_TOP     (BOX_TILE_BASE + 1)
#define BOX_BOT     (BOX_TILE_BASE + 2)
#define BOX_LEFT    (BOX_TILE_BASE + 3)
#define BOX_RIGHT   (BOX_TILE_BASE + 4)
#define BOX_CTL     (BOX_TILE_BASE + 5)
#define BOX_CTR     (BOX_TILE_BASE + 6)
#define BOX_CBL     (BOX_TILE_BASE + 7)
#define BOX_CBR     (BOX_TILE_BASE + 8)
#define BOX_D0      (BOX_TILE_BASE + 9)   /* dither level 0 (~12% idx 6) */
#define BOX_D1      (BOX_TILE_BASE + 10)  /* dither level 1 (~31%) */
#define PIP_TILE    (BOX_TILE_BASE + 11)  /* forest health pip (gen_ui_tiles) */
#define HDR_TOP     (BOX_TILE_BASE + 12)  /* wood header top edge */
#define HDR_FILL    (BOX_TILE_BASE + 13)  /* wood header body */
#define HDR_BOT     (BOX_TILE_BASE + 14)  /* wood header bottom edge */
#define HDR_FILL_B  (BOX_TILE_BASE + 15)  /* seam variant (dark right edge) */
#define HDR_FILL_C  (BOX_TILE_BASE + 16)  /* darker grain variant */
#define HDR_END     (BOX_TILE_BASE + 17)  /* left end cap */
/* Right cap = HDR_END with the BG hflip bit (0x40): hardcoded 323,
 * because tcc/816-opt folded `HDR_END | 0x40` back to HDR_END (Dec 21). */
#define HDR_END_R   385

/* Pixel-level dither for panel fills. The fill is a 4-step gradient
 * (D0 ~15% idx 6 at the top row to D3 ~75% at the bottom row), but
 * each level is itself a Bayer-speckled 8x8 tile (gen_ui_tiles.py
 * dither_design), so the dither is per-pixel, not 8x8 macroblocks.
 * rr is the row inside the panel rect, h the rect height; cc is
 * unused (the tile's internal pattern carries the horizontal
 * variation). */
static u16 dither_tile(u8 rr, u8 cc, u8 h)
{
    u8 level;
    (void)cc;
    level = (h > 2) ? (u8)((u16)rr * 2 / (h - 1)) : 0;
    return (level == 0) ? BOX_D0 : BOX_D1;
}

/* Copy the finished RAM tilemap to the visible VRAM tilemap.
 * Called immediately after WaitForVBlank(), i.e. at the start of vblank,
 * before the buffer is cleared for the next frame. The library's NMI
 * handler is pointed at a scratch VRAM tilemap (VRAM_TEXT_SCRATCH) so a
 * long render that overruns into vblank cannot DMA a half-built map over
 * the visible one. */
/* Text-map DMA pending flag: text_commit() (main-loop context) fills the
 * panel rects and sets this; the NMI handler below performs the actual
 * dmaCopyVram. The DMA must run inside vblank: emulators (snes9x and
 * friends block invalid VRAM access by default) silently discard VRAM
 * writes that land during active display, and the main loop's phase
 * relative to vblank is not stable across screens - load_background()'s
 * blocking setScreenOn() (its internal WaitForVBlank) leaves the loop top
 * landing mid-frame on some transitions, so a main-loop-context commit
 * DMA was dropped and the text layer froze on the previous screen (ISSUES
 * #14 and the save-select-over-windowsill freeze). The NMI fires exactly
 * at vblank, so a DMA triggered here always lands. 0x800 bytes transfers
 * in a few thousand cycles, far inside the ~37-line vblank. */
static u8 txt_dma_pending = 0;

/* Custom VBlank handler: replaces the library's consoleVblank().
 *
 * consoleVblank() re-DMAs the whole 0x800 text map into the scratch
 * tilemap whenever scr_txt_dirty is set (consoleDrawText sets it). The
 * game never reads that scratch copy - text_commit() below DMAs the map
 * to the visible tilemap - so the library's transfer is pure waste: ~16k
 * cycles of bus time inside the ISR on every dirty frame. That shrank the
 * main loop's per-frame budget from ~40k cycles to ~24k; once the loop
 * body exceeded the shrunken budget the vblank NMI was consumed mid-body
 * and whole frames were dropped (the main loop measured 18-26 Hz instead
 * of 60 Hz). This handler gives the budget back: it only runs the pending
 * text-map DMA (see txt_dma_pending), and the ISR still does the OAM
 * transfer and the joypad scan itself, so sprites and input are unaffected. */
static void vblank_idle(void)
{
    if (txt_dma_pending)
    {
        txt_dma_pending = 0;
        dmaCopyVram(scr_txt_font_map, VRAM_TEXT_MAP, 0x800);
    }
}

static void text_commit(void)
{
    u8 r;

    /* Only push the map when something changed since the last commit:
     * consoleDrawText() sets scr_txt_dirty, text_panel() leaves panel
     * rects behind, and text_overlay() sets text_cleared. Idle frames
     * (title waiting for input, etc.) skip the 0x800-byte DMA entirely -
     * it costs ~16k cycles of bus time and the main loop only has ~40k
     * cycles per frame before it starts dropping whole frames (see
     * vblank_idle()). */
    if (scr_txt_dirty || panel_nrects || text_cleared)
    {
        /* Global stacking rule (review R-15): the text layer always draws
         * above objects. consoleDrawText() writes glyph/space cells with the
         * tile priority bit set (0x2000 = OBJ above BG) while panel cells
         * carry none, so a sprite overlapping the UI would slice: hidden by
         * panel fill, popping above every glyph cell it touches. Clear the
         * bit on all 1024 cells once per commit so the layer is uniform
         * OBJ-behind. Runs only on dirty frames. */
        {
            u16 *sm = (u16 *)scr_txt_font_map;
            u16 si;
            for (si = 0; si < 0x400; si++) sm[si] &= (u16)0xDFFF;
        }
        /* Fill leftover empty cells inside each panel rect with the fill
         * tile. "Empty" is (cell & 0x1FFF) == 0: a cleared cell (0) or a
         * space that consoleDrawText() wrote as tile 0 | priority (0x2000).
         * Tile 0 is blank by design (cleared cells outside panels must show
         * the art), so spaces inside panels need this fixup or art bleeds
         * through them. Glyph cells already carry their own navy backing and
         * border cells keep their box tile, so the box reads as one opaque
         * field. Runs only on commit frames; panel_nrects is 0 on screens
         * (e.g. water ANIM micro-updates) that drew no panel this frame. */
        {
            u16 *map = (u16 *)scr_txt_font_map;
            u8 rr, cc;
            u16 *cell;
            for (r = 0; r < panel_nrects; r++) {
                u8 y = panel_rects[r][0], x = panel_rects[r][1];
                u8 w = panel_rects[r][2], h = panel_rects[r][3];
                for (rr = 0; rr < h; rr++)
                    for (cc = 0; cc < w; cc++) {
                        cell = &map[(u16)(y + rr) * 32 + (x + cc)];
                        if ((*cell & 0x1FFF) == 0)
                            *cell = dither_tile(rr, cc, h);
                    }
            }
        }
        /* Defer the transfer to the vblank NMI (vblank_idle): a DMA
         * triggered here can land mid-active-display when the loop phase
         * drifts, and those writes are discarded by emulators that block
         * invalid VRAM access. See txt_dma_pending. */
        txt_dma_pending = 1;
    }

    /* Consume the change flags. The vblank NMI no longer programs DMA
     * channel 0 (vblank_idle), so the old "clear dirty FIRST to win the
     * race against consoleVblank" ordering is no longer needed. */
    scr_txt_dirty = 0;
    text_cleared = 0;
    panel_nrects = 0;
}

/* Text panels (v0.9: FFVI-style boxes in the text tilemap, 4bpp tiles)
 *
 * v0.6 drew the box in the BG1 text tilemap as chars 96..104 and it worked
 * on real hardware; its one flaw (ISSUES #1) was that glyph cells replaced
 * the fill cells beneath them, so art bled through the text rows. The fix
 * is in the font itself: every letter tile now carries a navy backing index
 * (idx 1) under the white ink (idx 2), so a glyph cell IS an opaque box
 * cell. text_panel() still stamps the 9 box tiles (chars 96..104, 4bpp,
 * palette group 0) around the rect, and text_commit() fills leftover empty
 * cells (cleared cells and spaces, both tile 0) inside the rect with the
 * fill tile so spaces and gaps read as solid field. One layer, one map, one
 * DMA per frame: no cross-layer stride or palette games (see ISSUES #7).
 *---------------------------------------------------------------------------*/

/* Text palette group 0 (BG1 = font + panel): 0 = transparent, 1 = deep
 * navy (glyph backing + fill), 2 = white (glyph ink + light border line),
 * 3 = steel blue (mid border line), 4 = lime (health-pip fill), 5 = dark
 * green (health-pip outline). Words 6-15 stay zero.
 * NOTE: CGRAM words are SNES format xBBBBB_GGGGG_RRRRR (blue in the HIGH
 * bits). Writing RGB555-style constants here renders the wrong colors
 * (0x0866 looked "navy" in RGB555 but is dark maroon on the SNES).
 * Encode: (b << 10) | (g << 5) | r, channels 0-31. */
static const u16 text_pal_ext[16] = {
    0x0000, 0x5862, 0x7FFF, 0x6A08,
    0x63DC, 0x19E5, 0x5C83, 0x1594,   /* 6 = dither shade (one step
                                       * lighter than idx 1: r3 g4 b23);
                                       * 7 wood_mid (r20 g12 b5) */
    0x0CF4, 0x224C, 0x2688, 0x0888,   /* 8 wood_dark (r12 g7 b3),
                                       * 9 wood_hi (r28 g17 b8),
                                       * 10 wood_streak, 11 wood_knot */
    0x0000, 0x0000, 0x0000, 0x0000
};
/* SNES CGRAM is xBBBBB_GGGGG_RRRRR (blue in the HIGH bits), so
 * constants are (b<<10)|(g<<5)|r. idx 6 = lighter navy (panel
 * dither shade, near idx 1); 7-11 = wood shades (header plank +
 * wood-backed font). */




/* Draw an FFVI-style panel of w x h characters at (x, y) into the text
 * tilemap (scr_txt_font_map, 32x32 char units) around and between the
 * glyphs: call after text_overlay() (which clears the map) and before the
 * consoleDrawText() calls the panel backs. Palette group 0 = attr 0. */
static void text_panel(u8 x, u8 y, u8 w, u8 h)
{
    u16 *map = (u16 *)scr_txt_font_map;
    u16 *row, *p;
    u8 r, c;

    if (w < 2 || h < 2) return;
    if ((u8)(x + w) > 32) w = (u8)(32 - x);
    if ((u8)(y + h) > 28) h = (u8)(28 - y);

    /* PERF: the old per-cell 9-way border if/else + index recompute was the
     * frame-budget killer. tcc emitted ~300 instructions per cell (sep/rep
     * mode-switch serialization, ~1.8k cycles/cell measured), so a 22x9 panel
     * cost ~2 frames of lag per redraw. Instead: (1) fill the whole rect with
     * BOX_FILL in a tight branchless loop (one indexed store per cell, no
     * branching), then (2) stamp only the 58 border cells. Identical pixels,
     * a fraction of the work. Row base is hoisted per-row (*32 runs 9x, not
     * 198x). */
    for (r = 0; r < h; r++) {
        p = &map[(u16)((u16)y + r) * 32 + x];
        for (c = 0; c < w; c++)
            *p++ = dither_tile(r, c, h);
    }
    /* top + bottom rows, corners included */
    row = &map[(u16)y * 32 + x];
    row[0] = BOX_CTL;
    row[w - 1] = BOX_CTR;
    for (c = 1; c < w - 1; c++) row[c] = BOX_TOP;
    row = &map[(u16)((u16)y + h - 1) * 32 + x];
    row[0] = BOX_CBL;
    row[w - 1] = BOX_CBR;
    for (c = 1; c < w - 1; c++) row[c] = BOX_BOT;
    /* left + right columns between the corners */
    for (r = 1; r < h - 1; r++) {
        row = &map[(u16)((u16)y + r) * 32 + x];
        row[0] = BOX_LEFT;
        row[w - 1] = BOX_RIGHT;
    }
    if (panel_nrects < 8) {
        panel_rects[panel_nrects][0] = y;
        panel_rects[panel_nrects][1] = x;
        panel_rects[panel_nrects][2] = w;
        panel_rects[panel_nrects][3] = h;
        panel_nrects++;
    }
}

/* Forest OBJ set shares VRAM_SPRITE_TILES + OBJ palette group 0 with the
 * plant set (defined below, before forest_gfx_load). Uploading either set
 * must invalidate the other's loaded flag, or a re-entry renders the
 * previous scene's sprites (ISSUES #34: second forest visit showed
 * succulents because forest_gfx_loaded stayed set after the hub had
 * uploaded the plant sheet). */
static u8 forest_gfx_loaded = 0;
/* Banner sets share VRAM word 0x0000 (see clearcut/goodnight_gfx_load):
 * any other OBJ set upload must invalidate these, or a re-entry renders
 * the previous scene's tiles (#37 follow-up: second Clear Cut garbled). */
static u8 clearcut_gfx_loaded = 0;
static u8 goodnight_gfx_loaded = 0;

/* Sequenced channel-7 DMA helpers for OBJ set uploads. oamInitGfxSet
 * reprograms channel 7 for the palette DMA immediately after starting
 * the tile DMA, and the NMI text-map DMA (channel 0) can still be
 * pending when the upload starts: on deferred-DMA cores the tile DMA
 * then fires with palette regs or the text DMA with the banner's
 * $2116, garbling banner tiles and panel/text maps (ISSUES #37/#38
 * follow-up: corruption on SuperZSNES, clean on snes9x headless).
 * Here every transfer is bracketed by WaitForVBlank() so no $43xx /
 * $2116 / $2121 register is touched while a DMA is pending. */
/* Offset variant: the plant sheet's 32 KB halves can be packed
 * mid-bank by wlalink, so a link-time `symbol + 20480` in a pointer
 * table overflows 16 bits (.dw result 0x106E0, Dec 21). Adding the
 * offset here - with an explicit bank carry when the 16-bit address
 * wraps - is always safe. */
static void dma7_vram_off(const u8 *base, u16 off, u16 addr, u16 size)
{
    dmaMemory dm;
    dm.mem.p = (void *)base;
    dm.mem.c.addr = (u16)(dm.mem.c.addr + off);
    if (dm.mem.c.addr < off) dm.mem.c.bank++;
    /* Double-wait on both ends: a single WaitForVBlank can return
     * instantly on a stale NMI flag, reprogramming $43xx/$2116 while
     * the previous transfer is still pending (the second sprite in a
     * plant_window_load burst then lands as zeros, measured on
     * snes9x headless). First wait clears the stale flag. */
    WaitForVBlank();
    WaitForVBlank();
    REG_VMADDLH = addr;
    REG_DAS7LH = size;
    REG_A1T7LH = dm.mem.c.addr;
    REG_A1B7 = dm.mem.c.bank;
    REG_VMAIN = 0x80;        /* increment by 1 word */
    REG_DMAP7 = 1;           /* word increment */
    REG_BBAD7 = 0x18;        /* $2118 VRAM gate */
    REG_MDMAEN = HDMA_CHANNEL7;
    WaitForVBlank();
    WaitForVBlank();
}

static void dma7_vram(const u8 *src, u16 addr, u16 size)
{
    dma7_vram_off(src, 0, addr, size);
}

static void dma7_cgram(const u8 *src, u8 addr, u16 size)
{
    dmaMemory dm;
    dm.mem.p = (void *)src;
    WaitForVBlank();
    WaitForVBlank();
    REG_CGADD = addr;
    REG_DAS7LH = size;
    REG_A1T7LH = dm.mem.c.addr;
    REG_A1B7 = dm.mem.c.bank;
    REG_DMAP7 = 0;           /* byte increment, fixed $2122 */
    REG_BBAD7 = 0x22;        /* $2122 CGRAM gate */
    REG_MDMAEN = HDMA_CHANNEL7;
    WaitForVBlank();
    WaitForVBlank();
}

static void obj_set_upload(const u8 *til, u16 til_size,
                           const u8 *pal, u16 pal_size,
                           u8 pal_group, u16 addr)
{
    dma7_vram(til, addr, til_size);
    dma7_cgram(pal, (u8)(128 + 16 * pal_group), pal_size);
    REG_OBSEL = OBJ_SIZE16_L32 | (u8)(addr >> 13);
}

/* Plant sheet is 32x32 sprites (256x128, sprite-contiguous .pic via
 * repack_plant32.py): the hardware fetches a 32x32 sprite's 8x8
 * subtile at (c, r) as tile base + c + 16*r, so one sprite spans 52
 * tiles with a 64-tile pitch. The sheet lives in ROM and only the
 * distinct sprites a screen actually shows are DMA'd into the
 * 4-slot window at VRAM_PLANT_TILES: one 64-tile slot is 0x400
 * words (64 tiles x 16 words), so slots sit at 0x0080, 0x0480,
 * 0x0880, 0x0C00 - the last ending exactly at the 0x1000 art
 * boundary, and slot 0 clears the droplet tiles at 0x0000.
 * No screen shows
 * more than 4 distinct (family, stage) sprites. plant_gfx_load()
 * uploads only palette+OBSEL (OBJ_SIZE16_L32: LARGE = 32x32);
 * plant_window_load() uploads tiles. Both must run with the screen
 * force-blanked (dma7_* bracket vblank). */
#ifdef HAVE_PLANT_SHEET
#define PLANT_WIN_SLOTS 4
static u8 plant_win_idx[PLANT_WIN_SLOTS];
static u8 plant_win_n = 0;

static void plant_gfx_load(void)
{
    if (plant_gfx_loaded) return;
    dma7_cgram(&plant_stages_a_pal, 128,
               (u16)(&plant_stages_a_palend - &plant_stages_a_pal));
    REG_OBSEL = OBJ_SIZE16_L32 | (u8)(VRAM_PLANT_TILES >> 13);
    plant_gfx_loaded = 1;
    forest_gfx_loaded = 0;  /* plant palette just replaced the forest set */
    clearcut_gfx_loaded = 0;
    goodnight_gfx_loaded = 0;
}

/* Linker-resolved source/destination tables: runtime pointer walks
 * (src += 512) corrupted the bank byte on the second iteration
 * (measured Dec 20: bank FF -> zero VRAM), so both addresses come
 * from tables the linker fills in. */
/* Source stride is 2048 bytes (64 tiles) per sprite within each
 * 16-sprite half; offsets are applied at runtime (dma7_vram_off)
 * so no link-time symbol+offset can overflow 16 bits. */
static const u8 * const plant_base_tab[2] = {
    &plant_stages_a_til, &plant_stages_b_til
};
static const u16 plant_dst_tab[4] = { 0x0080, 0x0480, 0x0880, 0x0C00 };

/* Upload distinct sheet indices idxs[0..n-1] (n <= PLANT_WIN_SLOTS)
 * into window slots 0..n-1. No-op when the window already holds exactly
 * this set (hub/water redraw every frame). */
static void plant_window_load(const u8 *idxs, u8 n)
{
    u8 i;
    plant_gfx_load();
    if (plant_win_valid && plant_win_n == n)
    {
        for (i = 0; i < n; i++)
            if (plant_win_idx[i] != idxs[i]) break;
        if (i == n) return;
    }
    for (i = 0; i < n; i++)
    {
        /* 64 tiles x 32 B = 2048 B per slot (not 1024: that wrote
         * only rows 0-1 and left rows 2-3 stale, Dec 21). */
        dma7_vram_off(plant_base_tab[idxs[i] >> 4],
                (u16)((idxs[i] & 15) * 2048), plant_dst_tab[i], 2048);
        plant_win_idx[i] = idxs[i];
    }
    plant_win_n = n;
    plant_win_valid = 1;
}
#else
/* Fallback until the 32-sprite plant sheet is generated: every plant
 * renders as succulent_01 (plant_gfx_offset returns SPRITE_TILE_BASE). */
static void plant_gfx_load(void)
{
    if (plant_gfx_loaded) return;
    obj_set_upload(&succulent_01_til,
                   (u16)(&succulent_01_tilend - &succulent_01_til),
                   &succulent_01_pal,
                   (u16)(&succulent_01_palend - &succulent_01_pal),
                   0, VRAM_SPRITE_TILES);
    plant_gfx_loaded = 1;
    forest_gfx_loaded = 0;
    clearcut_gfx_loaded = 0;
    goodnight_gfx_loaded = 0;
}
#endif

#ifdef HAVE_DROPS_SHEET
/* Water droplet/splash sheet: 2 sprites (drop, splash) at VRAM word 0x0000
 * (OAM tile 0), OBJ palette group 1 (CGRAM 144-159) so the plant palette
 * in group 0 is untouched. */
static void drop_gfx_load(void)
{
    if (drop_gfx_loaded) return;
    obj_set_upload(&water_objs_til,
                   (u16)(&water_objs_tilend - &water_objs_til),
                   &water_objs_pal,
                   (u16)(&water_objs_palend - &water_objs_pal),
                   1, VRAM_DROP_TILES);
    drop_gfx_loaded = 1;
    clearcut_gfx_loaded = 0;   /* drop sheet shares VRAM 0x0000 with banners */
    goodnight_gfx_loaded = 0;
}
#else
static void drop_gfx_load(void) { /* no droplet sheet: glyph fallback */ }
#endif

/* Forest scene sprite set: tree + stump sheet, its own 16-color OBJ palette.
 * Same VRAM slot and palette group as the plant set (see the flag above):
 * uploading the forest set invalidates plant_gfx_loaded so the hub
 * reloads the plant set + palette on the next draw. */
static void forest_gfx_load(void)
{
    if (forest_gfx_loaded) return;
    obj_set_upload(&forest_objs_til,
                   (u16)(&forest_objs_tilend - &forest_objs_til),
                   &forest_objs_pal,
                   (u16)(&forest_objs_palend - &forest_objs_pal),
                   0, VRAM_SPRITE_TILES);
    forest_gfx_loaded = 1;
    plant_invalidate();  /* forest set just replaced the plant set in VRAM */
    clearcut_gfx_loaded = 0;
    goodnight_gfx_loaded = 0;
}

/* Clear Cut banner (ISSUES #37): 64 16x16 sprites in a 128x128 sheet
 * (256 tiles = 0x1000 VRAM words). It must live at word 0x0000: at
 * VRAM_SPRITE_TILES (0x0800) it would span 0x0800-0x1800 and clobber
 * the first 128 BG2 art tiles (forest canopy/edge tiles - the garbled
 * top/bottom strips, #37 follow-up). 0x0000-0x1000 ends exactly at the
 * art region, and only shares the drop sheet's first 8 tiles, which
 * drop_gfx_loaded invalidation reloads. OBJ palette group 0, like the
 * forest + plant sets. Banner tile t (row-major over the 256x64 banner
 * canvas) is sheet sprite t, drawn at canvas position (t%16, t/16),
 * with gfxoffset 2*(t%8) + 32*(t/8) (OAM tile base 0). */
static void clearcut_gfx_load(void)
{
    if (clearcut_gfx_loaded) return;
    /* Two 4 KB halves (the plant sheet's size): a single 8 KB
     * oamInitGfxSet left the last ~2.3 KB of VRAM garbled (tiles
     * 183-255). obj_set_upload brackets each transfer with
     * WaitForVBlank() so no $43xx/$2116 register is touched while a
     * DMA is pending (see dma7_vram). */
    dma7_vram(&clearcut_banner_til, VRAM_DROP_TILES, 4096);
    dma7_vram(&clearcut_banner_til + 4096,
              (u16)(VRAM_DROP_TILES + 0x800), 4096);
    dma7_cgram(&clearcut_banner_pal, 128,
               (u16)(&clearcut_banner_palend - &clearcut_banner_pal));
    REG_OBSEL = OBJ_SIZE16_L32;
    clearcut_gfx_loaded = 1;
    plant_invalidate();
    forest_gfx_loaded = 0;
    drop_gfx_loaded = 0;
    goodnight_gfx_loaded = 0;
}

#define CLEARCUT_BANNER_Y 8

static void clearcut_banner_draw(void)
{
    u8 t;
    for (t = 0; t < 64; t++)
    {
        oamSet((u16)t * 4, (u16)((t % 16) * 16),
               (u16)(CLEARCUT_BANNER_Y + (t / 16) * 16), 3, 0, 0,
               (u16)(2 * (t % 8) + 32 * (t / 8)), 0);
        oamSetEx((u16)t * 4, OBJ_SMALL, OBJ_SHOW);
    }
    /* Hide the remaining OAM entries: clear_oam() only parks the first 8
     * in the legacy callers' pattern; make the whole table explicit. */
    for (t = 64; t < 128; t++)
    {
        oamSet((u16)t * 4, 255, 255, 0, 0, 0, 0, 0);
        oamSetEx((u16)t * 4, OBJ_SMALL, OBJ_HIDE);
    }
}

/* Goodnight banner (sleep screen): same OBJ-banner pattern as the Clear
 * Cut banner - 64 16x16 sprites at VRAM word 0x0000 (ends exactly at
 * the 0x1000 art boundary, so the cabin BG2 art is untouched), split
 * into two 4 KB DMA halves, OBJ palette group 0. Drawn over the cabin
 * instead of bare consoleDrawText (white-on-blue, no border). */
static void goodnight_gfx_load(void)
{
    if (goodnight_gfx_loaded) return;
    dma7_vram(&goodnight_banner_til, VRAM_DROP_TILES, 4096);
    dma7_vram(&goodnight_banner_til + 4096,
              (u16)(VRAM_DROP_TILES + 0x800), 4096);
    dma7_cgram(&goodnight_banner_pal, 128,
               (u16)(&goodnight_banner_palend - &goodnight_banner_pal));
    REG_OBSEL = OBJ_SIZE16_L32;
    goodnight_gfx_loaded = 1;
    plant_invalidate();
    forest_gfx_loaded = 0;
    drop_gfx_loaded = 0;
    clearcut_gfx_loaded = 0;
}

#define GOODNIGHT_BANNER_Y 8

static void goodnight_banner_draw(void)
{
    u8 t;
    for (t = 0; t < 64; t++)
    {
        oamSet((u16)t * 4, (u16)((t % 16) * 16),
               (u16)(GOODNIGHT_BANNER_Y + (t / 16) * 16), 3, 0, 0,
               (u16)(2 * (t % 8) + 32 * (t / 8)), 0);
        oamSetEx((u16)t * 4, OBJ_SMALL, OBJ_SHOW);
    }
    for (t = 64; t < 128; t++)
    {
        oamSet((u16)t * 4, 255, 255, 0, 0, 0, 0, 0);
        oamSetEx((u16)t * 4, OBJ_SMALL, OBJ_HIDE);
    }
}

/* Species -> art family (ISSUES #26/#27; art/jobs/README.md). 40 species
 * compress into 8 shape families x 4 growth stages = 32 sprites in one
 * 128x64 sheet (exactly 4 KB at VRAM 0x0800). Index order must match
 * species_name[]. Families: 0 rosette, 1 trailing, 2 columnar, 3 beaded,
 * 4 fuzzy/spotted, 5 flowering, 6 banded, 7 tree/caudex. */
static const u8 species_family[NUM_SPECIES] = {
    0, 2, 0, 5, 1, 5, 7, 3, 0, 3, 2, 6, 1, 7, 5, 3, 7, 6, 6, 4,
    0, 0, 6, 1, 1, 2, 6, 2, 2, 7, 6, 3, 2, 4, 2, 7, 5, 4, 0, 7
};

/* Catalog shape-family names (index = species_family entry) */
static const char *family_name[8] = {
    "Rosette", "Trailing", "Columnar", "Beaded",
    "Fuzzy", "Flowering", "Banded", "Tree/Caudex"
};


/* SPEC 6: species/stage -> sprite tile offset. Sheet index = family*4 +
 * stage (0 leaf cutting in a glass jar, 1 sprout, 2 young, 3 bloom).
 * The window loader uploads distinct indices into 64-tile slots at
 * VRAM_PLANT_TILES, so the offset is (VRAM_PLANT_TILES/16) + 64*slot. */
static u16 plant_gfx_offset(u8 species, u8 stage)
{
#ifdef HAVE_PLANT_SHEET
    u8 fam;
    u8 idx;
    u8 i;
    if (species >= NUM_SPECIES) species = 0;
    if (stage > 3) stage = 3;
    fam = species_family[species];
    idx = (u8)(fam * 4 + stage);
    for (i = 0; i < plant_win_n; i++)
        if (plant_win_idx[i] == idx)
            return (u16)((VRAM_PLANT_TILES / 16) + 64 * i);
    return (VRAM_PLANT_TILES / 16);   /* not window-loaded; should not happen */
#else
    (void)species;
    (void)stage;
    return SPRITE_TILE_BASE;
#endif
}

static void draw_plant_sprite(u16 id, u8 loc, u8 sp, u8 st, u8 row, u8 col,
                              u8 hflip)
{
    (void)row;
#ifdef HAVE_PLANT_SHEET
    oamSet(id, (u16)(loc_slot_x_at(loc, col) - 16),
           (u16)(loc_slot_y_at(loc) - 32), 3,
           hflip, 0, plant_gfx_offset(sp, st), 0);
    oamSetEx(id, OBJ_LARGE, OBJ_SHOW);
#else
    oamSet(id, (u16)(loc_slot_x_at(loc, col) - 8),
           (u16)(loc_slot_y_at(loc) - 16), 3,
           hflip, 0, plant_gfx_offset(sp, st), 0);
    oamSetEx(id, OBJ_SMALL, OBJ_SHOW);
#endif
}

/* Draw up to 8 plant sprites for one page of a location (hub + water
 * animation). Page p shows slots p*8 .. p*8+7; locations with <= 8 slots
 * have a single page. OAM entries 8+ are left untouched here (water
 * droplets own them during WATER_ANIM). */
static void draw_loc_sprites(u8 loc, u8 page)
{
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 first = (u8)(page * 8);
    u8 sprite_idx = 0;
    u8 slot, row, col, sp, st;
    u8 idx, i;

#ifdef HAVE_PLANT_SHEET
    /* Upload the distinct (family,stage) sprites this page shows into
     * the window before drawing any of them. */
    {
        u8 idxs[PLANT_WIN_SLOTS];
        u8 nidx = 0;
        for (slot = first; slot < slots; slot++)
        {
            sp = save->plants[offset + slot];
            if (sp == 0 || sp >= NUM_SPECIES) continue;
            st = save->stages[offset + slot];
            if (st > 3) st = 3;
            idx = (u8)(species_family[sp] * 4 + st);
            /* dedup: only append when not already collected */
            i = 0;
            while (i < nidx && idxs[i] != idx) i++;
            if (i == nidx && nidx < PLANT_WIN_SLOTS)
                idxs[nidx++] = idx;
        }
        plant_window_load(idxs, nidx);
    }
#else
    plant_gfx_load();
#endif

    for (slot = first; slot < slots && sprite_idx < 8; slot++)
    {
        sp = save->plants[offset + slot];
        if (sp == 0) continue;

        st = save->stages[offset + slot];
        row = slot / GRID_COLS;
        col = slot % GRID_COLS;
        if (row >= 2) row = 1;
        if (col >= GRID_COLS) col = GRID_COLS - 1;

        draw_plant_sprite(sprite_idx * 4, loc, sp, st, row, col, 0);
        sprite_idx++;
    }

    for (slot = (u8)sprite_idx; slot < 8; slot++)
    {
        oamSet(slot * 4, 255, 255, 0, 0, 0, 0, 0);
        oamSetEx(slot * 4, OBJ_SMALL, OBJ_HIDE);
    }
}

/*===============================================================================
 * Hub flow helpers
=================================================================================*/

static void hub_exit_to_main(void)
{
    /* Sub-mode exits do NOT reload the background: the art layer is
     * untouched by sub-modes, and hub_dirty would force a full tile+map
     * re-upload (black flash + hitch) on every B-exit (review R-19).
     * Only travel / hub entry sets hub_dirty. */
    hub_mode = HUB_MODE_MAIN;
}

static void enter_hub(void)
{
    hub_mode = HUB_MODE_MAIN;
    menu_cursor = MENU_ARRANGE;
    hub_page = 0;
    hub_dirty = 1;
    reveal_timer = 180;
    reveal_loc = save->current_loc;
    reveal_new = 0;
    game_state = STATE_HUB;
}

/* Travel to the next/previous unlocked location (SPEC 5 scene switching) */
static void travel_loc(s8 dir)
{
    u8 loc = save->current_loc;
    u8 i;

    for (i = 0; i < NUM_LOCATIONS; i++)
    {
        loc = (u8)((loc + dir + NUM_LOCATIONS) % NUM_LOCATIONS);
        if (is_loc_unlocked(loc)) break;
    }

    if (loc == save->current_loc) return;

    save->current_loc = loc;
    hub_page = 0;
    hub_dirty = 1;
    reveal_timer = 180;
    reveal_loc = loc;
    /* One-shot: announce an unlock day once, not on every revisit (R-09). */
    reveal_new = (u8)(save->day == location_unlock_day[loc] &&
                      !(save->seen_mask & (u8)(1 << loc)));
    if (reveal_new)
    {
        save->seen_mask |= (u8)(1 << loc);
        save_game(save_slot);
    }
}

/*===============================================================================
 * Title screen (non-blocking state machine)
=================================================================================*/

static void title_enter(void)
{
    title_substate = 0;
    title_cursor = 0;
    music_playing = 0;
    /* Park every OAM entry: the Goodnight banner's sprites would
     * otherwise persist over the title art (title case 0 reloads BG
     * only, and case 1 draws no OAM). */
    clear_oam();
}

static void title_update(void)
{
    u16 pads = padsDown(0);
    u8 i;
    u8 has;

    switch (title_substate)
    {
        case 0: /* Reload title art + (re)start music */
            /* The sound driver was booted and the module loaded once in
             * main(); spcBoot() must not be called again because it clears
             * NMITIMEN and would hang WaitForVBlank(). */
            if (!music_playing)
            {
                if (music_module != MOD_POCKET_BOTANICA_GARDEN)
                {
                    spcStop();
                    spcLoad(MOD_POCKET_BOTANICA_GARDEN);
                    music_module = MOD_POCKET_BOTANICA_GARDEN;
                }
                spcPlay(0);
                spcSetModuleVolume(100);
                music_playing = 1;
            }

            /* Title art on BG2, palette group 1 (CGRAM 16-31),
             * tiles 0x1000 (shared with the hub art region; the title is
             * boot-only), map 0x6800, palette nibble patched to 1.
             * BG1 remains the text layer.
             * VRAM writes are ignored during active display, so force-blank
             * while uploading. */
            setScreenOff();
            bgInitTileSet(1, &title_bg_til, &title_bg_pal, 1,
                          (&title_bg_tilend - &title_bg_til),
                          (&title_bg_palend - &title_bg_pal),
                          BG_16COLORS, VRAM_TITLE_TILES);
            dmaCopyVram((u8 *)ui_box_tiles, VRAM_BOX_TILES,
                        sizeof(ui_box_tiles));   /* re-stamp panel tiles */
#ifdef HAVE_WOOD_TILES
            upload_wood_tiles();
#endif
            {
                const u8 *src = (const u8 *)&title_bg_map;
                u16 size = (u16)((u8 *)&title_bg_mapend - (u8 *)&title_bg_map);
                map_copy_patch_pal(src, size);
            }
            bgInitMapSet(1, art_map_buf,
                         (u16)((u8 *)&title_bg_mapend - (u8 *)&title_bg_map),
                         SC_32x32, VRAM_ART_MAP);
            bgSetEnable(1);              /* sleep's clear_bg() disables BG2 */
            setScreenOn();

            /* Wipe the text map once for the title screen: the previous
             * state (or the previous boot) may have left panel cells in
             * it. Case 1 draws no text, so it does not clear per-frame -
             * idle frames then skip the text DMA and the loop runs at
             * the full 60 Hz. */
            text_overlay();

            title_substate = 1;
            break;

        case 1: /* Title, wait for button. The supplied title art already
                   contains the logo and "Press Any Button To Start", so the
                   text layer is cleared (once, by case 0 or by the KEY_B
                   return from case 2) and left empty. Nothing is drawn
                   here, so no per-frame text_overlay(): idle frames skip
                   the text DMA and the loop runs at the full 60 Hz. */
            if (pads & (KEY_A | KEY_START))
            {
                title_cursor = 0;
                title_substate = 2;
            }
            break;

        case 2: /* Save slot select */
        {
            /* Retained mode: redraw only when the content changed (cursor
             * move, or first entry - text_screen_sync() invalidates on entry).
             * Idle frames skip the 2 KB clear + panel + text entirely. */
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                text_overlay();
                text_panel(5, 7, 22, 9);     /* centered: (32-22)/2 = 5 */
                consoleDrawText(7, 8, "Choose a save slot:");

                for (i = 0; i < 2; i++)
                {
                    has = slot_probe_day(i);
                    if (i == title_cursor)
                    {
                        if (has) consoleDrawText(7, 10 + i, "Slot %d: Day %d", i + 1, has);
                        else consoleDrawText(7, 10 + i, "Slot %d: empty", i + 1);
                    }
                    else
                    {
                        if (has) consoleDrawText(9, 10 + i, "Slot %d: Day %d", i + 1, has);
                        else consoleDrawText(9, 10 + i, "Slot %d: empty", i + 1);
                    }
                }
                consoleDrawText(6, 14, "A: choose   B: back");
            }

            /* A cursor move changes the display; invalidate so the next frame
             * redraws. (B/A exits are covered by text_screen_sync().) */
            if (pads & (KEY_UP | KEY_DOWN)) text_invalidate();

            if (pads & KEY_UP)
            {
                title_cursor = 1 - title_cursor;
            }
            else if (pads & KEY_DOWN)
            {
                title_cursor = 1 - title_cursor;
            }
            else if (pads & KEY_B)
            {
                text_overlay();   /* wipe the slot UI before case 1 redraws nothing */
                title_substate = 1;
            }
            else if (pads & KEY_A)
            {
                save_slot = title_cursor;
                save = &saves[save_slot];
                has = slot_probe_day(save_slot);
                if (has)
                {
                    title_substate = 3;
                }
                else
                {
                    new_save();
                    save_game(save_slot);
                    rand_state = (u16)(save->day * 1000 + 42);
                    enter_hub();
                }
            }
            break;
        }

        case 3: /* Continue or new game for the chosen slot */
        {
            /* Static screen: drawn once on entry (text_screen_sync()
             * invalidates on the 2->3 transition), then idle frames skip the
             * redraw entirely. No in-screen cursor, so no manual invalidate. */
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                has = slot_probe_day(save_slot);
                text_overlay();
                text_panel(2, 9, 28, 5);
                consoleDrawText(4, 10, "Slot %d: Day %d", save_slot + 1, has);
                consoleDrawText(4, 12, "A: Continue   B: New game");
            }

            if (pads & KEY_A)
            {
                load_game(save_slot);
                seed_rng();
                enter_hub();
            }
            else if (pads & KEY_B)
            {
                /* Confirm before destroying an existing save (R-14). */
                title_substate = 4;
            }
            break;
        }

        case 4: /* Erase confirmation for a non-empty slot */
        {
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                has = slot_probe_day(save_slot);
                text_overlay();
                text_panel(2, 9, 28, 5);
                consoleDrawText(4, 10, "Slot %d: Day %d", save_slot + 1, has);
                consoleDrawText(4, 12, "Erase?  A: yes   B: no");
            }
            if (pads & KEY_A)
            {
                new_save();
                save_game(save_slot);
                seed_rng();
                enter_hub();
            }
            else if (pads & KEY_B)
            {
                title_substate = 3;
            }
            break;
        }
    }
}

/*===============================================================================
 * Hub screen (dispatches to the active mode)
=================================================================================*/

static void hub_update(void)
{
    if (hub_dirty)
    {
        load_location_bg(save->current_loc);
        hub_dirty = 0;
    }

    /* Reveal banner timer ticks every frame in EVERY hub mode (side effect,
     * outside the gated render and outside the mode switch, so entering a
     * sub-mode no longer freezes it - review R-10); only the crossing to 0 -
     * the banner disappearing - changes the display, so invalidate then. */
    if (reveal_timer > 0)
    {
        reveal_timer--;
        if (reveal_timer == 0) text_invalidate();
    }

    switch (hub_mode)
    {
        case HUB_MODE_ARRANGE:
            arrange_update();
            break;
        case HUB_MODE_WATER:
            water_update();
            break;
        case HUB_MODE_SHOP:
            shop_update();
            break;
        case HUB_MODE_ENC:
            enc_update();
            break;
        default:
            hub_main_update();
            break;
    }
}

/* Main hub menu. Bug 2 fix: input is sampled exactly once per frame here
 * (padsDown = fresh presses), then the screen is rendered. If a mode is
 * entered we return before rendering the (now stale) menu. */
static void hub_main_update(void)
{
    u16 pads = padsDown(0);
    u8 i;
    u8 cur_loc = save->current_loc;

    /* Menu cursor */
    if (pads & KEY_UP)
    {
        menu_cursor--;
        if (menu_cursor >= MENU_COUNT) menu_cursor = MENU_COUNT - 1;
    }
    if (pads & KEY_DOWN)
    {
        menu_cursor++;
        if (menu_cursor >= MENU_COUNT) menu_cursor = 0;
    }

    /* A: enter the selected mode */
    if (pads & KEY_A)
    {
        switch (menu_cursor)
        {
            case MENU_ARRANGE:
                arrange_enter();
                break;
            case MENU_WATER:
                water_enter();
                break;
            case MENU_SHOP:
                shop_enter();
                break;
            case MENU_ENC:
                enc_enter();
                break;
            case MENU_FOREST:
                forest_enter();
                break;
            case MENU_SLEEP:
                sleep_enter();
                break;
        }
        return; /* state changed; skip render */
    }

    /* L/R: travel between unlocked locations (replaces the old
     * off-screen-menu L/R shortcuts, now that the menu is on-screen) */
    if (pads & KEY_L) travel_loc(-1);
    if (pads & KEY_R) travel_loc(+1);

    /* Retained mode: a cursor move or travel changes the display; invalidate
     * so the next frame redraws. (Mode entry returned above; text_screen_sync()
     * covers hub_mode/game_state transitions.) */
    if (pads & (KEY_UP | KEY_DOWN | KEY_L | KEY_R)) text_invalidate();

    /* Render: plants as sprites (up to 8), menu as text. Sprites are cheap and
     * depend on the current location, so refresh them every frame; only the
     * text layer (the expensive part) is gated. */
    clear_oam();
    draw_loc_sprites(cur_loc, hub_page);

    if (text_needs_draw())
    {
        text_gen_drawn = text_gen;
        /* Bug 4 fix: consoleDrawText coordinates are character units
         * (32 cols x 28 rows, 0..31 / 0..27). v0.4 drew the menu at rows
         * 24..29, putting "Forest" and "Sleep" off-screen. Menu now sits
         * at rows 20..25. */
        text_overlay();
        /* Wood-plank header banner (rows 0-2, cols 3-28): inset so
         * the plank never covers the corner flower/leaf ornaments on
         * the background art (dense ornament pixels end at x=25
         * left, start at x=231 right). End-cap tiles close the
         * plank ends; the body alternates HDR_FILL / HDR_FILL_B so
         * board seams show every few columns. The glyph row is
         * written cell-by-cell into the text map (tile =
         * VRAM_HEADER_FONT_IDX + charset index); spaces keep the
         * plank tile so no art bleeds through. Compact format
         * fits the 24 glyph cells, e.g. "DAY 12 DEW:45 WINDOWSILL"
         * (longer strings truncate from the right). */
        {
            u16 *hmap = (u16 *)scr_txt_font_map;
            u8 cx;
            char hdr[40];
            u8 hi;
#ifdef HAVE_WOOD_TILES
            /* Comfy-generated plank texture: top/bottom rows are
             * texture tiles (cx-3 into the 32-wide strip); space
             * cells in the glyph row use texture mid tiles. */
            for (cx = 4; cx <= 27; cx++)
            {
                hmap[cx] = (u16)(WOOD_TOP_BASE + (cx - 3));
                hmap[32 + cx] = (u16)(WOOD_MID_BASE + ((cx - 3) & 7));
                hmap[64 + cx] = (u16)(WOOD_BOT_BASE + (cx - 3));
            }
#else
            for (cx = 4; cx <= 27; cx++)
            {
                hmap[cx] = HDR_TOP;
                /* Three plank tones: HDR_FILL, HDR_FILL_C (darker
                 * grain), HDR_FILL_B (board seam on the right edge)
                 * - boards read as separate planks, not one field. */
                hmap[32 + cx] = ((cx % 3) == 2) ? HDR_FILL_B :
                                ((cx % 3) == 1) ? HDR_FILL_C : HDR_FILL;
                hmap[64 + cx] = HDR_BOT;
            }
#endif
            hmap[3] = HDR_END;          hmap[32 + 3] = HDR_END;
            hmap[64 + 3] = HDR_END;
            hmap[28] = HDR_END_R;          /* mirrored right cap */
            hmap[32 + 28] = HDR_END_R;
            hmap[64 + 28] = HDR_END_R;
            hi = 0;
            hdr[hi++] = 'D'; hdr[hi++] = 'A'; hdr[hi++] = 'Y'; hdr[hi++] = ' ';
            hi = (u8)(hi + append_u16(hdr + hi, save->day));
            hdr[hi++] = ' '; hdr[hi++] = 'D'; hdr[hi++] = 'E';
            hdr[hi++] = 'W'; hdr[hi++] = ':';
            hi = (u8)(hi + append_u16(hdr + hi, save->dew));
            hdr[hi++] = ' ';
            {
                const char *sn = loc_short[cur_loc];
                while (*sn && hi < 38) hdr[hi++] = *sn++;
            }
            hdr[hi] = 0;
            cx = 4;
            for (hi = 0; hdr[hi] != 0 && cx <= 27; hi++)
            {
                u8 li = header_char_index((u8)hdr[hi]);
                if (li != 0xFF && hdr[hi] != ' ')
                    hmap[32 + cx] = (u16)(VRAM_HEADER_FONT_IDX + li);
                cx++;
            }
        }
        text_panel(1, 19, 25, 9);           /* menu + footer */
        for (i = 0; i < MENU_COUNT; i++)
        {
            if (i == menu_cursor) {
                consoleDrawText(2, 20 + i, ">");
                consoleDrawText(4, 20 + i, (char *)menu_text[i]);
            } else {
                consoleDrawText(4, 20 + i, (char *)menu_text[i]);
            }
        }
        consoleDrawText(2, 26, "A: select   L/R: travel");   /* row 27 = panel border */

        /* Location reveal banner (SPEC 5): directly below the wood
         * header (rows 0-2), name only - no dashes, one interior
         * line (h=3), or two when an unlock is announced. Centered
         * in the 26-wide panel (interior cols 4..27). */
        if (reveal_timer > 0)
        {
            const char *nm = (const char *)location_name[reveal_loc];
            u8 nl = (u8)strlen(nm);
            u8 tx = (u8)(4 + (24 - nl) / 2);
            if (reveal_new)
            {
                text_panel(3, 3, 26, 4);
                consoleDrawText(tx, 4, (char *)nm);
                consoleDrawText(4, 5, "New location unlocked!");
            }
            else
            {
                text_panel(3, 3, 26, 3);
                consoleDrawText(tx, 4, (char *)nm);
            }
        }
    }

}

/*===============================================================================
 * Arrange mode (SPEC 1)
=================================================================================*/

static void arrange_enter(void)
{
    arrange_sub = ARRANGE_IDLE;
    arrange_cur = 0;
    arrange_seed_cur = 0;
    hub_mode = HUB_MODE_ARRANGE;
}

/* D-pad grid navigation for arrange_cur (shared by IDLE and SELECT) */
static void arrange_grid_nav(u16 pads, u8 slots)
{
    if (pads & KEY_LEFT)
    {
        if (arrange_cur % GRID_COLS == 0) arrange_cur += (u8)(GRID_COLS - 1);
        else arrange_cur--;
    }
    if (pads & KEY_RIGHT)
    {
        if (arrange_cur % GRID_COLS == GRID_COLS - 1) arrange_cur -= (u8)(GRID_COLS - 1);
        else arrange_cur++;
    }
    if (pads & KEY_UP)
    {
        if (arrange_cur >= GRID_COLS) arrange_cur -= GRID_COLS;
        else arrange_cur %= GRID_COLS;
    }
    if (pads & KEY_DOWN)
    {
        /* Wrap to the same column of the FIRST row (symmetric with UP);
         * the old wrap jumped to the first slot of the LAST row, so a
         * second DOWN was a no-op (review R-08). */
        if (arrange_cur + GRID_COLS < slots) arrange_cur += GRID_COLS;
        else arrange_cur = (u8)(arrange_cur % GRID_COLS);
    }
}

static void arrange_render(void)
{
    u8 loc = save->current_loc;
    u8 slots = location_slots[loc];
    u8 offset = get_slot_offset(loc);
    u8 cell, r, c;
    u8 sp, st;
    u8 nseeds;

    clear_oam();
    text_overlay();
    /* Panels must not overlap and text must stay inside the interior
     * (x+1..x+w-2, y+1..y+h-2): header rows 0-3 (interior 1-2), grid
     * row 4-6 (interior 5 - one row of 4 slots), info rows 8-18
     * (interior 9-17), footer rows 20-22 (interior 21). */
    text_panel(1, 0, 30, 4);            /* header: border + 2 rows + border */
    text_panel(1, 4, 30, 3);            /* slot grid (one row) */
    text_panel(1, 8, 30, 11);           /* info / substate / seed list */
    text_panel(1, 20, 30, 3);           /* footer */
    consoleDrawText(2, 1, "Arrange: %s", location_name[loc]);
    consoleDrawText(2, 2, "Dew: %d   Day %d", save->dew, save->day);

    /* Slot grid: 4 cols x 5 rows, 6-char cells (rows 5..9) */
    for (cell = 0; cell < GRID_ROWS * GRID_COLS; cell++)
    {
        if (cell >= slots) break;
        r = cell / GRID_COLS;
        c = cell % GRID_COLS;
        sp = save->plants[offset + cell];

        if (sp != 0)
        {
            char code[4];
            st = save->stages[offset + cell];
            species_code(sp, code);
            if (cell == arrange_cur && arrange_sub != ARRANGE_PLANT)
                consoleDrawText(4 + c * 6, 5 + r, "[%s%d]", code, st);
            else
                consoleDrawText(4 + c * 6, 5 + r, " %s%d ", code, st);
        }
        else if (cell == arrange_cur && arrange_sub != ARRANGE_PLANT)
        {
            consoleDrawText(4 + c * 6, 5 + r, "[    ]");
        }
    }

    /* Plant info panel (SPEC 1) */
    sp = save->plants[offset + arrange_cur];
    if (sp != 0)
    {
        st = save->stages[offset + arrange_cur];
        consoleDrawText(2, 10, "Slot %d: %s", arrange_cur, species_name[sp]);
        consoleDrawText(2, 11, "Stage: %s  Adj: +%d/day",
                        stage_text[st], slot_adj_count(loc, arrange_cur));
    }
    else
    {
        consoleDrawText(2, 10, "Slot %d: empty", arrange_cur);
    }

    /* Substate panels */
    if (arrange_sub == ARRANGE_SELECT)
    {
        consoleDrawText(2, 13, "Moving slot %d ...", arrange_src);
        consoleDrawText(2, 14, "A: pick target   B: cancel");
    }
    else if (arrange_sub == ARRANGE_PLACE)
    {
        consoleDrawText(2, 13, "Swap slots %d and %d?", arrange_src, arrange_cur);
        consoleDrawText(2, 14, "A: confirm   B: cancel");
    }
    else if (arrange_sub == ARRANGE_PLANT)
    {
        u8 k;
        u8 idx;
        u8 ss;

        consoleDrawText(2, 13, "Plant seeds:");
        nseeds = seed_count_in_stock();
        if (nseeds == 0)
        {
            consoleDrawText(2, 14, "No seeds! Visit the Shop.");
        }
        else
        {
            for (k = 0; k < 4 && k < nseeds; k++)
            {
                char code[4];
                idx = (u8)((arrange_seed_cur + k) % nseeds);
                ss = nth_seed_in_stock(idx);
                species_code(ss, code);
                if (k == 0)
                    consoleDrawText(2, 14 + k, "> %s x%d", code, save->seed_stock[ss]);
                else
                    consoleDrawText(4, 14 + k, "  %s x%d", code, save->seed_stock[ss]);
            }
        }
    }

    consoleDrawText(2, 21, "D: move   A: act   B: back");

}

static void arrange_update(void)
{
    u16 pads = padsDown(0);
    u8 slots = location_slots[save->current_loc];
    u8 offset = get_slot_offset(save->current_loc);
    u8 nseeds;
    u8 sp_a;
    u8 st_a;
    u8 sp;

    if (arrange_cur >= slots) arrange_cur = slots - 1;

    if (arrange_sub == ARRANGE_IDLE)
    {
        arrange_grid_nav(pads, slots);

        if (pads & KEY_A)
        {
            if (save->plants[offset + arrange_cur] != 0)
            {
                arrange_src = arrange_cur;
                arrange_sub = ARRANGE_SELECT;
            }
            else
            {
                arrange_sub = ARRANGE_PLANT;
            }
        }
        else if (pads & KEY_B)
        {
            hub_exit_to_main();
            return;
        }
    }
    else if (arrange_sub == ARRANGE_SELECT)
    {
        arrange_grid_nav(pads, slots);

        if (pads & KEY_A)
        {
            if (arrange_cur == arrange_src) arrange_sub = ARRANGE_IDLE;
            else arrange_sub = ARRANGE_PLACE;
        }
        else if (pads & KEY_B)
        {
            arrange_sub = ARRANGE_IDLE;
        }
    }
    else if (arrange_sub == ARRANGE_PLACE)
    {
        if (pads & KEY_A)
        {
            /* Swap plants between source and target slots */
            sp_a = save->plants[offset + arrange_src];
            st_a = save->stages[offset + arrange_src];
            save->plants[offset + arrange_src] = save->plants[offset + arrange_cur];
            save->stages[offset + arrange_src] = save->stages[offset + arrange_cur];
            save->plants[offset + arrange_cur] = sp_a;
            save->stages[offset + arrange_cur] = st_a;
            arrange_sub = ARRANGE_IDLE;
        }
        else if (pads & KEY_B)
        {
            arrange_sub = ARRANGE_IDLE;
        }
    }
    else /* ARRANGE_PLANT */
    {
        nseeds = seed_count_in_stock();

        if (pads & KEY_UP && nseeds != 0)
        {
            arrange_seed_cur--;
            if (arrange_seed_cur >= nseeds) arrange_seed_cur = (u8)(nseeds - 1);
        }
        if (pads & KEY_DOWN && nseeds != 0)
        {
            arrange_seed_cur++;
            if (arrange_seed_cur >= nseeds) arrange_seed_cur = 0;
        }
        if (pads & KEY_A && nseeds != 0)
        {
            sp = nth_seed_in_stock(arrange_seed_cur);
            save->plants[offset + arrange_cur] = sp;
            save->stages[offset + arrange_cur] = 0;
            save->seed_stock[sp]--;
            discover_species(sp);
            arrange_sub = ARRANGE_IDLE;
        }
        else if (pads & KEY_B)
        {
            arrange_sub = ARRANGE_IDLE;
        }
    }

    /* Retained mode: any press can move the cursor, change the substate or
     * change slot contents - all of those change the display, so a press
     * invalidates. Substate/hub_mode transitions are also covered by
     * text_screen_sync(); the B-exit returns above before rendering. */
    if (pads) text_invalidate();

    if (text_needs_draw())
    {
        text_gen_drawn = text_gen;
        arrange_render();
    }
}

/*===============================================================================
 * Water mode (SPEC 2)
=================================================================================*/

static void water_enter(void)
{
    water_sub = WATER_INIT;
    water_timer = 0;
    water_count = 0;
    water_dew = 0;
    water_seeds = 0;
    hub_mode = HUB_MODE_WATER;
}

/* Retained-mode water: the WATER_ANIM droplet animation would need a full
 * text redraw every frame for 45 frames (measured ~5 frames per full redraw
 * - far over budget). Instead the droplets are micro-updated: three cells
 * move every 4 frames (phase = water_timer/4), so each step writes one
 * space + one glyph cell straight into the WRAM text map and flags the map
 * dirty; text_commit() then DMAs the map. No memset, no panel re-stamp.
 *
 * water_prev_dr[] tracks the row each droplet was last drawn at, so a step
 * only rewrites cells that actually moved. It MUST be seeded to exactly the
 * rows water_render() drew (the ANIM branch below does this), or the first
 * micro step erases at stale rows - on ANIM entry that wrote spaces over the
 * header border and left permanent holes (ISSUES #25). */
#ifndef HAVE_DROPS_SHEET
static u8 water_prev_dr[3];
#endif

static void water_render(void)
{
    u8 loc = save->current_loc;
    u8 nplants = loc_plant_count(loc);
    u8 k;
    u8 dr;

    clear_oam();
    text_overlay();
    text_panel(1, 0, 30, 4);            /* header: border + 2 rows + border */
    text_panel(3, 9, 26, 5);            /* prompt / result */
    consoleDrawText(2, 1, "Water - %s", location_name[loc]);
    consoleDrawText(2, 2, "Dew: %d   Day %d", save->dew, save->day);

    if (water_sub == WATER_INIT)
    {
        if (get_bit(save->watered_today, loc))
        {
            consoleDrawText(4, 10, "Already watered today.");
            consoleDrawText(4, 12, "A/B: back");
        }
        else if (nplants == 0)
        {
            /* Watering an empty shelf would burn the day for 0 dew. */
            consoleDrawText(4, 10, "No plants here.");
            consoleDrawText(4, 12, "A/B: back");
        }
        else
        {
            consoleDrawText(4, 10, "Water %s?", location_name[loc]);
            consoleDrawText(4, 11, "%d plants: +1 dew each.", nplants);
            consoleDrawText(4, 12, "A: water   B: cancel");
        }
    }
    else if (water_sub == WATER_ANIM)
    {
        /* Plants + per-plant droplet sprites (HAVE_DROPS_SHEET): droplets
         * fall into the pot on OAM entries 8..15, splash on landing, then
         * the plant sways (hflip). OAM-only, so the text layer is
         * untouched during ANIM; water_anim_step() rewrites the entries
         * every frame. Without the sheet, fall back to the legacy "|"
         * glyph micro-updates, whose rows stay clear of both panels
         * (ISSUES #25: micro erasures inside a panel leave permanent
         * holes, since micro frames register no panel rects). */
        draw_loc_sprites(loc, 0);
#ifdef HAVE_DROPS_SHEET
        drop_gfx_load();
#else
        for (k = 0; k < 3; k++)
        {
            dr = (u8)(4 + ((water_timer / 4) + k) % 3);
            consoleDrawText(10 + k * 5, dr, "|");
            water_prev_dr[k] = dr;   /* seed tracker to what was drawn */
        }
#endif
        consoleDrawText(8, 11, "Watering...");
    }
    else /* WATER_RESULT */
    {
        if (water_count == 1)
            consoleDrawText(4, 10, "Watered 1 plant!");
        else
            consoleDrawText(4, 10, "Watered %d plants!", water_count);
        consoleDrawText(4, 11, "+%d dew   +%d seeds", water_dew, water_seeds);
        consoleDrawText(4, 12, "A: back");
    }

}

/* water_prev_dr[] is seeded by water_render()'s ANIM branch (see its
 * definition above water_enter) - single source of truth for what the
 * droplets were last drawn at. */

#ifndef HAVE_DROPS_SHEET
static void water_droplet_cell(u16 *map, u8 row, u8 col, u8 ch)
{
    map[(u16)row * 32 + (u16)col] = (ch == ' ') ? 0x2000
                                : (u16)((ch - 0x20) | 0x2000);
}
#endif

static void water_anim_step(u8 loc)
{
#ifdef HAVE_DROPS_SHEET
    /* Sprite droplets over page 0 (slots 0..7): OAM entries 0..7 are the
     * plants, 8..15 their droplets. Per plant, staggered by 3 frames from
     * ANIM entry: fall 16 frames (slot_y-48 -> slot_y-16, 2 px/frame),
     * splash 6 frames at the pot, then sway (hflip toggles every 4
     * frames) for the rest of the animation. Individual oamSet writes
     * are cheap; only clear_oam()+draw_loc_sprites() (full 128-entry
     * port writes) blew the frame budget, so plants are redrawn entry by
     * entry here instead. */
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 elapsed = (u8)(45 - water_timer);
    u8 i, row, col, sp, st, ft;

    for (i = 0; i < 8; i++)
    {
        if (i >= slots || save->plants[offset + i] == 0)
        {
            oamSet((u16)(8 + i) * 4, 255, 255, 0, 0, 0, 0, 0);
            oamSetEx((u16)(8 + i) * 4, OBJ_SMALL, OBJ_HIDE);
            continue;
        }
        sp = save->plants[offset + i];
        st = save->stages[offset + i];
        row = i / GRID_COLS;
        col = i % GRID_COLS;
        if (row >= 2) row = 1;
        if (col >= GRID_COLS) col = GRID_COLS - 1;

        if (elapsed < (u8)(i * 3))
        {
            /* Not started yet: plant normal, droplet hidden. */
            draw_plant_sprite(i * 4, loc, sp, st, row, col, 0);
            oamSet((u16)(8 + i) * 4, 255, 255, 0, 0, 0, 0, 0);
            oamSetEx((u16)(8 + i) * 4, OBJ_SMALL, OBJ_HIDE);
        }
        else
        {
            ft = (u8)(elapsed - i * 3);
            if (ft < 16)
            {
                draw_plant_sprite(i * 4, loc, sp, st, row, col, 0);
                oamSet((u16)(8 + i) * 4, (u16)(loc_slot_x_at(loc, col) - 8),
                       (u16)(loc_slot_y_at(loc) - 48 + (s16)ft * 2), 3, 0, 0,
                       (u16)(VRAM_DROP_TILES / 16), 1);
                oamSetEx((u16)(8 + i) * 4, OBJ_SMALL, OBJ_SHOW);
            }
            else if (ft < 22)
            {
                draw_plant_sprite(i * 4, loc, sp, st, row, col, 0);
                oamSet((u16)(8 + i) * 4, (u16)(loc_slot_x_at(loc, col) - 8),
                       (u16)(loc_slot_y_at(loc) - 16), 3, 0, 0,
                       (u16)(VRAM_DROP_TILES / 16 + 2), 1);
                oamSetEx((u16)(8 + i) * 4, OBJ_SMALL, OBJ_SHOW);
            }
            else
            {
                oamSet((u16)(8 + i) * 4, 255, 255, 0, 0, 0, 0, 0);
                oamSetEx((u16)(8 + i) * 4, OBJ_SMALL, OBJ_HIDE);
                draw_plant_sprite(i * 4, loc, sp, st, row, col,
                                  (u8)(((ft - 22) / 4) & 1));
            }
        }
    }
#else
    /* Legacy glyph fallback (no droplet sheet yet): micro-update three
     * "|" cells straight into the WRAM text map. Plants were drawn by
     * the ANIM-entry full render and OAM persists - do NOT rewrite OAM
     * here: a full clear_oam()+draw_loc_sprites pass pushed this step
     * over the frame budget (measured 2.0 f/iter with it, 1.0 without). */
    u16 *map = (u16 *)scr_txt_font_map;
    u8 ph = (u8)(water_timer / 4);
    u8 k, dr, col;
    u8 moved = 0;

    (void)loc;
    for (k = 0; k < 3; k++)
    {
        dr = (u8)(4 + ((ph + k) % 3));
        col = (u8)(10 + k * 5);
        if (dr != water_prev_dr[k])
        {
            water_droplet_cell(map, water_prev_dr[k], col, ' ');
            water_droplet_cell(map, dr, col, '|');
            water_prev_dr[k] = dr;
            moved = 1;
        }
    }
    if (moved) scr_txt_dirty = 1;
#endif
}

static void water_update(void)
{
    u16 pads = padsDown(0);
    u8 loc = save->current_loc;
    u8 offset = get_slot_offset(loc);
    u8 slots = location_slots[loc];
    u8 nplants = loc_plant_count(loc);
    u8 i;
    u8 sp;

    switch (water_sub)
    {
        case WATER_INIT:
            if (get_bit(save->watered_today, loc) || nplants == 0)
            {
                if (pads & (KEY_A | KEY_B))
                {
                    hub_exit_to_main();
                    return; /* back in hub_main_update; skip stale render */
                }
            }
            else
            {
                if (pads & KEY_A)
                {
                    /* Do the watering: +1 dew per plant, +1 per same-species
                     * adjacency pair; watered plants advance one stage;
                     * plants reaching stage 3 (mature) yield 1 seed. */
                    water_count = nplants;
                    water_dew = (u8)(nplants + loc_adj_pairs(loc));
                    water_seeds = 0;

                    for (i = 0; i < slots; i++)
                    {
                        sp = save->plants[offset + i];
                        if (sp == 0) continue;
                        if (save->stages[offset + i] < 3)
                        {
                            save->stages[offset + i]++;
                            if (save->stages[offset + i] == 3)
                            {
                                if (save->seed_stock[sp] < 99)
                                    save->seed_stock[sp]++;
                                water_seeds++;
                            }
                        }
                    }

                    save->dew += water_dew;
                    save->total_dew += water_dew;
                    set_bit(&save->watered_today, loc);
                    water_timer = 45;
                    water_sub = WATER_ANIM;
                    text_invalidate();   /* prompt -> watering screen */
                }
                else if (pads & KEY_B)
                {
                    hub_exit_to_main();
                    return; /* back in hub_main_update; skip stale render */
                }
            }
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                water_render();
            }
            break;

        case WATER_ANIM:
            water_timer--;
            if (water_timer == 0)
            {
                water_sub = WATER_RESULT;
                text_invalidate();       /* watering -> result screen */
            }
            else
            {
                water_anim_step(loc);
            }
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                water_render();   /* also seeds water_prev_dr to drawn rows */
            }
            break;

        case WATER_RESULT:
            if (pads & KEY_A)
            {
                hub_exit_to_main();
                return; /* back in hub_main_update; skip stale render */
            }
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                water_render();
            }
            break;
    }
}

/*===============================================================================
 * Shop mode (SPEC 3)
=================================================================================*/

static void shop_enter(void)
{
    u8 i, j;
    u8 tries;
    u8 idx;

    /* 5 random distinct seed items. The first 40 pool entries are
     * seeds; equipment (entries 40+) is hidden until its effects are
     * implemented - buying it only incremented counters nothing reads. */
    for (i = 0; i < SHOP_STOCK; i++)
    {
        idx = 0;
        for (tries = 0; tries < 64; tries++)
        {
            idx = rand_range(0, 39);
            for (j = 0; j < i; j++)
            {
                if (shop_items[j].type == shop_pool[idx].type &&
                    shop_items[j].id == shop_pool[idx].id)
                    break;
            }
            if (j >= i) break;
        }
        shop_items[i] = shop_pool[idx];
    }
    shop_cursor = 0;
    shop_msg[0] = 0;
    hub_mode = HUB_MODE_SHOP;
}

static void shop_action_buy(void)
{
    shop_item_t *item = &shop_items[shop_cursor];

    if (item->stock == 0)
    {
        str_copy(shop_msg, "Sold out.");
        return;
    }
    if (save->dew < item->price)
    {
        str_copy(shop_msg, "Not enough dew.");
        return;
    }

    save->dew -= item->price;
    item->stock--;

    switch (item->type)
    {
        case ITEM_SEED:
            if (save->seed_stock[item->id] < 99)
                save->seed_stock[item->id]++;
            break;
        case ITEM_POT:
            save->pots_owned++;
            break;
        case ITEM_SOIL:
            save->soils_owned++;
            break;
        case ITEM_FERT:
            save->fertilizer++;
            break;
        case ITEM_SCEN:
            save->scenery_owned++;
            break;
    }
    str_copy(shop_msg, "Purchased!");
}

static void shop_action_sell(void)
{
    shop_item_t *item = &shop_items[shop_cursor];
    u8 half;

    if (item->type != ITEM_SEED)
    {
        str_copy(shop_msg, "Seeds only.");
        return;
    }
    if (save->seed_stock[item->id] == 0)
    {
        str_copy(shop_msg, "No seeds to sell.");
        return;
    }

    /* Sell one duplicate seed at half price (rounded up) */
    half = (u8)((item->price + 1) / 2);
    save->seed_stock[item->id]--;
    save->dew += half;
    save->total_dew += half;
    str_copy(shop_msg, "Sold for ");
    str_append_u8(shop_msg + strlen(shop_msg), half);
    {
        const char *sfx = " dew.";
        char *p = shop_msg + strlen(shop_msg);
        while (*sfx) *p++ = *sfx++;
        *p = 0;
    }
}

static void shop_render(void)
{
    u8 i;
    u8 it;

    /* No merchant sprite: the plant stand-in at (16, 72) overlapped
     * the item-detail panel (OBJ priority 3 draws above the text
     * layer). Panels own the whole screen; merchant NPC art can come
     * back when it fits a dedicated area (see SPEC 3). */
    clear_oam();
    for (i = 0; i < 8; i++)
    {
        oamSet(i * 4, 255, 255, 0, 0, 0, 0, 0);
        oamSetEx(i * 4, OBJ_SMALL, OBJ_HIDE);
    }

    text_overlay();
    text_panel(1, 0, 9, 4);             /* header: border + 2 text rows */
    text_panel(1, 4, 17, 5);            /* merchant lines */
    text_panel(18, 2, 14, 7);           /* item list */
    text_panel(1, 9, 30, 3);            /* item detail */
    text_panel(1, 23, 26, 5);           /* message + footer */
    consoleDrawText(2, 1, "Shop");
    consoleDrawText(2, 2, "Dew: %d", save->dew);

    /* Keep the merchant's lines short so they stay left of the item list
     * (which starts at column 18). */
    consoleDrawText(2, 5, "> Hey there!");
    consoleDrawText(2, 6, "> Fresh stock.");
    consoleDrawText(2, 7, "> X sells seed.");

    /* Item list (right side): cursor at col 16, labels at col 18. Short
     * equipment names keep the labels inside the 32-column screen. */
    for (i = 0; i < SHOP_STOCK; i++)
    {
        it = shop_items[i].type;
        if (i == shop_cursor) consoleDrawText(19, 3 + i, ">");

        if (shop_items[i].stock == 0)
        {
            consoleDrawText(20, 3 + i, "(sold out)");
        }
        else if (it == ITEM_SEED)
        {
            char code[4];
            species_code(shop_items[i].id, code);
            consoleDrawText(20, 3 + i, "%s seed %dd", code, shop_items[i].price);
        }
        else
        {
            consoleDrawText(20, 3 + i, "%s %dd",
                            equip_short[it - ITEM_POT], shop_items[i].price);
        }
    }

    /* Details panel for the selected item */
    it = shop_items[shop_cursor].type;
    if (it == ITEM_SEED)
    {
        consoleDrawText(2, 10, "Grows into %s.", species_name[shop_items[shop_cursor].id]);
    }
    else
    {
        consoleDrawText(2, 10, (char *)equip_desc[it - ITEM_POT]);
    }

    if (shop_msg[0] != 0) consoleDrawText(2, 24, shop_msg);
    consoleDrawText(2, 25, "D:pick A:buy X:sell");
    consoleDrawText(2, 26, "B:leave");

}

static void shop_update(void)
{
    u16 pads = padsDown(0);

    if (pads & KEY_UP)
    {
        shop_cursor--;
        if (shop_cursor >= SHOP_STOCK) shop_cursor = SHOP_STOCK - 1;
        shop_msg[0] = 0;
    }
    if (pads & KEY_DOWN)
    {
        shop_cursor++;
        if (shop_cursor >= SHOP_STOCK) shop_cursor = 0;
        shop_msg[0] = 0;
    }

    if (pads & KEY_B)
    {
        hub_exit_to_main();
        return;
    }
    if (pads & KEY_A)
    {
        shop_action_buy();
    }
    else if (pads & KEY_X)
    {
        shop_action_sell();
    }

    /* Retained mode: cursor moves and buy/sell change the display. */
    if (pads) text_invalidate();

    if (text_needs_draw())
    {
        text_gen_drawn = text_gen;
        shop_render();
    }
}

/*===============================================================================
 * Encyclopedia (SPEC 4)
=================================================================================*/

static void enc_enter(void)
{
    enc_page = 0;
#ifdef HAVE_CATALOG_BG
    /* Dedicated display-board background + white-ink-only font. The
     * hub art and normal font are restored on B-exit (enc_update). */
    load_background(&catalog_bg_til, &catalog_bg_pal,
                    &catalog_bg_map,
                    (&catalog_bg_tilend - &catalog_bg_til),
                    (&catalog_bg_palend - &catalog_bg_pal),
                    (u16)((u8 *)&catalog_bg_mapend -
                          (u8 *)&catalog_bg_map));
    dma7_vram(ui_font_clear_bin, VRAM_FONT_TILES,
              sizeof(ui_font_clear_bin));
#endif
    hub_mode = HUB_MODE_ENC;
}

static void enc_draw_stages(void)
{
    u8 s;
    u16 x;

    consoleDrawText(2, 5, "Growth stages:");
    if (is_discovered(enc_page))
    {
#ifdef HAVE_PLANT_SHEET
        /* Window-load the four stages of this species first. */
        {
            u8 idxs[4];
            for (s = 0; s < 4; s++)
                idxs[s] = (u8)(species_family[enc_page] * 4 + s);
            plant_window_load(idxs, 4);
        }
#else
        plant_gfx_load();
#endif
        /* x centers the 32px sprite over the pot stands in the
         * dedicated background (pot centers 74/110/146/182); pot base
         * at y=68, on the shelf line. */
        for (s = 0; s < 4; s++)
        {
#ifdef HAVE_PLANT_SHEET
            x = (u16)(58 + s * 36);
            oamSet((u16)s * 4, x, 36, 3, 0, 0,
                   plant_gfx_offset(enc_page, s), 0);
            oamSetEx((u16)s * 4, OBJ_LARGE, OBJ_SHOW);
#else
            x = (u16)(66 + s * 36);
            oamSet((u16)s * 4, x, 48, 3, 0, 0,
                   plant_gfx_offset(enc_page, s), 0);
            oamSetEx((u16)s * 4, OBJ_SMALL, OBJ_SHOW);
#endif
        }
        /* Staggered rows: 36px pot spacing can't fit full words on
         * one row (Sprout is 48px wide). */
        consoleDrawText(7, 10, "Leaf");
        consoleDrawText(11, 11, "Sprout");
        consoleDrawText(16, 10, "Young");
        consoleDrawText(20, 11, "Bloom");
    }
    else
    {
        consoleDrawText(14, 7, "???");
    }
}

static void enc_draw_info(void)
{
    if (is_discovered(enc_page))
    {
        consoleDrawText(2, 14, (char *)species_name[enc_page]);
        consoleDrawText(2, 15, "Set %d   Family: %s",
                        enc_page / SET_SIZE + 1,
                        (char *)family_name[species_family[enc_page]]);
        consoleDrawText(2, 16, "Growth: 4 days to bloom");
        consoleDrawText(2, 18, (char *)species_desc[enc_page]);
    }
    else
    {
        consoleDrawText(2, 14, "???");
        consoleDrawText(2, 15, "Set %d   Undiscovered", enc_page / SET_SIZE + 1);
        consoleDrawText(2, 17, "Plant this species to");
        consoleDrawText(2, 18, "learn about it.");
    }
}

static void enc_render(void)
{
    clear_oam();
    text_overlay();
#ifdef HAVE_CATALOG_BG
    /* Dynamic text only, over the dedicated background art. */
    consoleDrawText(2, 1, "Vesey's Catalog");
    consoleDrawText(2, 3, "Page %d/40    Found: %d/40",
                    (u16)enc_page + 1, discovered_count());
    enc_draw_stages();
    enc_draw_info();
    consoleDrawText(2, 26, "L/R: page   B: back");
#else
    text_panel(1, 0, 30, 4);            /* header: title + page/Found */
    consoleDrawText(2, 1, "Vesey's Catalog");
    consoleDrawText(2, 2, "Page %d/40    Found: %d/40",
                    (u16)enc_page + 1, discovered_count());
    text_panel(1, 4, 30, 8);            /* stage row + captions */
    enc_draw_stages();
    text_panel(1, 12, 30, 12);          /* info */
    enc_draw_info();
    text_panel(1, 25, 30, 3);           /* footer */
    consoleDrawText(2, 26, "L/R: page   B: back");
#endif
}

static void enc_update(void)
{
    u16 pads = padsDown(0);

    if (pads & KEY_LEFT)
    {
        enc_page--;
        if (enc_page >= NUM_SPECIES) enc_page = NUM_SPECIES - 1;
    }
    if (pads & KEY_RIGHT)
    {
        enc_page++;
        if (enc_page >= NUM_SPECIES) enc_page = 0;
    }
    else if (pads & KEY_B)
    {
#ifdef HAVE_CATALOG_BG
        /* Restore the hub art and normal font (enc_enter swapped both). */
        dma7_vram(ui_font_bin, VRAM_FONT_TILES, sizeof(ui_font_bin));
        load_location_bg(save->current_loc);
#endif
        hub_exit_to_main();
        return;
    }

    /* Retained mode: page changes redraw the whole page. */
    if (pads) text_invalidate();

    if (text_needs_draw())
    {
        text_gen_drawn = text_gen;
        enc_render();
    }
}

/*===============================================================================
 * Forest minigame
=================================================================================*/

static void forest_enter(void)
{
    forest_tree_count = rand_range(4, 8);
    forest_substate = 0;
    /* Forest clearing scene (art/jobs/bg_forest_clearing.json, seed 0):
     * swap the art layer for the duration of the minigame. Both exit
     * paths (flee / clear-cut transition) set hub_dirty, so hub_update
     * reloads the location background on the way out. */
    load_background(&forest_clearing_til, &forest_clearing_pal, &forest_clearing_map,
                    (&forest_clearing_tilend - &forest_clearing_til),
                    (&forest_clearing_palend - &forest_clearing_pal),
                    (u16)((u8 *)&forest_clearing_mapend - (u8 *)&forest_clearing_map));
    game_state = STATE_FOREST;
}

/* Health pips under the standing trees, drawn on the text layer (BG1):
 * one 8x8 PIP_TILE cell per remaining chop. Erases both pip rows first
 * (they hold nothing else), then writes forest_health[i] pips under each
 * alive tree. Call on entry and after every chop - retained mode means
 * nothing else touches these cells, and text_commit() pushes the map on
 * the next frame. */
static void forest_draw_pips(void)
{
    u16 *map = (u16 *)scr_txt_font_map;
    u8 i;
    u8 k;

    for (i = 0; i < 32; i++) {
        map[PIP_ROW_BACK * 32 + i] = 0;
        map[PIP_ROW_FRONT * 32 + i] = 0;
    }
    for (i = 0; i < forest_tree_count && i < 8; i++) {
        u8 row;
        u8 col;
        if (!forest_alive[i]) continue;
        row = (u8)((forest_tree_y[i] + 16) >> 3);
        col = (u8)(forest_tree_x[i] >> 3);
        for (k = 0; k < forest_health[i]; k++)
            map[row * 32 + col + k] = PIP_TILE;
    }
    scr_txt_dirty = 1;
}

static void forest_update(void)
{
    u16 pads = padsDown(0);
    u8 i;

    switch (forest_substate)
    {
        case 0: /* Render initial forest state */
        {
            clear_oam();
            forest_gfx_load();

            /* Spawn trees */
            for (i = 0; i < 8; i++)
            {
                if (i < forest_tree_count) {
                    forest_health[i] = 3;
                    forest_alive[i] = 1;
                } else {
                    forest_alive[i] = 0;
                }
            }

            for (i = 0; i < forest_tree_count; i++)
            {
                oamSet(i * 4, forest_tree_x[i], forest_tree_y[i], 3, 0, 0, FOREST_TREE_GFX, 0);
                oamSetEx(i * 4, OBJ_SMALL, OBJ_SHOW);
            }
            for (i = forest_tree_count; i < 8; i++)
            {
                oamSet(i * 4, 255, 255, 0, 0, 0, 0, 0);
                oamSetEx(i * 4, OBJ_SMALL, OBJ_HIDE);
            }

            /* Console overlay */
            text_overlay();
            text_panel(3, 0, 19, 4);
            text_panel(3, 21, 10, 3);
            consoleDrawText(4, 1, "Forest Management");
            consoleDrawText(4, 2, "Press A to chop!");
            consoleDrawText(4, 22, "B = Flee");

            forest_draw_pips();

            forest_substate = 1;
            break;
        }

        case 1: /* Process input */
        {
            /* B: flee back to hub */
            if (pads & KEY_B)
            {
                clear_oam();
                plant_invalidate();  /* forest OBJ set/palette wins VRAM; hub reloads succulents */
                hub_dirty = 1;
                hub_mode = HUB_MODE_MAIN;
                game_state = STATE_HUB;
                return;
            }

            /* A: chop closest alive tree */
            if (pads & KEY_A)
            {
                /* Sentinel must exceed the largest reachable squared
                 * distance (~14.4k for the outermost static slot). 9999
                 * made tree 0 (11,840) and tree 6 (12,752) unselectable,
                 * so the last tree standing could never be chopped and
                 * CLEAR CUT was unreachable (review R-02 / ISSUES #11). */
                s16 closest_dist = 32767;
                s16 dx;
                s16 dy;
                s16 dist;

                forest_target = -1;

                for (i = 0; i < forest_tree_count; i++)
                {
                    if (!forest_alive[i]) continue;
                    dx = (s16)(forest_tree_x[i] + 8 - 128);
                    dy = (s16)(forest_tree_y[i] + 8 - 128);
                    dist = dx * dx + dy * dy;
                    if (dist < closest_dist) {
                        closest_dist = dist;
                        forest_target = (s8)i;
                    }
                }

                if (forest_target >= 0 && forest_alive[forest_target])
                {
                    u8 all_down;

                    forest_health[forest_target]--;
                    forest_draw_pips();  /* pips shrink with the tree's health */

                    if (forest_health[forest_target] <= 0)
                    {
                        forest_alive[forest_target] = 0;

                        /* Check if all trees down */
                        all_down = 1;
                        for (i = 0; i < forest_tree_count; i++)
                        {
                            if (forest_alive[i]) { all_down = 0; break; }
                        }

                        if (!all_down)
                        {
                            /* Chopped: swap the tree sprite for the stump
                             * in place (oamSetGfxOffset keeps the position;
                             * OBJ_HIDE would move it off-screen per the
                             * pvsneslib warning). */
                            oamSetGfxOffset((u16)forest_target * 4, FOREST_STUMP_GFX);
                        }
                        else
                        {
                            /* ALL TREES DOWN: award dew and enter the
                             * transition state (Bug 6 fix - v0.4 set
                             * forest_substate=2 which had no case and
                             * fell through to the hub reset). */
                            save->dew += forest_tree_count;
                            save->total_dew += forest_tree_count;
                            oamSetGfxOffset((u16)forest_target * 4, FOREST_STUMP_GFX);
                            plant_invalidate();  /* hub redraw reloads succulents */
                            transition_dew = forest_tree_count;
                            transition_type = TRANS_CLEARCUT;
                            transition_timer = 120;
                            jingle_wait = 160;
                            transition_dest = STATE_HUB;
                            game_state = STATE_TRANSITION;
                            return;
                        }
                    }
                }
            }
            break;
        }

        default:
            break;
    }
}

/*===============================================================================
 * Transition (Bug 6: STATE_TRANSITION is now actually entered/used)
=================================================================================*/

static void transition_update(void)
{
    u16 pads = padsDown(0);

    /* Retained mode: the celebration banner is static for the whole
     * transition; draw it once on entry (game_state change ->
     * text_screen_sync) and let the timer tick outside the gate. */
    if (transition_type == TRANS_CLEARCUT)
    {
        if (text_needs_draw())
        {
            text_gen_drawn = text_gen;
            /* Hide the stumps, then draw the programmatic wood-sign
             * banner (ISSUES #37) as 64 OBJ sprites over the forest
             * clearing. OBJ priority 3 renders above the text layer's
             * low-priority tiles (mode-1 BG1 Zl = D+11 < D+12), so the
             * stumps must go first (ISSUES #34); the dew count and
             * prompt stay on the text layer, below the banner. */
            clear_oam();
            clearcut_gfx_load();
            clearcut_banner_draw();
            text_overlay();
            /* Box the dew line + prompt (rows 9-14, interior 10-13):
             * bare consoleDrawText left them white-on-blue (#37
             * follow-up). Banner ends at y=71 (row 8), so no overlap. */
            text_panel(1, 9, 30, 6);
            {
                /* Center "Earned %d dew!" (transition_dew is a single
                 * digit: 4-8 trees) on row 10, below the banner. */
                char dew_text[24];
                dew_text[0] = 'E'; dew_text[1] = 'a'; dew_text[2] = 'r';
                dew_text[3] = 'n'; dew_text[4] = 'e'; dew_text[5] = 'd';
                dew_text[6] = ' ';
                dew_text[7] = (char)('0' + transition_dew);
                dew_text[8] = ' '; dew_text[9] = 'd'; dew_text[10] = 'e';
                dew_text[11] = 'w'; dew_text[12] = '!'; dew_text[13] = 0;
                consoleDrawText((u8)((32 - 13) / 2), 10, dew_text);
            }
            consoleDrawText(9, 13, "A: back to hub");
        }
    }

    if (jingle_wait > 0)
    {
        jingle_wait--;          /* let the jingle load + play first */
    }
    else if (pads & (KEY_A | KEY_B))
        transition_timer = 0;   /* skip the wait; A/B are edge-triggered,
                                 * so the chop press that entered the
                                 * transition does not count */
    else
        transition_timer--;
    if (transition_timer <= 0)
    {
        if (transition_dest == STATE_HUB)
        {
            /* Reload the hub art: the transition left the forest
             * clearing on BG2 (hub entry/travel reload it, but the
             * transition exit only flipped hub_mode). */
            load_location_bg(save->current_loc);
            hub_mode = HUB_MODE_MAIN;
            hub_dirty = 1;
        }
        game_state = transition_dest;
    }

}

/*===============================================================================
 * Sleep / Day Advance
=================================================================================*/

static void sleep_enter(void)
{
    sleep_substate = 0;
    sleep_timer = 0;
    game_state = STATE_SLEEP;
}

static void sleep_update(void)
{
    u16 pads = padsDown(0);
    u8 loc;

    switch (sleep_substate)
    {
        case 0: /* Show "Goodnight..." text */
        {
            /* Retained mode: draw once on entry (game_state change ->
             * text_screen_sync); the 90-frame wait needs no redraw. */
            if (sleep_timer == 0)
            {
                clear_oam();

                /* Night-sky banner over the cabin instead of bare
                 * white-on-blue text. Text layer is cleared (no text on
                 * this screen); the banner is OBJ priority 3, above BG2.
                 * With cabin art, load it on BG2 under the banner;
                 * without it, drop the art layer (BG2 off). */
                goodnight_gfx_load();
                goodnight_banner_draw();
                text_overlay();
#ifdef HAVE_SLEEP_CABIN
                load_background(&sleep_cabin_til, &sleep_cabin_pal,
                                &sleep_cabin_map,
                                (&sleep_cabin_tilend - &sleep_cabin_til),
                                (&sleep_cabin_palend - &sleep_cabin_pal),
                                (u16)((u8 *)&sleep_cabin_mapend -
                                      (u8 *)&sleep_cabin_map));
#else
                clear_bg();      /* BG2 off; BG1 text stays */
#endif
            }

            sleep_timer++;
            if (sleep_timer >= 90) {
                sleep_substate = 1;
            }
            break;
        }

        case 1: /* Advance day, save */
        {
            save->day++;
            save->watered_today = 0;

            for (loc = 0; loc < NUM_LOCATIONS; loc++)
            {
                if (!is_loc_unlocked(loc) &&
                    save->day >= location_unlock_day[loc])
                {
                    unlock_location(loc);
                }
            }

            save_game(save_slot);

            if (music_playing)
            {
                spcStop();
                music_playing = 0;
            }

            sleep_substate = 2;
            text_invalidate();   /* goodnight -> morning screen */
            break;
        }

        case 2: /* Wait for A or START, return to title.
                   Bug 5 fix: v0.4 accepted ANY button (pads != 0), e.g. a
                   stray D-pad tap instantly skipped the morning screen. */
        {
            /* Retained mode: static morning screen; drawn once on entry
             * (the 1->2 substate change invalidates). */
            if (text_needs_draw())
            {
                text_gen_drawn = text_gen;
                /* The Goodnight banner stays up over the cabin; only
                 * the text layer is refreshed. */
                /* White ink only, no navy backing: swap in the
                 * transparent-backing font, then draw below the cabin
                 * art (solid ink from y=168) in the black letterbox,
                 * rows 22/24. The normal font is restored on wake. */
                dma7_vram(ui_font_clear_bin, VRAM_FONT_TILES,
                          sizeof(ui_font_clear_bin));
                text_overlay();
                consoleDrawText(6, 22, "Day %d", save->day);
                consoleDrawText(4, 24, "A or START: wake up");
            }

            if (pads & (KEY_A | KEY_START))
            {
                dma7_vram(ui_font_bin, VRAM_FONT_TILES,
                          sizeof(ui_font_bin));
                game_state = STATE_TITLE;
                title_enter();
            }
            break;
        }
    }
}

/*===============================================================================
 * Main game loop - non-blocking state machine
=================================================================================*/

int main(void)
{
    /* Console init: clears VRAM, inits OAM, hooks consoleVblank NMI and
     * enables it. The PPU is still force-blanked after reset. */
    consoleInit();

    /* Boot the SPC driver before the main loop. Important ordering:
     * spcBoot() clears NMITIMEN (disabling NMI), so it must run before
     * video_init()/setMode(), which re-enables NMI + auto-joypad.
     * Calling spcBoot() again later would hang WaitForVBlank(). */
    spcBoot();
    spcSetBank(&SOUNDBANK__);
    spcLoad(MOD_POCKET_BOTANICA_GARDEN);   /* "Garden Within" */

    /* Bind the console font/tilemap to our VRAM layout, then upload the
     * font. Screen is force-blanked, so the DMA is not dropped.
     * txt_vram_bg is deliberately pointed at a scratch tilemap: the NMI
     * handler must not touch the visible text map (see text_commit()). */
    consoleSetTextGfxPtr(VRAM_FONT_TILES);
    consoleSetTextMapPtr(VRAM_TEXT_SCRATCH);
    consoleSetTextOffset(0);
    consoleInitDefaultText(0);      /* also forces the screen blank */

    /* Text palette, binary font and panel tiles (v0.9 text readability).
     * The font DMA must follow consoleInitDefaultText()'s library-font DMA;
     * both the font and the box tiles are 4bpp (32 B/tile), matching the
     * stride the text layer fetches. The screen is still force-blanked here. */
    dmaCopyCGram((u8 *)text_pal_ext, 0, sizeof(text_pal_ext));
    dmaCopyVram((u8 *)ui_font_bin, VRAM_FONT_TILES, sizeof(ui_font_bin));
    dmaCopyVram((u8 *)ui_box_tiles, VRAM_BOX_TILES, sizeof(ui_box_tiles));
#ifdef HAVE_WOOD_TILES
    upload_wood_tiles();
#endif
    dmaCopyVram((u8 *)ui_font_wood_bin, VRAM_HEADER_FONT_TILES,
                sizeof(ui_font_wood_bin));

    /* Set BG mode and hardware pointers; this re-enables NMI (spcBoot
     * disabled it). The screen stays force-blanked. */
    video_init();

    /* One-time sprite upload (oamInitGfxSet waits for vblank internally) */
    plant_gfx_load();

    clear_oam();
    setScreenOn();                  /* first vblank with NMI, then display */

    /* Replace the library's consoleVblank NMI handler with a no-op: it
     * re-DMAs the text map into a scratch tilemap the game never reads,
     * burning ~16k cycles of the per-frame budget inside the ISR (see
     * vblank_idle()). NMI is already enabled by the mode setup above;
     * nmiSet() briefly clears NMITIMEN, which is safe here because the
     * main loop has not started yet. */
    nmiSet(vblank_idle);

    /* Start with title screen */
    title_enter();

    while (1)
    {
        WaitForVBlank();
        text_commit();              /* push last frame's map during vblank */
        spcProcess();

        /* Music management: hub plays the theme; forest plays the original
         * unused title track ("pollen resurrection", ISSUES #24) looped
         * until the player returns to the windowsill; sleep and transitions
         * are silent; the title manages its own music. The driver is booted
         * once in main(), so never call spcBoot() here - it disables NMI
         * and would freeze the main loop. */
        if (game_state == STATE_FOREST)
        {
            if (music_module != MOD_POLLEN_RESSURRECTION)
            {
                spcStop();
                music_playing = 0;
                spcLoad(MOD_POLLEN_RESSURRECTION);
                music_module = MOD_POLLEN_RESSURRECTION;
            }
            if (!music_playing)
            {
                spcSetMusicLoop(1);    /* loop until the player leaves */
                spcPlay(0);
                spcSetModuleVolume(100);
                music_playing = 1;
            }
        }
        else if (game_state == STATE_HUB)
        {
            if (music_module != MOD_POCKET_BOTANICA_GARDEN)
            {
                spcStop();
                music_playing = 0;
                spcLoad(MOD_POCKET_BOTANICA_GARDEN);
                music_module = MOD_POCKET_BOTANICA_GARDEN;
            }
            if (!music_playing)
            {
                spcSetMusicLoop(1);
                spcPlay(0);
                spcSetModuleVolume(100);
                music_playing = 1;
            }
        }
        else if (game_state == STATE_TRANSITION)
        {
            /* Clear Cut victory jingle: one-shot, non-looping, loaded
             * here (the proven load path, like hub/forest) rather than
             * in transition_update. The hub theme resumes on exit. */
            if (music_module != MOD_CLEARCUT_JINGLE)
            {
                spcStop();
                spcLoad(MOD_CLEARCUT_JINGLE);
                music_module = MOD_CLEARCUT_JINGLE;
                music_playing = 0;
            }
            if (!music_playing)
            {
                spcSetMusicLoop(0);
                spcPlay(0);
                spcSetModuleVolume(100);
                music_playing = 1;
            }
        }
        else if (game_state == STATE_SLEEP && music_playing)
        {
            spcStop();
            music_playing = 0;
        }

        /* Retained-mode: invalidate the text layer when the active screen
         * changed last frame so the new screen always draws. Must run before
         * the state switch (which renders). */
        text_screen_sync();

        switch (game_state)
        {
            case STATE_TITLE:
                title_update();
                break;

            case STATE_HUB:
                hub_update();
                break;

            case STATE_FOREST:
                forest_update();
                break;

            case STATE_SLEEP:
                sleep_update();
                break;

            case STATE_TRANSITION:
                transition_update();
                break;

            default:
                game_state = STATE_HUB;
                hub_dirty = 1;
                break;
        }

    }

    return 0;
}
