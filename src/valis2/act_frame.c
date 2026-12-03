/*
 * The act around its frame loop (act.h): what prepares a scene (its music,
 * scroll margins, map, blocks and objects, the screen faded in), what each
 * frame ends with (the scene's end tested, the developer keys, the wait for
 * the frame, the scroll registers, the points), the pause (ESC), the way to
 * and back from the equipment screen, the HELP key (15 and 31 kHz modes),
 * and the sequence when Yuko dies (a message, the scene of act_loading.c's
 * neighbour yuko_death.c, the screen faded out).
 *
 * The frame loop itself ($080ED2) runs for the whole scene, which no
 * comparison can follow (it is skipped, over its budget): it runs only in
 * place of the translated code (native/rewrite.h). It notes the phase of the
 * action (phase.h) as it starts and at each frame, the equipment screen
 * noting its own in between.
 */
#include "valis2/act.h"

#include "base/log.h"
#include "valis2/delays.h"
#include "valis2/gameplay.h"
#include "valis2/phase.h"

enum {
    V_MESSAGE = 0x099056,
    SHOW_MESSAGE = 0x085B92,
    V_MUSIC_KEPT = 0x097C72,
    V_EFFECT = 0x09BC2E,
    ADPCM_EFFECT = 0x08C100,
    V_FRAMES_COUNTED = 0x0981BA, /* word: counted by the frame interrupt */
    FRAME_COUNTER = 0x0827F8,
    V_FRAME_ENDS = 0x097D82, /* word: set: the frame loop ends (the scene does) */
    V_SCENE_DONE = 0x08198E, /* word: set: the scene's end was reached */
    SCENE_ENDS = 0x081990,   /* by scene: the scenery X Yuko must pass, a word unused */
    V_ACT_ENDED = 0x097DB2,
    V_SCRIPT_ENDS = 0x098ED8,
    V_SCENE_ENDS = 0x098EDA,
    V_SCENE_SHOWN = 0x097B1C, /* word: the scene whose scenery is in memory */
    V_HOLD_EQUIPMENT = 0x098F02,
    V_BOSS_SHOWN = 0x098030,
    V_SHOTS_TABLE = 0x098258,
    AUTO_SCENES = 0x097C78,  /* words by scene: set: it scrolls on its own */
    STAGE_MUSICS = 0x097CA2, /* words by scene */
    STAGE_MESSAGES = 0x097D88,
    STAGE_FLAGS = 0x097CD0,  /* 4 words by scene, or'ed into V_AT_LEFT... */
    PALETTE_KEPT = 0x09FB94, /* the graphic palette kept */
    GRAPHIC_PALETTE_COPY = 0x09BE72,
    GRAPHIC_PALETTE = 0xE82000,
    TEXT_PALETTE_13 = 0xE823A0,
    PALETTE_13 = 0x098200,
    BG_CONTROL = 0xEB0808,
    VC_R1 = 0xE82500,
    VC_R2 = 0xE82600,
    V_FADE_STEP = 0x08DFCE,
    CLEAR_PALETTE = 0x08DD80,
    V_HELP_MODE = 0x0981BC,
    V_KYSMP = 0x0981E4,
    V_KYSMP_2 = 0x0981E6,
    PCG_SAVE = 0x080CE8,
    YUKO_RESET = 0x0812C2,
    SCROLL_RESET = 0x087008,
    SCROLL_STAGE_SETUP = 0x087138,
    SCENERY_STAGE_START = 0x087158,
    SCENERY_REDRAW = 0x087290,
    SCENERY_STAGE_FLAG = 0x087A38,
    SCENERY_PALETTE = 0x087B3A,
    SCROLL_STOP = 0x081B2E,
    DEVELOPER_KEYS = 0x0818BC,
    YUKO_POINTS = 0x081570,
    SPRITES_CLEAR = 0x082DCA,
    PATTERNS_CLEAR = 0x082DEE,
    STATUS_SETUP = 0x088D7C,
    STATUS_ENEMY = 0x088DC8,
    PALETTES_FADE = 0x088D04,
    DEATH_SCENE = 0x0863D4,
    KYSMP_CREATE = 0x082AC6, /* DOS calls of C:\KYSMP.DAT */
    KYSMP_OPEN = 0x082AD8,
    KYSMP_CLOSE = 0x082AEE,
    KYSMP_WRITE = 0x082AF2,
    KYSMP_READ = 0x082ABE,
    KYSMP_NAME = 0x0981D4,   /* "C:\KYSMP.DAT" */
    KYSMP_HANDLE = 0x0981E0, /* word */
    KYSMP_KEYS = 0xE68000,   /* text VRAM: the keys recorded ($8000 bytes) */
    DOS_KYSMP_CREATE = 0x082AD0,
    DOS_KYSMP_OPEN = 0x082AE2,
    DOS_KYSMP_ALLCLOSE = 0x082AEE,
    DOS_KYSMP_WRITE = 0x082B04,
    DOS_KYSMP_READ = 0x082B20, /* in the code kept in the data at $082B0E */
    V_SCENERY_PICTURES = 0x09A858, /* 8 bytes by scene: 4 picture numbers, the far layer's speeds */
    V_FAR_SPEED_X = 0x09A918,
    V_FAR_SPEED_Y = 0x09A91A,
    V_BLOCKS_KEPT = 0x09A796,
    V_FILE_NUMBER = 0x090F24,
    V_FILE_EXTENSION = 0x091072,
    V_FILE_ADDRESS = 0x09106E,
    V_UNPACK_FROM = 0x09FB70,
    V_UNPACK_TO = 0x09FB6C,
    V_UNPACK_FLAG = 0x09FB74,
    LOAD_PICTURE_BY_NUMBER = 0x090F26
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return o_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    o_wr32(r, address, value);
}

static uint32_t low_word(uint32_t reg, uint32_t value)
{
    return (reg & 0xFFFF0000u) | (value & 0xFFFFu);
}

static uint32_t plus_signed(uint32_t address, uint32_t d0)
{
    return address + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
}

/* The word of a table by scene (from 1); D0 the offset, as the routines leave it. */
static uint16_t of_scene(v2r_ctx *r, uint32_t table)
{
    const uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u));

    v2r_set_d(r, 0, d0);
    return rd16(r, plus_signed(table, d0));
}

static void message(v2r_ctx *r, uint16_t number)
{
    wr16(r, V_MESSAGE, number);
    v2r_call(r, SHOW_MESSAGE);
}

static void bg_off(v2r_ctx *r)
{
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
}

static void bg_on(v2r_ctx *r)
{
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) | 0x200u));
}

/* A delay of so many turns of a nop loop of $5001 turns (D0, D1 left at -1). */
static void delay(v2r_ctx *r, uint16_t turns)
{
    v2r_delay(r, T_MOVE_W_IMM + delay_nop_loops(turns - 1u, 0x5000) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
}

/* After Yuko's death: $81 turns (about 3.7 seconds). */
static void long_delay(v2r_ctx *r)
{
    delay(r, 0x81);
}

/* Around the pause: $11 turns. */
static void pause_delay(v2r_ctx *r)
{
    delay(r, 0x11);
}

/* ---------------------------------------------------------------------------------------------
 * Fades
 */

/* Steps of the palette fade (count of them). */
static void fade(v2r_ctx *r, int16_t count)
{
    wr16(r, V_FADE_STEP, 1);
    for (int16_t n = (int16_t)(count - 1); n >= 0; --n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

        v2r_set_d(r, 0, d0);
        v2r_call(r, GJIWA_STEP);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
}

static void fade_16(v2r_ctx *r)
{
    fade(r, 16);
}

static void fade_5(v2r_ctx *r)
{
    fade(r, 5);
}

static void palette_cleared_faded(v2r_ctx *r)
{
    v2r_call(r, CLEAR_PALETTE);
    fade_16(r);
}

static void palette_cleared_faded_5(v2r_ctx *r)
{
    v2r_call(r, CLEAR_PALETTE);
    fade_5(r);
}

/* Faded, BG off, faded again. */
static void palette_cleared_bg_off(v2r_ctx *r)
{
    v2r_call(r, CLEAR_PALETTE);
    fade_16(r);
    v2r_call(r, SUPER_ENTER);
    bg_off(r);
    v2r_call(r, SUPER_LEAVE);
    fade_16(r);
}

/* Faded, then BG on. */
static void faded_bg_on(v2r_ctx *r)
{
    fade_16(r);
    v2r_call(r, SUPER_ENTER);
    bg_on(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The graphic layers 0 and 1 shown, faded, the message taken away. */
static void layers_shown(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, VC_R2, (uint16_t)(o_rd16(r, VC_R2) | 3u));
    v2r_call(r, SUPER_LEAVE);
    fade_16(r);
    message(r, 0);
}

/* Faded, BG on, faded again. */
static void faded_bg_on_faded(v2r_ctx *r)
{
    fade_16(r);
    v2r_call(r, SUPER_ENTER);
    bg_on(r);
    v2r_call(r, SUPER_LEAVE);
    fade_16(r);
}

/* ---------------------------------------------------------------------------------------------
 * Palettes kept
 */

/* The graphic palette kept (after the blank). */
static void palette_keep(v2r_ctx *r)
{
    v2r_call(r, WAIT_BLANK);
    for (unsigned i = 0; i < 0x100; ++i) {
        wr16(r, PALETTE_KEPT + 2u * i, o_rd16(r, GRAPHIC_PALETTE + 2u * i));
    }
    v2r_set_a(r, 0, GRAPHIC_PALETTE + 0x200u);
    v2r_set_a(r, 1, PALETTE_KEPT + 0x200u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The palette kept made the one to show. */
static void palette_kept_shown(v2r_ctx *r)
{
    for (unsigned i = 0; i < 0x100; ++i) {
        wr16(r, GRAPHIC_PALETTE_COPY + 2u * i, rd16(r, PALETTE_KEPT + 2u * i));
    }
    v2r_set_a(r, 0, PALETTE_KEPT + 0x200u);
    v2r_set_a(r, 1, GRAPHIC_PALETTE_COPY + 0x200u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* Text palette block 13 (the objects hit flash). */
static void palette_13(v2r_ctx *r)
{
    for (unsigned i = 0; i < 16; ++i) {
        o_wr16(r, TEXT_PALETTE_13 + 2u * i, rd16(r, PALETTE_13 + 2u * i));
    }
    v2r_set_a(r, 0, PALETTE_13 + 0x20u);
    v2r_set_a(r, 1, TEXT_PALETTE_13 + 0x20u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* ---------------------------------------------------------------------------------------------
 * Objects run with the banks of scripts set so
 */

static void objects_with(v2r_ctx *r, uint16_t main, uint16_t high, uint16_t text, uint16_t low,
                         uint16_t reset)
{
    wr16(r, V_BANK_MAIN, main);
    wr16(r, V_BANK_HIGH, high);
    wr16(r, V_BANK_TEXT, text);
    wr16(r, V_BANK_LOW, low);
    wr16(r, V_STEPS_RESET, reset);
    objects_run(r);
}

/* The frame's objects (all banks), the blast of a magic over. */
static void objects_frame(v2r_ctx *r)
{
    objects_with(r, 0xFF, 0xFF, 0xFF, 0, 0);
    wr16(r, V_MAGIC_BLAST, 0);
}

/* The objects of the low bank alone, restarted (Yuko dead). */
static void objects_frozen(v2r_ctx *r)
{
    wr16(r, V_BANK_HIGH, 0);
    wr16(r, V_BANK_MAIN, 0);
    wr16(r, V_BANK_TEXT, 0);
    wr16(r, V_BANK_LOW, 0xFF);
    wr16(r, V_STEPS_RESET, 0xFF);
    objects_run(r);
}

/* Sprites 23-128 hidden (the last beyond the sprites: the game's own slip). */
static void sprites_hidden(v2r_ctx *r)
{
    uint32_t at = SPRITES + 0x17u * SPRITE_SIZE;

    for (unsigned i = 0; i <= 0x80u - 0x17u; ++i) {
        o_wr16(r, at + 6u, 0);
        at += SPRITE_SIZE;
    }
    v2r_set_d16(r, 0, 0x17u << 3);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, at);
}

static void sprites_and_objects_hidden(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    sprites_hidden(r);
    objects_frozen(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The objects of the high bank alone (the equipment screen opening). */
static void objects_equipment(v2r_ctx *r)
{
    wr16(r, V_BANK_MAIN, 0);
    wr16(r, V_BANK_HIGH, 0xFF);
    wr16(r, V_BANK_TEXT, 0);
    wr16(r, V_BANK_LOW, 0);
    wr16(r, V_STEPS_RESET, 0);
    wr16(r, V_HOLD_EQUIPMENT, 0xFF);
    objects_run(r);
    wr16(r, V_HOLD_EQUIPMENT, 0);
}

/* ---------------------------------------------------------------------------------------------
 * The frame
 */

/* The frame interrupt counts the frames from now on. */
static void frame_counter(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x6C); /* _VDISPST */
    v2r_set_a(r, 1, FRAME_COUNTER);
    v2r_set_d(r, 1, 1);
    v2r_iocs(r, 0x6C);
}

/* The frame interrupt. */
static void frame_counted(v2r_ctx *r)
{
    wr16(r, V_FRAMES_COUNTED, (uint16_t)(rd16(r, V_FRAMES_COUNTED) + 1u));
}

/* The frame waited for, unless one went by since the last wait; the blank then. */
static void frame_wait(v2r_ctx *r)
{
    const uint16_t counted = rd16(r, V_FRAMES_COUNTED);

    if (counted < 1) {
        v2r_call(r, WAIT_DISPLAY);
        v2r_call(r, WAIT_BLANK);
    } else {
        V2_LOGD("act", "the frame ran late: %u frame(s) went by", (unsigned)counted);
    }
    v2r_call(r, WAIT_BLANK);
    wr16(r, V_FRAMES_COUNTED, 0);
}

/* Whether Yuko passed the scene's end (or a script ended it). */
static void scene_end_test(v2r_ctx *r)
{
    const uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 2));
    const uint32_t entry = plus_signed(SCENE_ENDS, d0);
    const uint16_t end = rd16(r, entry);
    const uint16_t at = (uint16_t)(rd16(r, V_SCENERY_X) + rd16(r, V_YUKO_X));

    wr16(r, V_SCENE_DONE, 0);
    v2r_set_a(r, 0, entry + 4u);
    v2r_set_d16(r, 0, end);
    v2r_set_d16(r, 1, rd16(r, entry + 2u));
    v2r_set_d16(r, 2, at);
    if (end < at) {
        wr16(r, V_SCENE_DONE, 0xFF);
    }
    if (rd16(r, V_SCRIPT_ENDS) != 0 || rd16(r, V_SCENE_ENDS) != 0) {
        wr16(r, V_SCENE_DONE, 0xFF);
    }
}

/*
 * The end of a frame: the scroll stopped where it must, the scene's end
 * tested, the developer keys, the wait for the frame, the scroll registers
 * and the points; V_FRAME_ENDS set when the scene ends, the act ended or
 * Yuko died.
 */
static void frame_end(v2r_ctx *r)
{
    wr16(r, V_FRAME_ENDS, 0);
    v2r_call(r, SCROLL_STOP);
    scene_end_test(r);
    if (rd16(r, V_SCENE_DONE) == 0) {
        v2r_call(r, DEVELOPER_KEYS);
        if (rd16(r, V_ACT_ENDED) == 0) {
            frame_wait(r);
            scroll_registers(r);
            if (rd16(r, V_DEAD) == 0) {
                v2r_call(r, YUKO_POINTS);
                return;
            }
        }
    }
    wr16(r, V_FRAME_ENDS, 0xFF);
}

/* The scene's flags or'ed into the scroll's edges. */
static void stage_flags(v2r_ctx *r)
{
    const uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 3));
    const uint32_t entry = plus_signed(STAGE_FLAGS, d0);
    static const uint32_t edges[4] = {V_AT_LEFT, V_AT_TOP, V_AT_RIGHT, V_AT_BOTTOM};

    v2r_set_d(r, 0, d0);
    v2r_set_a(r, 0, STAGE_FLAGS);
    for (unsigned i = 0; i < 4; ++i) {
        const uint16_t value = (uint16_t)(rd16(r, edges[i]) | rd16(r, entry + 2u * i));

        v2r_set_d16(r, 1 + i, value);
        wr16(r, edges[i], value);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The pause
 */

static void pause_message(v2r_ctx *r)
{
    message(r, 0x15);
}

static void pause_message_off(v2r_ctx *r)
{
    message(r, 0);
}

/* ESC held: D0's low byte $FF, else 0. */
static void escape_held(v2r_ctx *r)
{
    v2r_set_d16(r, 1, 0);
    v2r_iocs(r, 0x04); /* _BITSNS, group 0 */
    v2r_set_d8(r, 0, (v2r_d(r, 0) & 2u) != 0 ? 0xFF : 0);
}

/* The pause: its message until ESC again. */
static void game_pause(v2r_ctx *r)
{
    pause_message(r);
    pause_delay(r);
    do {
        escape_held(r);
    } while ((uint8_t)v2r_d(r, 0) == 0);
    pause_delay(r);
    pause_message_off(r);
}

/* ---------------------------------------------------------------------------------------------
 * The equipment screen, from the act and back
 */

static void music_keep(v2r_ctx *r)
{
    wr16(r, V_MUSIC_KEPT, rd16(r, V_MUSIC));
}

static void music_back(v2r_ctx *r)
{
    wr16(r, V_MUSIC, rd16(r, V_MUSIC_KEPT));
    v2r_call(r, MUSIC_START);
}

/* To the screen: the objects' last frame, the palette and the music kept, user mode, no frame
 * interrupt. */
static void equipment_from_act(v2r_ctx *r)
{
    objects_equipment(r);
    palette_keep(r);
    music_keep(r);
    v2r_call(r, SUPER_LEAVE);
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x6C); /* _VDISPST */
}

static void enemy_gauge_back(v2r_ctx *r)
{
    if (rd16(r, V_BOSS_SHOWN) != 0) {
        v2r_call(r, STATUS_ENEMY);
    }
}

/* The layers' priorities: the graphic pages' kept, the text and sprites as the act has them. */
static void layer_priority(v2r_ctx *r)
{
    const uint16_t value = (uint16_t)((o_rd16(r, VC_R1) & 0xFFu) | 0x1200u);

    v2r_set_d16(r, 0, value);
    o_wr16(r, VC_R1, value);
}

/*
 * Back to the act: the status bar, the weapon, the palette, the scenery (made
 * ready in a loading scope, native/rewrite.h), the music.
 */
static void equipment_to_act(v2r_ctx *r)
{
    v2r_loading_begin(r);
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, STATUS_SETUP);
    layer_priority(r);
    v2r_call(r, 0x085C20); /* the weapon shown */
    v2r_call(r, 0x088D90); /* the status bar */
    enemy_gauge_back(r);
    palette_kept_shown(r);
    v2r_call(r, SUPER_LEAVE);
    v2r_call(r, SCENERY_REDRAW);
    v2r_loading_end(r);
    faded_bg_on_faded(r);
    frame_counter(r);
    music_back(r);
    v2r_call(r, SUPER_ENTER);
}

/* ---------------------------------------------------------------------------------------------
 * The scene prepared
 */

/* Whether the scene scrolls on its own. */
static void auto_scroll_setup(v2r_ctx *r)
{
    wr16(r, V_AUTO_SCROLL, 0);
    wr16(r, V_AUTO_ENDED, 0);
    v2r_set_d16(r, 0, (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u));
    v2r_set_a(r, 0, plus_signed(AUTO_SCENES, v2r_d(r, 0)));
    if (rd16(r, v2r_a(r, 0)) != 0) {
        wr16(r, V_AUTO_SCROLL, 0xFF);
        wr16(r, V_AUTO_ENDED, 0);
    }
}

/* Where Yuko pushes the screen: wide margins, or narrow ones in a scene that scrolls on its own. */
static void scroll_margins(v2r_ctx *r)
{
    if (rd16(r, V_AUTO_SCROLL) == 0) {
        wr16(r, V_SCROLL_LEFT, 0x40);
        wr16(r, V_SCROLL_RIGHT, 0x80);
        wr16(r, V_SCROLL_TOP, 0x40);
        wr16(r, V_SCROLL_TOP, 0x20);
        wr16(r, V_SCROLL_BOTTOM, 0x70);
    } else {
        wr16(r, V_SCROLL_LEFT, 0);
        wr16(r, V_SCROLL_RIGHT, 0xC8);
        wr16(r, V_SCROLL_TOP, 0x40);
        wr16(r, V_SCROLL_BOTTOM, 0x80);
    }
}

/* The scene's music. */
static void stage_music(v2r_ctx *r)
{
    wr16(r, V_MUSIC, of_scene(r, STAGE_MUSICS));
    v2r_set_a(r, 0, STAGE_MUSICS);
    v2r_call(r, MUSIC_START);
}

/* The scene's music, unless music 3 plays. */
static void stage_music_unless_3(v2r_ctx *r)
{
    if (rd16(r, V_MUSIC) == 3) {
        return;
    }
    stage_music(r);
}

/* The scene's message. */
static void stage_message(v2r_ctx *r)
{
    wr16(r, V_MESSAGE, of_scene(r, STAGE_MESSAGES));
    v2r_set_a(r, 0, STAGE_MESSAGES);
    v2r_call(r, SHOW_MESSAGE);
}

/* The table of Yuko's shots cleared. */
static void shots_clear(v2r_ctx *r)
{
    for (unsigned i = 0; i < 200; ++i) {
        wr32(r, V_SHOTS_TABLE + 8u * i, 0);
        wr32(r, V_SHOTS_TABLE + 8u * i + 4u, 0);
    }
    v2r_set_a(r, 0, V_SHOTS_TABLE + 200u * 8u);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d(r, 1, 0);
}

/* The sprites (and the patterns, for a new scene) cleared, BG off. */
static void sprites_reset(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, BG_CONTROL, 0);
    v2r_call(r, SPRITES_CLEAR);
    v2r_set_d16(r, 0, rd16(r, V_SCENE_SHOWN));
    if ((uint16_t)v2r_d(r, 0) != rd16(r, V_STAGE)) {
        v2r_call(r, PATTERNS_CLEAR);
        v2r_call(r, 0x085C0C); /* text palette block 15 white */
    }
    v2r_call(r, SUPER_LEAVE);
}

/* BG on (and BG1 too in a scene that shows its map there). */
static void bg_of_scene(v2r_ctx *r)
{
    o_wr16(r, BG_CONTROL, rd16(r, V_BG_BLOCKS) != 0 ? 0x218 : 0x200);
}

/* The scenery's pictures of the scene (up to 4), and the far layer's speeds. */
static void scenery_pictures(v2r_ctx *r)
{
    uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 3));
    uint32_t at = plus_signed(V_SCENERY_PICTURES, d0);

    v2r_set_d(r, 0, d0);
    v2r_set_d16(r, 1, 0);
    for (int16_t n = 3; n >= 0; --n) {
        const uint8_t picture = o_rd8(r, at++);

        v2r_set_a(r, 0, at);
        v2r_set_d(r, 2, low_word(v2r_d(r, 2), (uint16_t)n));
        v2r_set_d16(r, 1, picture);
        if (picture != 0) {
            const uint32_t d2 = v2r_d(r, 2);

            d0 = (uint32_t)rd16(r, V_STAGE) * 10u;
            d0 = low_word(d0, (uint16_t)d0 + 0x258u + picture);
            v2r_set_d(r, 0, d0);
            wr16(r, V_FILE_NUMBER, (uint16_t)d0);
            v2r_call(r, LOAD_PICTURE_BY_NUMBER);
            v2r_set_d(r, 2, d2);
        }
        v2r_set_a(r, 0, at);
        v2r_set_d(r, 2, low_word(v2r_d(r, 2), (uint16_t)(n - 1)));
    }
    wr16(r, V_FAR_SPEED_X, o_rd8(r, at));
    wr16(r, V_FAR_SPEED_Y, o_rd8(r, at + 1u));
    v2r_set_a(r, 0, at + 2u);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_FAR_SPEED_X) << 8));
    v2r_set_d16(r, 1, (uint16_t)(rd16(r, V_FAR_SPEED_Y) << 8));
    wr16(r, V_FAR_SPEED_X, (uint16_t)v2r_d(r, 0));
    wr16(r, V_FAR_SPEED_Y, (uint16_t)v2r_d(r, 1));
    v2r_call(r, SCENERY_PALETTE);
}

static void scenery_pictures_call(v2r_ctx *r)
{
    scenery_pictures(r);
}

/* A packed file read to READ_AREA, unpacked to DOTS (the flag set). */
static void file_unpacked(v2r_ctx *r, uint16_t number, uint32_t extension)
{
    wr16(r, V_FILE_NUMBER, number);
    wr32(r, V_FILE_EXTENSION, extension);
    wr32(r, V_FILE_ADDRESS, 0x0F3A6E);
    load_file(r);
    wr32(r, V_UNPACK_FROM, 0x0F3A6E);
    wr32(r, V_UNPACK_TO, 0x0D5A6E);
    wr16(r, V_UNPACK_FLAG, 0xFF);
}

/* The scene's map of blocks (AMP $C8 + scene) into text VRAM, its size noted. */
static void map_blocks(v2r_ctx *r)
{
    uint16_t width;
    uint16_t height;

    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_STAGE) + 0xC8u));
    file_unpacked(r, (uint16_t)v2r_d(r, 0), 0x414D5020);
    unpack_picture(r);
    for (unsigned i = 0; i < 0x1388; ++i) {
        wr32(r, MAP + 4u * i, rd32(r, 0x0D5A6E + 4u * i));
    }
    v2r_set_a(r, 1, MAP + 4u * 0x1388);
    width = rd16(r, MAP);
    height = rd16(r, MAP + 2u);
    v2r_set_a(r, 0, MAP + 4u);
    wr16(r, V_MAP_WIDTH, width);
    wr16(r, V_MAP_HEIGHT, height);
    v2r_set_d(r, 0, (uint16_t)(width << 4));
    v2r_set_d16(r, 1, (uint16_t)(height << 4));
    wr16(r, V_MAP_RIGHT, (uint16_t)(width << 4));
    wr16(r, V_MAP_BOTTOM, (uint16_t)(height << 4));
}

/* The blocks' solidity (ATD $C8 + scene). */
static void block_solidity(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_STAGE) + 0xC8u));
    wr16(r, V_FILE_NUMBER, (uint16_t)v2r_d(r, 0));
    wr32(r, V_FILE_EXTENSION, 0x41544420);
    wr32(r, V_FILE_ADDRESS, BLOCK_SOLIDITY);
    v2r_call(r, SUPER_ENTER);
    load_file(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The blocks' pictures (A68 $E6 + scene) into text VRAM, unless kept from before. */
static void block_pictures(v2r_ctx *r)
{
    v2r_call(r, SCENERY_STAGE_FLAG);
    if (rd16(r, V_BLOCKS_KEPT) != 0) {
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_STAGE) + 0xE6u));
    file_unpacked(r, (uint16_t)v2r_d(r, 0), 0x41363820);
    v2r_call(r, SUPER_ENTER);
    unpack_picture(r);
    for (unsigned i = 0; i < 0x4000; ++i) {
        wr32(r, 0xE27FFC + 4u * i, rd32(r, 0x0D5A6E + 4u * i));
    }
    v2r_set_a(r, 0, 0x0D5A6E + 0x10000u);
    v2r_set_a(r, 1, 0xE27FFC + 0x10000u);
    v2r_set_d(r, 0, 0);
    v2r_call(r, SUPER_LEAVE);
}

/* The scene's map, solidity and block pictures. */
static void scene_files(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    map_blocks(r);
    v2r_call(r, SUPER_LEAVE);
    block_solidity(r);
    block_pictures(r);
}

/* The scenery's palette back (same scene), or its pictures read; the scroll set up. */
static void scenery_setup(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_SCENE_SHOWN));
    if ((uint16_t)v2r_d(r, 0) != rd16(r, V_STAGE)) {
        scenery_pictures_call(r);
    } else {
        palette_kept_shown(r);
    }
    v2r_call(r, SCROLL_STAGE_SETUP);
}

/* The scene's files (when new), its objects' map, patterns, palettes, BG blocks; the scenery
 * started. */
static void scene_setup(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_SCENE_SHOWN));
    if ((uint16_t)v2r_d(r, 0) != rd16(r, V_STAGE)) {
        scene_files(r);
    }
    v2r_call(r, 0x085F00); /* the objects' map */
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, 0x085FA6); /* the objects' patterns */
    palette_13(r);
    v2r_call(r, SUPER_LEAVE);
    v2r_call(r, 0x086282); /* the BG blocks */
    v2r_call(r, SCENERY_STAGE_START);
    v2r_call(r, SUPER_ENTER);
    bg_of_scene(r);
    v2r_call(r, SUPER_LEAVE);
}

/* A scene begins (unless skipped): Yuko, the sprites, the scroll, the scenery, the screen faded in.
 */
static void act_setup(v2r_ctx *r)
{
    if (rd16(r, 0x097B18) != 0) { /* game skip */
        return;
    }
    v2r_call(r, YUKO_RESET);
    sprites_reset(r);
    v2r_call(r, SCROLL_RESET);
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, VC_R2, (uint16_t)(o_rd16(r, VC_R2) & 0xFFFCu));
    v2r_call(r, SUPER_LEAVE);
    scenery_setup(r);
    faded_bg_on(r);
    scene_setup(r);
    layers_shown(r);
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, 0x085C20); /* the weapon shown */
    shots_clear(r);
    v2r_call(r, SUPER_LEAVE);
}

/* ---------------------------------------------------------------------------------------------
 * The HELP key: 15 and 31 kHz
 */

/* `dbra d0,*` from $FF. */
static void short_wait(v2r_ctx *r)
{
    v2r_delay(r, T_MOVE_W_IMM + delay_dbra(0xFF) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The CRTC and the sprites' timing of a mode, after the blank. */
static void crtc_mode(v2r_ctx *r, const uint16_t crtc[9], uint16_t r20, uint16_t vdisp,
                      uint16_t resolution, uint16_t hdisp, uint16_t htotal, bool wait)
{
    v2r_call(r, WAIT_BLANK);
    for (unsigned i = 0; i < 9; ++i) {
        o_wr16(r, 0xE80000u + 2u * i, crtc[i]);
    }
    v2r_set_a(r, 0, 0xE80012);
    o_wr16(r, 0xE80028, r20);
    o_wr16(r, 0xEB080E, vdisp);
    o_wr16(r, 0xEB0810, resolution);
    o_wr16(r, 0xEB080C, hdisp);
    if (wait) {
        short_wait(r);
    }
    o_wr16(r, 0xEB080A, htotal);
}

static void mode_15khz(v2r_ctx *r)
{
    static const uint16_t crtc[9] = {0x25, 1, 0, 0x20, 0x103, 2, 0x10, 0x100, 0x24};

    crtc_mode(r, crtc, 0x100, 0x10, 0, 4, 0x25, true);
}

static void mode_31khz(v2r_ctx *r)
{
    static const uint16_t crtc[9] = {0x2D, 4, 6, 0x26, 0x237, 5, 0x28, 0x228, 0x1B};

    crtc_mode(r, crtc, 0x110, 0x28, 0x10, 0xA, 0xFF, false);
}

/* 4 nop loops of $F001 turns. */
static void help_wait(v2r_ctx *r)
{
    v2r_delay(r, T_MOVE_W_IMM + delay_nop_loops(3, 0xF000) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
}

/* HELP: the other of the two modes (BG off meanwhile), then a wait. */
static void help_key(v2r_ctx *r)
{
    bg_off(r);
    if (rd16(r, V_HELP_MODE) != 0) {
        mode_31khz(r);
        wr16(r, V_HELP_MODE, 0);
    } else {
        mode_15khz(r);
        wr16(r, V_HELP_MODE, 0xFF);
    }
    bg_on(r);
    help_wait(r);
}

/* ---------------------------------------------------------------------------------------------
 * Yuko dies
 */

/* The condition codes of TST of a value of so many bits (X kept). */
static void test_flags(v2r_ctx *r, uint32_t value, unsigned bits)
{
    const uint32_t sign = 1u << (bits - 1u);
    const uint32_t mask = sign | (sign - 1u);
    unsigned ccr = v2r_sr(r) & V2R_X;

    if ((value & mask) == 0) {
        ccr |= V2R_Z;
    }
    if (value & sign) {
        ccr |= V2R_N;
    }
    v2r_set_flags(r, ccr);
}

/* $082AC6: C:\KYSMP.DAT created (_CREATE, archive attribute); D0 tested. */
static void kysmp_create(v2r_ctx *r)
{
    v2r_push16(r, 0x20);
    v2r_push32(r, KYSMP_NAME);
    v2r_dos(r, DOS_KYSMP_CREATE);
    v2r_drop(r, 6);
    test_flags(r, v2r_d(r, 0), 16);
}

/* $082AD8: C:\KYSMP.DAT opened for reading and writing (_OPEN); its handle kept. */
static void kysmp_open(v2r_ctx *r)
{
    v2r_push16(r, 2);
    v2r_push32(r, KYSMP_NAME);
    v2r_dos(r, DOS_KYSMP_OPEN);
    v2r_drop(r, 6);
    wr16(r, KYSMP_HANDLE, (uint16_t)v2r_d(r, 0));
    test_flags(r, v2r_d(r, 0), 16);
}

/* $082AEE: every file closed (_ALLCLOSE). */
static void kysmp_close(v2r_ctx *r)
{
    v2r_dos(r, DOS_KYSMP_ALLCLOSE);
}

/* The keys recorded written to the file, or read from it ($8000 bytes); D0 tested. */
static void kysmp_transfer(v2r_ctx *r, uint32_t call)
{
    v2r_push32(r, 0x8000);
    v2r_push32(r, KYSMP_KEYS);
    v2r_push16(r, rd16(r, KYSMP_HANDLE));
    v2r_dos(r, call);
    v2r_drop(r, 10);
    test_flags(r, v2r_d(r, 0), 32);
}

/* $082AF2: the keys recorded written (_WRITE). */
static void kysmp_keys_write(v2r_ctx *r)
{
    kysmp_transfer(r, DOS_KYSMP_WRITE);
}

/* $082ABE: the keys recorded read back from C:\KYSMP.DAT (the read is code kept in the data). */
static void kysmp_read(v2r_ctx *r)
{
    v2r_call(r, KYSMP_OPEN);
    kysmp_transfer(r, DOS_KYSMP_READ);
    v2r_call(r, KYSMP_CLOSE);
}

/* The keys recorded written to C:\KYSMP.DAT (a developer's function). */
static void kysmp_write(v2r_ctx *r)
{
    v2r_call(r, KYSMP_CREATE);
    v2r_call(r, KYSMP_OPEN);
    v2r_call(r, KYSMP_WRITE);
    v2r_call(r, KYSMP_CLOSE);
}

static void kysmp(v2r_ctx *r)
{
    v2r_call(r, WAIT_DISPLAY);
    o_wr16(r, 0xE82200, 0xFFFF);
    wr16(r, V_KYSMP, 0);
    wr16(r, V_KYSMP_2, 0);
    v2r_call(r, WAIT_BLANK);
    o_wr16(r, 0xE82200, 0);
    kysmp_write(r);
}

/*
 * Yuko died: the screen kept, its message, the objects stopped, the scene of
 * her death, a wait, the screen faded out.
 */
static void death_sequence(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    palette_keep(r);
    v2r_call(r, PCG_SAVE);
    v2r_call(r, SUPER_LEAVE);
    if (rd16(r, V_KYSMP) != 0) {
        v2r_call(r, SUPER_ENTER);
        kysmp(r);
        v2r_call(r, SUPER_LEAVE);
        wr16(r, V_KYSMP, 0);
        wr16(r, V_KYSMP_2, 0);
    }
    wr16(r, V_EFFECT, 0);
    v2r_call(r, ADPCM_EFFECT);
    wr16(r, V_MUSIC, 0x1F);
    v2r_call(r, MUSIC_START);
    message(r, 0x14);
    palette_cleared_faded(r);
    sprites_and_objects_hidden(r);
    v2r_call(r, DEATH_SCENE);
    long_delay(r);
    message(r, 0);
    v2r_call(r, SUPER_ENTER);
    bg_off(r);
    v2r_call(r, SUPER_LEAVE);
    palette_cleared_faded_5(r);
    v2r_call(r, PALETTES_FADE);
    wr16(r, V_SCENE_SHOWN, rd16(r, V_STAGE));
}

/* ---------------------------------------------------------------------------------------------
 * The frame loop
 */

/* The routines of the frame loop rewritten in the other files of the act. */
enum {
    V_ACTS_SKIPPED = 0x097B18, /* word: GAME-SKIP of the developer menu (game.h's V_GAME_SKIP) */
    MOVES_GRAVITY = 0x098144,  /* by direction: the action and the facing, with gravity */
    MOVES_FLOATING = 0x098180, /* the same without */
    YUKO_START_POSITION = 0x085B16,
    OBJECTS_CLEAR = 0x082D24,
    OBJECT_NUMBERS_CLEAR = 0x083718,
    EVENT_REMOVE = 0x082BF6,
    EVENT_SPAWN = 0x082BCE,
    YUKO_AIR_DIRECTION = 0x0805AE,
    YUKO_STROKE = 0x082276,
    YUKO_LANDING = 0x08251A,
    YUKO_FIRE = 0x0823E4,
    YUKO_MAGIC = 0x0822B2,
    OBJECTS_RUN = 0x082E2A,
    SCROLL_FRAME = 0x0819E8,
    CONTROLS_READ = 0x091C22,
    EQUIPMENT_SCREEN = 0x087B7C,
    YUKO_TIMERS = 0x081298,
    YUKO_COUNTER_SPENT = 0x08125E,
    YUKO_COMMAND = 0x08158A,
    MAP_OBJECTS = 0x081B56,
    ACT_CONTROLS = 0x0811EC,
    YUKO_PUSHED = 0x0813F8,
    KEYS_HELP = 0x10,  /* _BITSNS group $A */
    KEYS_ESCAPE = 0x02 /* group 0 */
};

/*
 * Yuko's action of a starting frame, from the direction D0 (the keypad's
 * digit minus '1'): knocked back, the recoil's action; else the table's
 * action and facing for the direction (A0, the table), a stroke of it. Then,
 * when the event object runs, its landing may choose another; an action
 * that holds (set by the action's script) is not interrupted. A new action
 * replaces the event object (Yuko's) and may fire.
 */
static void starting_action(v2r_ctx *r)
{
    uint16_t d0;

    v2r_call(r, YUKO_AIR_DIRECTION);
    d0 = (uint16_t)v2r_d(r, 0);
    wr16(r, V_LAST_DIRECTION, d0);
    if (rd16(r, V_KNOCKED) != 0) {
        const uint16_t left = (uint16_t)(rd16(r, V_KNOCKED_FRAMES) - 1u);
        uint16_t facing;

        wr16(r, V_KNOCKED_FRAMES, left);
        if ((int16_t)left <= 0) {
            wr16(r, V_KNOCKED, 0);
            wr16(r, V_KNOCKED_FRAMES, 0);
        }
        facing = (uint16_t)(rd16(r, V_YUKO_FACING) - 1u);
        v2r_set_d16(r, 1, facing);
        v2r_set_d16(r, 0, facing == 0 ? 0x13 : 0x16);
    } else {
        /* adda.w: the offset sign-extended */
        const uint32_t entry = plus_signed(v2r_a(r, 0), (uint16_t)(d0 << 2));
        uint16_t facing;

        d0 = rd16(r, entry);
        if (rd16(r, entry + 2u) != 0) {
            wr16(r, V_YUKO_FACING, rd16(r, entry + 2u));
        }
        v2r_set_a(r, 0, entry + 2u);
        facing = (uint16_t)(rd16(r, V_YUKO_FACING) - 1u);
        v2r_set_d16(r, 1, facing);
        v2r_set_d16(r, 0, (uint16_t)(d0 + facing));
        v2r_call(r, YUKO_STROKE);
    }
    d0 = (uint16_t)v2r_d(r, 0);
    if (rd16(r, V_EVENT_RUNS) != 0) {
        uint16_t action;
        bool holdable;

        wr16(r, V_LANDED, 0);
        v2r_call(r, YUKO_LANDING);
        d0 = (uint16_t)v2r_d(r, 0);
        action = rd16(r, V_YUKO_ACTION);
        if (d0 == action) {
            return;
        }
        holdable = (action >= 5 && action <= 8) ||
                   (rd16(r, V_GRAVITY) == 0 && (action == 0x1D || action == 0x1E)) ||
                   (d0 >= 1 && d0 <= 4) || d0 == 0xD || d0 == 0xE;
        if (holdable && o_rd8(r, V_ACTION_HOLDS) != 0) {
            return;
        }
        v2r_call(r, EVENT_REMOVE);
        d0 = (uint16_t)v2r_d(r, 0);
    }
    wr16(r, V_YUKO_ACTION, d0);
    v2r_call(r, YUKO_FIRE);
    v2r_call(r, EVENT_SPAWN);
}

/* What every frame of the act ends with: magic, the frame waited for, the objects, the scroll. */
static void frame_objects(v2r_ctx *r)
{
    v2r_call(r, YUKO_MAGIC);
    frame_wait(r);
    wr16(r, V_BANK_MAIN, 0);
    wr16(r, V_BANK_HIGH, 0);
    wr16(r, V_BANK_TEXT, 0);
    wr16(r, V_BANK_LOW, 0xFF);
    wr16(r, V_STEPS_RESET, 0);
    wr16(r, V_SPRITES_SHOWN, 0);
    v2r_call(r, OBJECTS_RUN);
    scene_end_test(r);
    v2r_call(r, SCROLL_FRAME);
}

/*
 * One of the three frames the act starts with: Yuko's action chosen from the
 * direction held (its table by gravity), unless she is in the air, falling,
 * the direction still that of the frame before and upwards (keypad 7, 8 or
 * 9); then the end of a frame.
 */
static void starting_frame(v2r_ctx *r)
{
    uint16_t direction;

    wr16(r, V_PUSH_X, 0);
    wr16(r, V_PUSH_Y, 0);
    v2r_set_a(r, 0, rd16(r, V_GRAVITY) != 0 ? MOVES_GRAVITY : MOVES_FLOATING);
    direction = (uint16_t)(rd16(r, V_DIRECTION_KEY) - 0x31u);
    if ((int16_t)direction < 0 || direction >= 10) {
        direction = 4; /* none held: '5' */
    }
    v2r_set_d16(r, 0, direction);
    if (!(rd16(r, V_EVENT_RUNS) != 0 && rd16(r, V_GRAVITY) != 0 && rd16(r, V_ON_GROUND) == 0 &&
          direction == rd16(r, V_LAST_DIRECTION) &&
          (direction == 7 || direction == 6 || direction == 8))) {
        starting_action(r);
    }
    frame_objects(r);
    wr16(r, V_FRAMES_COUNTED, 0);
    wr16(r, V_DIRECTION_KEY, 0);
}

/*
 * A frame of the act: HELP (the other screen mode), else the controls read,
 * F1 (the equipment screen) or ESC (the pause); Yuko's timers, her counter,
 * the scene's flags, her command; the scroll, the objects of the map, her
 * controls and the objects; when she was pushed against an object, a frame
 * more for it; the end of the frame.
 *
 * With the enhanced gameplay (gameplay.h), a frame in which Yuko is in the
 * air, or in which the screen follows a slide of the camera's margins, makes
 * its scroll and its objects in no time (v2r_untimed_begin): on the machine,
 * a frame that scrolls the screen both ways (or sideways alone) redraws its
 * edges and runs late, the action then at half its pace; her jumps and the
 * camera keep theirs. In the scenes of a boss, the whole frame is made in no
 * time, from her timers to the objects, and so is the frame of a push: the
 * boss, its parts and its shots make the frames run late on the machine, the
 * fight then down to half its pace or less. Otherwise the frames keep the
 * game's pace.
 */
static void act_frame(v2r_ctx *r)
{
    const bool slid = gameplay_act_frame(r);
    bool full;
    bool untimed;

    v2_phase_note(V2_PHASE_ACT);
    v2r_set_d16(r, 1, 0xA);
    v2r_iocs(r, 0x04); /* _BITSNS */
    if ((v2r_d(r, 0) & KEYS_HELP) != 0) {
        help_key(r);
    } else {
        v2r_set_a(r, 0, CONTROLS_READ);
        v2r_call(r, CONTROLS_READ);
        if (rd16(r, V_EQUIPMENT_KEY) != 0) {
            equipment_from_act(r);
            v2r_call(r, EQUIPMENT_SCREEN);
            equipment_to_act(r);
        } else {
            v2r_set_d16(r, 1, 0);
            v2r_iocs(r, 0x04); /* _BITSNS */
            if ((v2r_d(r, 0) & KEYS_ESCAPE) != 0) {
                game_pause(r);
            }
        }
    }
    full = gameplay_full_pace(r);
    if (full) {
        v2r_untimed_begin(r);
    }
    v2r_call(r, YUKO_TIMERS);
    v2r_call(r, YUKO_COUNTER_SPENT);
    stage_flags(r);
    untimed = slid || gameplay_airborne(r);
    v2r_call(r, YUKO_COMMAND);
    untimed = untimed || gameplay_airborne(r);
    if (untimed) {
        v2r_untimed_begin(r);
    }
    for (unsigned side = 0; side < 4; ++side) {
        wr16(r, V_SIDES + 2u * side, 0);
    }
    v2r_call(r, SCROLL_FRAME);
    v2r_call(r, MAP_OBJECTS);
    wr16(r, V_YUKO_HURT, 0);
    wr16(r, V_DAMAGE, 0);
    v2r_call(r, ACT_CONTROLS);
    objects_frame(r);
    if (untimed) {
        v2r_untimed_end(r);
    }
    if (full) {
        v2r_untimed_end(r);
    }
    if (rd16(r, V_SIDES) != 0 || rd16(r, V_SIDES + 2u) != 0) {
        frame_end(r);
        if (full) {
            v2r_untimed_begin(r);
        }
        v2r_call(r, YUKO_PUSHED);
        v2r_call(r, SCROLL_FRAME);
        objects_frame(r);
        if (full) {
            v2r_untimed_end(r);
        }
    }
    frame_end(r);
}

/*
 * The frames of the act, one after the other until the scene ends, then
 * user mode again. Before each one, the safe point of the game's states
 * (native/rewrite.h): nothing of the loop is kept in C from a frame to the
 * next, and a state taken there takes the game up again with the frame
 * (resumed: from right after the safe point).
 */
static void act_frames(v2r_ctx *r, bool resumed)
{
    do {
        if (!resumed) {
            v2r_safe_point(r);
        }
        resumed = false;
        act_frame(r);
    } while (rd16(r, V_FRAME_ENDS) == 0);
    v2r_call(r, SUPER_LEAVE);
}

/* The act's frame loop taken up again from a state of the game, at its safe point. */
static void act_loop_resumed(v2r_ctx *r)
{
    act_frames(r, true);
}

/*
 * The act's frame loop, for a scene (unless GAME-SKIP): Yuko placed, the
 * objects cleared, the scroll set up, the event object (Yuko's) made; in
 * supervisor mode from then on, three starting frames, then a frame after
 * the other until the scene ends.
 */
static void act_loop(v2r_ctx *r)
{
    uint32_t counter;

    if (rd16(r, V_ACTS_SKIPPED) != 0) {
        return;
    }
    v2_phase_note(V2_PHASE_ACT);
    gameplay_reset(); /* Yuko on the ground (the enhanced jumps) */
    v2r_call(r, YUKO_START_POSITION);
    v2r_call(r, OBJECTS_CLEAR);
    v2r_call(r, OBJECT_NUMBERS_CLEAR);
    auto_scroll_setup(r);
    scroll_margins(r);
    frame_counter(r);
    wr16(r, V_YUKO_ACTION, 1);
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, EVENT_REMOVE);
    v2r_call(r, EVENT_SPAWN);
    v2r_call(r, SUPER_LEAVE);
    v2r_call(r, SUPER_ENTER);
    wr16(r, V_YUKO_HURT, 0);
    wr16(r, V_DAMAGE, 0);
    wr16(r, V_DIRECTION_KEY, '6');
    /* The count of the starting frames in D0 (kept on the stack around each, DBRA). */
    counter = (v2r_d(r, 0) & 0xFFFF0000u) | 2u;
    do {
        v2r_set_d(r, 0, counter);
        starting_frame(r);
        counter = (counter & 0xFFFF0000u) | (uint16_t)((uint16_t)counter - 1u);
        v2r_set_d(r, 0, counter);
    } while ((uint16_t)counter != 0xFFFF);
    wr16(r, V_SPRITES_SHOWN, 0xFF);
    act_frames(r, false);
}

const v2r_resume v2_act_frame_resumes[] = {
    {"VAL1", 0x080ED2, V2R_RESUME_SAFE_POINT, 0, act_loop_resumed},
};

const size_t v2_act_frame_resumes_count =
    sizeof v2_act_frame_resumes / sizeof v2_act_frame_resumes[0];

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}
#define H(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, true, false}
/* Long busy loops, large pictures unpacked: a larger budget. */
#define LONG(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 300000000u, false, false}
/* The objects of a frame may draw an enemy gauge of no segment (65536 of them). */
#define HUGE(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 1500000000u, false, false}

/* Made of DOS calls, never comparable: attached only while the rewrites run. */
#define DOS(entry, run) {"VAL1", entry, run, #run, NULL, 0, true, 0, false, true}

const v2r_routine v2_act_frame_table[] = {
    DOS(KYSMP_READ, kysmp_read),
    DOS(KYSMP_CREATE, kysmp_create),
    DOS(KYSMP_OPEN, kysmp_open),
    DOS(KYSMP_CLOSE, kysmp_close),
    DOS(KYSMP_WRITE, kysmp_keys_write),
    S(0x080ED2, act_loop),
    LONG(0x0801DE, death_sequence),
    LONG(0x08032E, long_delay),
    S(0x080342, sprites_and_objects_hidden),
    S(0x080354, sprites_hidden),
    S(0x080376, objects_frozen),
    S(0x080B9E, game_pause),
    S(0x080BAE, pause_message),
    S(0x080BBE, pause_message_off),
    S(0x080BCE, escape_held),
    S(0x080BDE, pause_delay),
    S(0x080BF2, equipment_from_act),
    S(0x080C0A, objects_equipment),
    S(0x080C48, equipment_to_act),
    S(0x080C84, enemy_gauge_back),
    S(0x080C94, music_keep),
    S(0x080CA0, music_back),
    S(0x080CB2, palette_keep),
    S(0x080CD0, palette_kept_shown),
    S(0x080D18, auto_scroll_setup),
    S(0x080D50, scroll_margins),
    S(0x080DA4, stage_music_unless_3),
    S(0x080DAE, stage_music),
    S(0x080DCE, shots_clear),
    LONG(0x080DE4, act_setup),
    LONG(0x080E2C, scenery_setup),
    S(0x080E4E, scene_setup),
    S(0x08120C, stage_flags),
    S(0x081528, frame_end),
    HUGE(0x08175C, objects_frame),
    S(0x081792, stage_message),
    S(0x0817B2, faded_bg_on),
    S(0x0817CC, layers_shown),
    S(0x0817F4, faded_bg_on_faded),
    S(0x081848, palette_cleared_faded),
    S(0x081852, palette_cleared_faded_5),
    S(0x08185C, palette_cleared_bg_off),
    S(0x08187C, fade_16),
    S(0x08189C, fade_5),
    S(0x08193A, scene_end_test),
    S(0x081B40, layer_priority),
    S(0x0827E4, frame_counter),
    H(0x0827F8, frame_counted),
    S(0x082800, help_key),
    S(0x082834, help_wait),
    S(0x082848, mode_15khz),
    S(0x0828A4, short_wait),
    S(0x0828AE, mode_31khz),
    S(0x082A0A, kysmp),
    S(0x082AB4, kysmp_write),
    S(0x082D4A, sprites_reset),
    S(0x082D92, bg_of_scene),
    S(0x082DAE, palette_13),
    S(0x082EEA, frame_wait),
    LONG(0x087132, scenery_pictures_call),
    S(0x08713E, scene_files),
    S(0x0878F8, map_blocks),
    S(0x087984, block_solidity),
    S(0x0879C0, block_pictures),
    LONG(0x087AC0, scenery_pictures),
};

const size_t v2_act_frame_table_count = sizeof v2_act_frame_table / sizeof v2_act_frame_table[0];
