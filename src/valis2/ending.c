/*
 * The ending (ending.h): the overlay's own routines.
 *
 *  - the scenes: a scene of the script E_PACHI.ADT runs from its first
 *    command up to the command $8F that ends it; between two commands, each
 *    step lasts three frames, the mouth of the picture opened and shut by
 *    turns when it speaks; a command of $00-$7F is handed to the scene's
 *    callback (an image drawn, a rectangle of animation copied), $80 plays
 *    the scene's voice, $81 fades the music out, $82 and $83 stop and start
 *    the mouth;
 *  - the text of the cast in sprites, half a character wide steps, and the
 *    ticker of the contest screen, a character at a time moving to the left;
 *  - the pictures that scroll behind the cast and the contest screen, drawn
 *    on two halves of a page by turns;
 *  - the files of the sound driver read and handed to it;
 *  - the overlay's body: the whole ending, in order.
 * The image decoder, the palettes and their fades are copies of those of the
 * visual scenes' player (visual_player.c), with the ending's own addresses.
 */
#include "valis2/ending.h"

#include "lang/ending.h"
#include "lang/scripts.h"
#include "valis2/routines.h"
#include "valis2/visual.h"

enum {
    /* Variables. */
    V_FRAMES = 0x0125BC,        /* word: frames left of a counted wait */
    V_CLEARED = 0x0125BE,       /* word cleared at the start, never read */
    V_VIDEO_SAVED = 0x0125C0,   /* words: VC R0, R1 and R2 as VAL1 left them */
    V_VECTORS_SAVED = 0x0125C6, /* longs: the NMI and TRAP #8-#14 vectors of VAL1 */
    V_WORK = 0x0125E6,          /* long: where the later pictures are read */
    V_FADE_ASKED = 0x0125EA,    /* word: set when the music reaches its pattern $44 */
    V_PATTERN_41 = 0x0125EC,    /* word: set when it reaches its pattern $41, never read */
    V_FADE_STEP = 0x0125EE,     /* word: the step of the last fade, from $40 down to 0 */
    V_CONTEST_FRAME = 0x0125F0, /* word: the image of the contest screen's animation */
    V_CAST_WAIT = 0x0125F2,     /* word: steps to the next page of the cast */
    V_TICKER_WAIT = 0x0125F4,   /* word: steps to the next character of the ticker */
    V_CAST_AT = 0x0125F6,       /* long: the next page of the cast, -1: no more */
    V_PICTURE = 0x0125FC,       /* word: the image of the scrolling picture */
    V_FLASH = 0x0125FE,         /* word: toggled at each step of the last fade */
    V_SCROLL_X = 0x012600,      /* words: the scroll of graphic planes 0-1 or 2-3 */
    V_SCROLL_Y = 0x012602,      /* (the half of the page last drawn, in lines) */
    V_BG_X = 0x012604,          /* words: the scroll of the BG, times 16 */
    V_BG_Y = 0x012606,          /* (counted down by the frame interrupt) */
    V_CONTEST_PAGE = 0x012608,  /* word: toggled: the page the next image goes to */
    V_CONTEST_X = 0x01260A,     /* word: the contest screen's scroll */
    FRAMES_TABLE = 0x01260C,    /* the rectangles of the animations, 16 bytes each */
    V_IMAGES = 0x01270C,        /* long: the set of images in use */
    V_IMAGES_2 = 0x012710,      /* long: a second set */
    CONTEST_IMAGES = 0x0122B0,  /* words: the images of the contest screen's animation */
    SCENE_COMMANDS = 0x012312,  /* the scene commands $80-$8F, a long each */
    SCRIPT = 0x012714,          /* the scenes' script, E_PACHI.ADT */
    DRIVE = 0x018718,           /* word: the drive the reader uses (0 A, 1 B) */
    PALETTES = 0x01AB22,        /* the palettes of E_PAL.A68, 256 words each */
    FADE_OUT = 0x020B22,        /* the palette of a fade, 256 words */
    FADE_FROM = 0x020D22,       /* colours faded from: green, red, blue words */
    FADE_TO = 0x021322,         /* colours faded to */
    V_SCENE_IMAGES = 0x021922,  /* long: the set of images of the scene */
    V_SCENE_SCRIPT = 0x021926,  /* long: the next scene's first command */
    V_SCENE_NUMBER = 0x02192A,  /* word: the scene's number (its voice is $300 + it) */
    V_MOUTH_TOGGLE = 0x02192C,  /* word: toggled at each step: the image of the mouth */
    V_MOUTH_MOVES = 0x02192E,   /* word: negative while the mouth moves */
    V_MOUTH_OPEN = 0x021930,    /* words: the two images of the mouth */
    V_MOUTH_CLOSED = 0x021932,  /* */
    TICKER_GLYPH = 0x021938,    /* the ticker's pattern being made: two halves of $40 bytes */
    V_TICKER_SPRITE = 0x0219B8, /* word: the ticker's next sprite (0 to 127) */
    TEXT_GLYPH = 0x0219BA,      /* the cast's pattern being made */
    CURSOR = 0x021A3A,          /* words: x (half characters), y, sprite, then the window:
                                   left, top, width, height */
    V_FILE_SIZE = 0x021C44,     /* long: the size of the file read last */
    SONG_BUFFER = 0x021C4C,     /* where the music played is unpacked */
    SOUND_TITLES = 0x025C4C,    /* ENDING.A0B */
    SOUND_SAMPLES = 0x02D04C,   /* VALIS2.PCM */
    SOUND_EFFECTS = 0x02AE4C,   /* ENDING.SE */
    SOUND_VOICES = 0x029C4C,    /* the file named at $0124B0 */
    SOUND_SONGS = 0x04524C,     /* the file named at $0124A4 */
    CAST = 0x0114F4,            /* the pages of the cast: 4 lines of words ending with 0, $FFFF */
    TICKER_TEXT = 0x011E2A,     /* the ticker's characters, $8197 back to the first */
    TICKER_PAUSE = 0x8276,      /* a character of the ticker that waits 40 steps */
    TICKER_LOOP = 0x8197,
    ANIMATION_STEPS = 0x0114C2, /* pairs of bytes: steps to wait, rectangle */
    NAME_SCRIPT = 0x01146A,     /* E_PACHI.ADT */
    NAME_PALETTES = 0x011475,   /* E_PAL.A68 */
    NAME_PICTURES_1 = 0x011480, /* E_1.A68 */
    NAME_PICTURES_2 = 0x01148B, /* E_2.A68 */
    NAME_PICTURES_3 = 0x011496, /* E_3.A68 */
    NAME_YUKO = 0x0114A1,       /* E_YUKO.A68 */
    NAME_END = 0x0114AC,        /* E_END.A68 */
    NAME_LAST = 0x0114B7,       /* E_ZAN.A68 */
    NAME_TITLES = 0x012480,     /* ENDING.A0B */
    NAME_EFFECTS = 0x01248C,    /* ENDING.SE */
    NAME_SAMPLES = 0x012498,    /* VALIS2.PCM */
    NAME_SONGS = 0x0124A4,
    NAME_VOICES = 0x0124B0,

    /* Routines called translated. */
    EJECT_WAIT = 0x009C00,    /* the disk asked for again */
    READ_TABLES = 0x009C46,   /* the drive's directory and FAT read: D0 < 0 failed */
    FILE_ENTRY = 0x009D1E,    /* the directory entry of the name at A0, D0 < 0: none */
    READ_FILE = 0x009D7C,     /* the file named at A0 read to A1: D0 < 0 failed */
    FILE_SIZE = 0x009BCC,     /* the size of the file named at A0, in D0 */
    LZSS_WINDOW = 0x009F6C,   /* the LZSS decoder's window filled */
    SOUND_INSTALL = 0x00FF56, /* the sound driver installed */
    MUSIC_START = 0x0113A8,   /* music D0 unpacked and started */
    PATTERN_READ = 0x011414,  /* D0: the pattern of the music being played */
    ENTRY_TABLE = 0x011436,   /* the entries of the file at A1 listed before it */
    SCENE_CALLBACK_COPY = 0x00F89C,
    SCENE_CALLBACK_MOUTH = 0x00F8F2,
    CONTEST_STEP = 0x0098B0, /* contest_step, as a language's ticker calls it */

    /* The scene commands' routines, as the table holds them. */
    COMMAND_VOICE = 0x00F866,
    COMMAND_FADE = 0x00F878,
    COMMAND_MOUTH_OFF = 0x00F882,
    COMMAND_MOUTH_ON = 0x00F88C,
    COMMAND_END = 0x00F7B4,

    /* Hardware. */
    GVRAM = 0xC00000,
    LINE = 0x400,
    TEXT_VRAM = 0xE00000,
    CRTC = 0xE80000,
    CRTC_R20 = 0xE80028,
    PALETTE = 0xE82000,
    TEXT_PALETTE = 0xE82200,
    SPRITE_PALETTE_1 = 0xE82220,
    VC_R0 = 0xE82400,
    VC_R1 = 0xE82500,
    VC_R2 = 0xE82600,
    SPRITES = 0xEB0000,
    BG_CONTROL = 0xEB0808,
    PCG = 0xEB8000,
    BG_DATA_1 = 0xEBE000,
    BG_END = 0xEC0000,
    BG_LINE = 0x40,
    SPRITE_COUNT = 128,
    FIRST_TEXT_SPRITE = 2,

    IOCS_FNTADR = 0x16,
    IOCS_B_CUROFF = 0x1F,
    IOCS_VDISPST = 0x6C,
    FONT_16 = 8
};

/* The words of the cast's cursor block. */
enum { CURSOR_X, CURSOR_Y, CURSOR_SPRITE, WINDOW_LEFT, WINDOW_TOP, WINDOW_WIDTH, WINDOW_HEIGHT };

static uint32_t cursor_word(unsigned which)
{
    return CURSOR + 2u * which;
}

/* The ending's copy of the visual scenes' player: where its palettes, fades and text are. */
static const visual_player k_ending = {
    .video_saved = V_VIDEO_SAVED,
    .vectors_saved = V_VECTORS_SAVED,
    .palettes = PALETTES,
    .fade_out = FADE_OUT,
    .fade_from = FADE_FROM,
    .fade_to = FADE_TO,
    .glyph = TEXT_GLYPH,
    .cursor = CURSOR,
    .find_file = 0x009DE0,
    .eject_wait = EJECT_WAIT,
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return v2r_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    v2r_wr32(r, address, value);
}

static void or16(v2r_ctx *r, uint32_t address, uint16_t bits)
{
    wr16(r, address, (uint16_t)(rd16(r, address) | bits));
}

static void and16(v2r_ctx *r, uint32_t address, uint16_t bits)
{
    wr16(r, address, (uint16_t)(rd16(r, address) & bits));
}

/* The registers a routine keeps (MOVEM to and from the stack). */
typedef struct saved {
    uint32_t d[8], a[7];
} saved;

static saved save_registers(const v2r_ctx *r)
{
    saved s;

    for (unsigned n = 0; n < 8; ++n) {
        s.d[n] = v2r_d(r, n);
    }
    for (unsigned n = 0; n < 7; ++n) {
        s.a[n] = v2r_a(r, n);
    }
    return s;
}

static void restore_registers(v2r_ctx *r, const saved *s)
{
    for (unsigned n = 0; n < 8; ++n) {
        v2r_set_d(r, n, s->d[n]);
    }
    for (unsigned n = 0; n < 7; ++n) {
        v2r_set_a(r, n, s->a[n]);
    }
}

/* A word shifted right arithmetically by one (ASR.W #1). */
static uint16_t asr16(uint16_t x)
{
    return (uint16_t)((x >> 1) | (x & 0x8000u));
}

/* DBRA on Dn: its low word counted down, true while it has not gone past 0. */
static bool dbra(v2r_ctx *r, unsigned n)
{
    v2r_set_d16(r, n, (uint16_t)(v2r_d(r, n) - 1u));
    return (uint16_t)v2r_d(r, n) != 0xFFFF;
}

/* ---------------------------------------------------------------------------------------------
 * Waits, scrolls, sound
 */

static void frame(v2r_ctx *r)
{
    visual_frame(r);
}

/* count frames, counted down in V_FRAMES. */
static void frames(v2r_ctx *r, uint16_t count)
{
    visual_frames(r, V_FRAMES, count);
}

static void scroll_01(v2r_ctx *r, uint16_t x, uint16_t y)
{
    visual_scroll(r, VISUAL_PLANES_01, x, y);
}

static void scroll_23(v2r_ctx *r, uint16_t x, uint16_t y)
{
    visual_scroll(r, VISUAL_PLANES_23, x, y);
}

static void scroll_bg(v2r_ctx *r, uint16_t x, uint16_t y)
{
    visual_bg_scroll(r, x, y);
}

/* ---------------------------------------------------------------------------------------------
 * The subtitles of a language (lang/ending.h), as the English translation shows them
 */

enum {
    SUBTITLE_NEXT = V2_SCRIPT_WORK + 0xA0,  /* long: the next subtitle */
    SUBTITLE_TIMING = V2_SCRIPT_WORK + 0xA4 /* long: the next pair of the timing */
};

static bool subtitles_on(void)
{
    return v2_ending_subtitles() != 0;
}

/* The subtitles' window back to the whole screen, the timing from its start. */
static void subtitles_begin(v2r_ctx *r)
{
    if (!subtitles_on()) {
        return;
    }
    wr32(r, SUBTITLE_TIMING, v2_ending_timing());
    wr32(r, SUBTITLE_NEXT, v2_ending_subtitles());
    visual_language_reset(r);
}

/* The subtitle at `at` drawn (in colour 1): {at X Y} a new place; the next one kept. */
static void subtitle_shown(v2r_ctx *r, uint32_t at)
{
    const saved s = save_registers(r);

    v2r_set_d16(r, 3, 1);
    for (;;) {
        const uint8_t c = v2r_rd8(r, at++);

        if (c == 0) {
            break;
        }
        if (c < 0x0A) {
            const uint8_t top = v2r_rd8(r, at++);

            visual_language_at(r, c, top);
            continue;
        }
        visual_language_draw(r, c);
    }
    wr32(r, SUBTITLE_NEXT, at);
    restore_registers(r, &s);
}

static void subtitle_next(v2r_ctx *r)
{
    if (subtitles_on()) {
        subtitle_shown(r, rd32(r, SUBTITLE_NEXT));
    }
}

/* A voice of the ending ($300-$3FF, but $306): the window cleared, the subtitle it starts with. */
static void subtitle_voice(v2r_ctx *r, uint16_t voice)
{
    saved s;

    if (!subtitles_on() || voice < 0x300 || voice >= 0x400 || voice == 0x306) {
        return;
    }
    s = save_registers(r);
    wr16(r, TEXT_PALETTE + 2, 0xFFFF);
    visual_language_clear(r);
    for (uint32_t at = v2_ending_voices();; at += 4) {
        if (rd16(r, at) == voice) {
            subtitle_shown(r, v2_ending_subtitles() + rd16(r, at + 2));
            break;
        }
        if (rd16(r, at + 2) == 0xFFFF) {
            break;
        }
    }
    restore_registers(r, &s);
}

/* A step of a scene: the next subtitle, or the window cleared, when the timing says so. */
static void subtitle_step(v2r_ctx *r, uint16_t step, uint16_t scene)
{
    uint32_t at;
    uint16_t key;

    if (!subtitles_on()) {
        return;
    }
    at = rd32(r, SUBTITLE_TIMING);
    key = (uint16_t)((uint16_t)(step << 6) | (scene & 0xFFu));
    if (rd16(r, at) != key) {
        return;
    }
    wr32(r, SUBTITLE_TIMING, at + 4);
    if (rd16(r, at + 2) != 0) {
        subtitle_next(r);
    } else {
        const saved s = save_registers(r);

        visual_language_clear(r);
        restore_registers(r, &s);
    }
}

/* TRAP #0 to the sound driver: D0.w the sound (the upper word kept), D1 as MOVEQ sets it. */
static void sound(v2r_ctx *r, uint16_t number, uint32_t d1)
{
    subtitle_voice(r, number);
    v2r_set_d16(r, 0, number);
    v2r_set_d(r, 1, d1);
    v2r_trap(r, 0);
}

/* TRAP #0 with D0 and D1 as MOVEQ sets them (-12: the volume, -11: the music faded out). */
static void sound_command(v2r_ctx *r, uint32_t d0, uint32_t d1)
{
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_trap(r, 0);
}

static void music(v2r_ctx *r, uint32_t number)
{
    v2r_set_d(r, 0, number);
    v2r_call(r, MUSIC_START);
}

/* The frame interrupt taken away (A1 = 0). */
static void frame_interrupt_off(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_VDISPST);
}

/* ---------------------------------------------------------------------------------------------
 * The visual scenes' routines, at the ending's addresses
 */

static void palette_set(v2r_ctx *r)
{
    visual_palette_set(r, &k_ending);
}

static void fade_split_palette_from(v2r_ctx *r)
{
    visual_fade_split_palette_from(r, &k_ending);
}

static void fade_split_palette_to(v2r_ctx *r)
{
    visual_fade_split_palette_to(r, &k_ending);
}

static void fade_fill_from(v2r_ctx *r)
{
    visual_fade_fill_from(r, &k_ending);
}

static void fade_fill_to(v2r_ctx *r)
{
    visual_fade_fill_to(r, &k_ending);
}

static void fade_mix(v2r_ctx *r)
{
    visual_fade_mix(r, &k_ending);
}

static void fade_show(v2r_ctx *r)
{
    visual_fade_show(r, &k_ending);
}

/* Palette `number` of E_PAL.A68 shown now. */
static void palette(v2r_ctx *r, uint32_t number)
{
    v2r_set_d(r, 0, number);
    palette_set(r);
}

/* Image `image` of the set at (`images`) drawn at `to` + its place (where 0) or at `to` (-1). */
static void decode(v2r_ctx *r, uint32_t images, uint32_t to, uint32_t image, uint32_t where)
{
    v2r_set_a(r, 0, rd32(r, images));
    v2r_set_a(r, 2, to);
    v2r_set_d(r, 0, image);
    v2r_set_d(r, 1, where);
    visual_decode_image(r);
}

/* ---------------------------------------------------------------------------------------------
 * The files
 */

/* A routine of the reader called until D0 says it worked (>= 0), the disk asked for again
 * between two tries. */
static void until_done(v2r_ctx *r, uint32_t routine)
{
    for (;;) {
        v2r_call(r, routine);
        if ((int32_t)v2r_d(r, 0) >= 0) {
            return;
        }
        v2r_call(r, EJECT_WAIT);
    }
}

/* The drive's directory and FAT read (not attached: it loops back to its first instruction). */
static void read_tables(v2r_ctx *r)
{
    until_done(r, READ_TABLES);
}

/* The directory entry of the file named at A0 (likewise). */
static void file_entry(v2r_ctx *r)
{
    until_done(r, FILE_ENTRY);
}

/* The file named at A0 read to A1 (likewise). */
static void read_file(v2r_ctx *r)
{
    until_done(r, READ_FILE);
}

/* The file named at A0 read to A1, its size kept in V_FILE_SIZE first. */
static void read_sized(v2r_ctx *r)
{
    v2r_call(r, FILE_SIZE);
    wr32(r, V_FILE_SIZE, v2r_d(r, 0));
    read_file(r);
}

/* The file `name` read to `to`, its size kept. */
static void sound_file(v2r_ctx *r, uint32_t name, uint32_t to)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, to);
    read_sized(r);
}

/* TRAP #0 function d0 given the table at a1. */
static void sound_table(v2r_ctx *r, uint32_t d0, uint32_t a1)
{
    v2r_set_a(r, 1, a1);
    v2r_set_d(r, 0, d0);
    v2r_trap(r, 0);
}

/*
 * The sound driver's files read (drive A: the titles, the samples and their
 * entries, the effects and theirs, the voices; drive B: the songs and their
 * entries), the driver installed and given its tables. The registers are
 * kept.
 */
static void sound_files(v2r_ctx *r)
{
    const saved s = save_registers(r);

    wr16(r, DRIVE, 0);
    read_tables(r);
    sound_file(r, NAME_TITLES, SOUND_TITLES);
    sound_file(r, NAME_SAMPLES, SOUND_SAMPLES);
    v2r_call(r, ENTRY_TABLE);
    sound_file(r, NAME_EFFECTS, SOUND_EFFECTS);
    v2r_call(r, ENTRY_TABLE);
    sound_file(r, NAME_VOICES, SOUND_VOICES);
    wr16(r, DRIVE, 1);
    read_tables(r);
    sound_file(r, NAME_SONGS, SOUND_SONGS);
    v2r_call(r, ENTRY_TABLE);
    v2r_call(r, SOUND_INSTALL);
    sound_table(r, 0xFFFFFFFDu, SONG_BUFFER);
    sound_table(r, 0xFFFFFFFCu, SOUND_SAMPLES - 0x200u);
    sound_table(r, 0xFFFFFFFBu, SOUND_EFFECTS - 0x200u);
    sound_table(r, 0xFFFFFFFAu, SOUND_SONGS - 0x200u);
    sound_table(r, 0xFFFFFFF9u, SOUND_VOICES);
    restore_registers(r, &s);
}

/* ---------------------------------------------------------------------------------------------
 * Text in sprites
 */

/*
 * Four points of a glyph line, the first or second half of its byte, as a
 * word of a sprite pattern (a point a nibble): the colour where the glyph
 * has its point, else the shadow colour where the point on its left has one,
 * except for the first point of the four (the game tests the point itself
 * there, so the shadow is never put on points 0 and 4 of a byte).
 */
static uint16_t glyph_word(uint8_t bits, unsigned half, uint8_t colour, uint8_t shadow)
{
    uint8_t pair[2];

    for (unsigned k = 0; k < 2; ++k) {
        const unsigned point = 4u * half + 2u * k;
        const bool even_set = (bits >> (7u - point)) & 1u;
        const bool even_shadow = (point & 3u) != 0 && ((bits >> (8u - point)) & 1u);
        const bool odd_set = (bits >> (6u - point)) & 1u;
        const bool odd_shadow = (bits >> (7u - point)) & 1u;
        const uint8_t high =
            even_set ? (uint8_t)(colour << 4) : (even_shadow ? (uint8_t)(shadow << 4) : 0);
        const uint8_t low = odd_set ? colour : (odd_shadow ? shadow : 0);

        pair[k] = (uint8_t)(high | low);
    }
    return (uint16_t)(pair[0] << 8 | pair[1]);
}

/* The glyph of character D0.w (IOCS _FNTADR, 16 dots) made a pattern at `to`: colour D3,
 * shadow D4. */
static void make_glyph(v2r_ctx *r, uint32_t to)
{
    const uint8_t colour = (uint8_t)v2r_d(r, 3);
    const uint8_t shadow = (uint8_t)v2r_d(r, 4);
    uint32_t glyph;

    v2r_set_d16(r, 1, (uint16_t)v2r_d(r, 0));
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    for (unsigned line = 0; line < 16; ++line) {
        const uint8_t left = v2r_rd8(r, glyph + 2u * line);
        const uint8_t right = v2r_rd8(r, glyph + 2u * line + 1u);

        wr16(r, to + 4u * line, glyph_word(left, 0, colour, shadow));
        wr16(r, to + 4u * line + 2u, glyph_word(left, 1, colour, shadow));
        wr16(r, to + 0x40u + 4u * line, glyph_word(right, 0, colour, shadow));
        wr16(r, to + 0x40u + 4u * line + 2u, glyph_word(right, 1, colour, shadow));
    }
}

/* Sprite `sprite` set at (x, y) on its own pattern, priority 3, its pattern copied from
 * `glyph`; the sprites shown. */
static void glyph_sprite(v2r_ctx *r, uint32_t glyph, uint16_t sprite, uint16_t x, uint16_t y)
{
    const uint32_t pattern = PCG + (uint32_t)(int32_t)(int16_t)(uint16_t)(sprite << 7);
    const uint32_t entry = SPRITES + (uint32_t)(int32_t)(int16_t)(uint16_t)(sprite << 3);

    wr16(r, entry, x);
    wr16(r, entry + 2, y);
    wr16(r, entry + 4, sprite);
    wr16(r, entry + 6, 3);
    and16(r, BG_CONTROL, 0xFBFF);
    for (unsigned i = 0; i < 0x80; i += 2) {
        wr16(r, pattern + i, rd16(r, glyph + i));
    }
}

/* Every sprite moved by -16 on one coordinate (0 x, 2 y); those that land at or below
 * `limit` (an unsigned comparison: hidden sprites, at 0, are moved to the end of the
 * coordinates instead) taken away. */
static void sprites_moved(v2r_ctx *r, unsigned coordinate, uint16_t limit)
{
    for (unsigned i = 0; i < SPRITE_COUNT; ++i) {
        const uint32_t at = SPRITES + 8u * i;
        const uint16_t moved = (uint16_t)(rd16(r, at + coordinate) - 0x10u);

        if (moved > limit) {
            wr16(r, at + coordinate, moved);
        } else {
            for (unsigned w = 0; w < 4; ++w) {
                wr16(r, at + 2u * w, 0);
            }
        }
    }
}

/*
 * A character of the cast (D0.w, Shift-JIS) put at the cursor: its glyph in
 * colour D3 with a shadow of colour D4, the next sprite (2 to 127, then 2
 * again) on it. The cursor counts half characters (8 points): it moves on by
 * 2; past the right of the window it goes to the next line, and below the
 * window every sprite moves up a line, those that reach the top line taken
 * away. The registers are kept.
 */
static void character(v2r_ctx *r)
{
    const saved s = save_registers(r);
    uint16_t sprite;
    uint16_t x;
    uint16_t y;

    make_glyph(r, TEXT_GLYPH);
    sprite = rd16(r, cursor_word(CURSOR_SPRITE));
    x = rd16(r, cursor_word(CURSOR_X));
    y = rd16(r, cursor_word(CURSOR_Y));
    glyph_sprite(r, TEXT_GLYPH, sprite, (uint16_t)((x << 3) + 0x10), (uint16_t)((y << 4) + 0x10));
    x = (uint16_t)(x + 2u);
    if ((int16_t)x >= (int16_t)rd16(r, cursor_word(WINDOW_WIDTH))) {
        x = rd16(r, cursor_word(WINDOW_LEFT));
        y = (uint16_t)(y + 1u);
        if ((int16_t)y >= (int16_t)rd16(r, cursor_word(WINDOW_HEIGHT))) {
            y = (uint16_t)(y - 1u);
            sprites_moved(r, 2, (uint16_t)(rd16(r, cursor_word(WINDOW_TOP)) << 4));
        }
    }
    wr16(r, cursor_word(CURSOR_X), x);
    wr16(r, cursor_word(CURSOR_Y), y);
    sprite = (uint16_t)(sprite + 1u);
    wr16(r, cursor_word(CURSOR_SPRITE), sprite == SPRITE_COUNT ? FIRST_TEXT_SPRITE : sprite);
    restore_registers(r, &s);
}

/* The cast's window: the whole screen, 64 half characters by 16 lines, the cursor at its
 * corner; all sprites hidden, the sprites shown. The registers are kept. */
static void text_reset(v2r_ctx *r)
{
    wr16(r, cursor_word(CURSOR_X), 0);
    wr16(r, cursor_word(CURSOR_Y), 0);
    wr16(r, cursor_word(CURSOR_SPRITE), FIRST_TEXT_SPRITE);
    wr16(r, cursor_word(WINDOW_LEFT), 0);
    wr16(r, cursor_word(WINDOW_TOP), 0);
    wr16(r, cursor_word(WINDOW_WIDTH), 0x40);
    wr16(r, cursor_word(WINDOW_HEIGHT), 0x10);
    for (unsigned i = 0; i < 4u * SPRITE_COUNT; ++i) {
        wr16(r, SPRITES + 2u * i, 0);
    }
    or16(r, BG_CONTROL, 0x200);
}

/*
 * A line of the cast: the words at A0 up to a 0 (Shift-JIS characters),
 * centred on the 64 half characters of the screen, on line D1.w. Out: A0 and
 * A1 past the 0, D0 = 0, D2 = twice the number of characters, D3 = 1 and
 * D4 = 2 when there was one.
 */
static void text_line(v2r_ctx *r)
{
    uint32_t at = v2r_a(r, 0);
    uint16_t width = 0;

    while (rd16(r, at) != 0) {
        at += 2;
        width = (uint16_t)(width + 2u);
    }
    v2r_set_a(r, 1, at + 2);
    v2r_set_d(r, 2, width);
    v2r_set_d(r, 0, asr16((uint16_t)(0x40u - width)));
    wr16(r, cursor_word(CURSOR_X), (uint16_t)v2r_d(r, 0));
    wr16(r, cursor_word(CURSOR_Y), (uint16_t)v2r_d(r, 1));
    for (;;) {
        const uint32_t a0 = v2r_a(r, 0);
        const uint16_t c = rd16(r, a0);

        v2r_set_a(r, 0, a0 + 2);
        v2r_set_d16(r, 0, c);
        if (c == 0) {
            break;
        }
        v2r_set_d(r, 3, 1);
        v2r_set_d(r, 4, 2);
        character(r);
    }
}

/*
 * A character of the contest screen's ticker (D0.w): its glyph in colour D3
 * with a shadow of colour D4 put on the ticker's next sprite (0 to 127) at
 * the right of the screen, at the next frame; then every sprite moves left
 * by 16 points, those that land in the left part (x from $10 to $80) taken
 * away. The registers are kept.
 */
static void ticker_character(v2r_ctx *r)
{
    const saved s = save_registers(r);
    uint16_t sprite;

    make_glyph(r, TICKER_GLYPH);
    sprite = rd16(r, V_TICKER_SPRITE);
    frame(r);
    glyph_sprite(r, TICKER_GLYPH, sprite, 0x1B0, 0x74);
    sprites_moved(r, 0, 0x70);
    wr16(r, V_TICKER_SPRITE, (uint16_t)((rd16(r, V_TICKER_SPRITE) + 1u) & 0x7Fu));
    restore_registers(r, &s);
}

/* The ticker started again: its first sprite 0, all sprites hidden at the next frame, the
 * sprites shown. The registers are kept. */
static void sprites_cleared(v2r_ctx *r)
{
    wr16(r, V_TICKER_SPRITE, 0);
    frame(r);
    for (unsigned i = 0; i < 4u * SPRITE_COUNT; ++i) {
        wr16(r, SPRITES + 2u * i, 0);
    }
    or16(r, BG_CONTROL, 0x200);
}

/* ---------------------------------------------------------------------------------------------
 * The text box in BG1, the scrolling pictures
 */

/*
 * BG data area 1 filled: D2.w lines of D1.w cells of the inside of the box
 * ($100) then cells of the outside ($101, the rest of the 64 of the line),
 * then the outside up to the end of the area. Leaves A0 at the end, D2.w =
 * $FFFF and, after a line or more, D0 = $FFFF.
 */
static void text_box(v2r_ctx *r)
{
    uint32_t at = BG_DATA_1;
    const uint16_t width = (uint16_t)v2r_d(r, 1);
    uint16_t lines = (uint16_t)v2r_d(r, 2);

    for (;;) {
        uint16_t n;

        lines = (uint16_t)(lines - 1u);
        if ((int16_t)lines < 0) {
            break;
        }
        for (n = width; (int16_t)(n = (uint16_t)(n - 1u)) >= 0;) {
            wr16(r, at, 0x100);
            at += 2;
        }
        v2r_set_d16(r, 0, n);
        for (n = (uint16_t)(BG_LINE - width); (int16_t)(n = (uint16_t)(n - 1u)) >= 0;) {
            wr16(r, at, 0x101);
            at += 2;
        }
        v2r_set_d(r, 0, n); /* MOVEQ first: the upper word cleared */
    }
    while (at != BG_END) {
        wr16(r, at, 0x101);
        at += 2;
    }
    v2r_set_d16(r, 2, lines);
    v2r_set_a(r, 0, at);
}

static void box(v2r_ctx *r, uint32_t width, uint32_t height)
{
    v2r_set_d(r, 1, width);
    v2r_set_d(r, 2, height);
    text_box(r);
}

/* Graphic planes 0-1 scrolled to (V_SCROLL_X, y). */
static void scroll_01_at(v2r_ctx *r, uint16_t y)
{
    wr16(r, VISUAL_CRTC_R12, rd16(r, V_SCROLL_X));
    wr16(r, VISUAL_CRTC_R12 + 2, y);
    wr16(r, VISUAL_CRTC_R12 + 4, rd16(r, V_SCROLL_X));
    wr16(r, VISUAL_CRTC_R12 + 6, y);
}

/* The next image of the scrolling picture drawn into the other half of page 0. Out: D0 its
 * line minus 32 (in the low word), D1 = -1, A0 the set, A2 where it was drawn. */
static void picture_drawn(v2r_ctx *r)
{
    const uint16_t half = (uint16_t)(rd16(r, V_SCROLL_Y) ^ 0x100u);

    wr16(r, V_SCROLL_Y, half);
    v2r_set_a(r, 0, rd32(r, V_IMAGES));
    v2r_set_d(r, 0, (uint32_t)half * LINE);
    v2r_set_a(r, 2, GVRAM + v2r_d(r, 0));
    v2r_set_d16(r, 0, rd16(r, V_PICTURE));
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    visual_decode_image(r);
    v2r_set_d16(r, 0, rd16(r, V_SCROLL_Y));
    v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) - 0x20u));
}

/*
 * A step of the picture that scrolls behind the cast: its next image drawn
 * in the other half of page 0, 7 frames, the planes scrolled onto it; the
 * images 13 to 17 by turns.
 */
static void picture_step(v2r_ctx *r)
{
    picture_drawn(r);
    frames(r, 7);
    scroll_01_at(r, (uint16_t)v2r_d(r, 0));
    wr16(r, V_PICTURE, (uint16_t)(rd16(r, V_PICTURE) + 1u));
    if (rd16(r, V_PICTURE) == 0x12) {
        wr16(r, V_PICTURE, 0xD);
    }
}

/*
 * The contest screen's animation: its next image drawn on page 0 or 1 by
 * turns (at line $164 or $64 of the scroll), the planes scrolled onto it at
 * the next frame.
 */
static void contest_picture(v2r_ctx *r)
{
    const uint16_t page = (uint16_t)~rd16(r, V_CONTEST_PAGE);
    const bool second = (int16_t)page < 0;
    const uint16_t y = second ? 0x64 : 0x164;
    uint16_t offset;

    wr16(r, V_CONTEST_PAGE, page);
    v2r_set_a(r, 0, rd32(r, V_IMAGES));
    v2r_set_a(r, 2, second ? 0xC40000 : GVRAM);
    v2r_set_a(r, 1, CONTEST_IMAGES);
    offset = (uint16_t)(rd16(r, V_CONTEST_FRAME) << 1);
    v2r_set_d16(r, 0, rd16(r, CONTEST_IMAGES + (uint32_t)(int32_t)(int16_t)offset));
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    visual_decode_image(r);
    frame(r);
    wr16(r, VISUAL_CRTC_R12, rd16(r, V_CONTEST_X));
    wr16(r, VISUAL_CRTC_R12 + 2, y);
    wr16(r, VISUAL_CRTC_R12 + 4, rd16(r, V_CONTEST_X));
    wr16(r, VISUAL_CRTC_R12 + 6, y);
}

/*
 * A step of the contest screen: the animation's next image, the scroll
 * moved 16 points until it reaches $FF40 (images 0 to 3 by turns
 * meanwhile), then image 4 or 5 according to the page.
 */
static void contest_step(v2r_ctx *r)
{
    contest_picture(r);
    if (rd16(r, V_CONTEST_X) == 0xFF40) {
        wr16(r, V_CONTEST_FRAME, (int16_t)rd16(r, V_CONTEST_PAGE) >= 0 ? 4 : 5);
        return;
    }
    wr16(r, V_CONTEST_X, (uint16_t)(rd16(r, V_CONTEST_X) + 0x10u));
    wr16(r, V_CONTEST_FRAME, (uint16_t)(rd16(r, V_CONTEST_FRAME) + 1u));
    if (rd16(r, V_CONTEST_FRAME) == 4) {
        wr16(r, V_CONTEST_FRAME, 0);
    }
}

/* The frame interrupt of the cast's start: the BG scrolled towards (0, 0), x by 2 points a
 * frame, y by 6/16. The registers are kept. */
static void bg_scroll_interrupt(v2r_ctx *r)
{
    uint16_t x;
    uint16_t y;

    if (rd16(r, V_BG_X) != 0) {
        wr16(r, V_BG_X, (uint16_t)(rd16(r, V_BG_X) - 0x20u));
    }
    if (rd16(r, V_BG_Y) != 0) {
        wr16(r, V_BG_Y, (uint16_t)(rd16(r, V_BG_Y) - 6u));
    }
    y = (uint16_t)(rd16(r, V_BG_Y) >> 4);
    x = (uint16_t)(rd16(r, V_BG_X) >> 4);
    wr16(r, VISUAL_BG0_X, x);
    wr16(r, VISUAL_BG0_X + 2, y);
    wr16(r, VISUAL_BG0_X + 4, x);
    wr16(r, VISUAL_BG0_X + 6, y);
}

/* ---------------------------------------------------------------------------------------------
 * The scenes
 */

/*
 * A scene's callback that copies a rectangle: frame D0.b of the table at A6
 * (16 bytes a frame: where it is kept, its place from A2, its width in
 * points and its height in lines) copied at the next frame. The registers
 * are kept.
 */
static void scene_copy(v2r_ctx *r)
{
    const uint32_t frame_at =
        v2r_a(r, 6) + (uint32_t)(int32_t)(int16_t)(uint16_t)(((uint16_t)v2r_d(r, 0) & 0xFFu) << 4);
    uint32_t to = v2r_a(r, 2) + rd32(r, frame_at + 4);
    uint32_t from = rd32(r, frame_at);
    const uint16_t width = (uint16_t)(rd32(r, frame_at + 8) - 1u);
    uint16_t lines = (uint16_t)(rd32(r, frame_at + 12) - 1u);

    frame(r);
    do {
        for (uint32_t i = 0; i <= width; ++i) {
            wr16(r, to + 2u * i, rd16(r, from + 2u * i));
        }
        to += LINE;
        from += LINE;
    } while (lines-- != 0);
}

/*
 * A scene's callback that draws an image at the next frame: D0.b below $14
 * at its own place, from $14 on at A2 + $DCF0 (the mouth's frames of the
 * scenes that speak).
 */
static void scene_mouth(v2r_ctx *r)
{
    const uint32_t a2 = v2r_a(r, 2);

    v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) & 0xFFu));
    if ((uint16_t)v2r_d(r, 0) < 0x14) {
        v2r_set_d(r, 1, 0);
        frame(r);
        visual_decode_image(r);
        return;
    }
    v2r_set_a(r, 2, a2 + 0xDCF0u);
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    frame(r);
    visual_decode_image(r);
    v2r_set_a(r, 2, a2);
}

/*
 * A step of a scene: three frames; when the mouth moves, its open and shut
 * images drawn by turns after the first.
 */
static void scene_step(v2r_ctx *r)
{
    if ((int16_t)rd16(r, V_MOUTH_MOVES) >= 0) {
        frames(r, 1);
    } else {
        const uint16_t shut = (uint16_t)~rd16(r, V_MOUTH_TOGGLE);

        wr16(r, V_MOUTH_TOGGLE, shut);
        v2r_set_d16(r, 0, rd16(r, (int16_t)shut >= 0 ? V_MOUTH_CLOSED : V_MOUTH_OPEN));
        v2r_set_d(r, 1, 0);
        frame(r);
        visual_decode_image(r);
    }
    frames(r, 2);
}

/* The scene's callback at A5. */
static void scene_callback(v2r_ctx *r)
{
    const uint32_t callback = v2r_a(r, 5);

    if (callback == SCENE_CALLBACK_COPY) {
        scene_copy(r);
    } else if (callback == SCENE_CALLBACK_MOUTH) {
        scene_mouth(r);
    } else {
        v2r_call(r, callback);
    }
}

/*
 * The next scene of the script (V_SCENE_SCRIPT): D0.w its number, D1.w
 * negative when the mouth moves, D2.w and D3.w the mouth's images, D4.w and
 * D5.w the place on the screen (x and y) its images are drawn from, A0 the
 * set of images, A5 its callback. The script is a list of pairs of words, an
 * instant (in steps) and a command; each command is run when its instant
 * comes, the steps go on between them. The script is left after the command
 * $8F.
 */
static void run_scene(v2r_ctx *r, uint32_t callback)
{
    uint32_t offset;

    v2r_set_a(r, 5, callback);
    wr32(r, V_SCENE_IMAGES, v2r_a(r, 0));
    v2r_set_a(r, 1, rd32(r, V_SCENE_SCRIPT));
    wr16(r, V_SCENE_NUMBER, (uint16_t)v2r_d(r, 0));
    wr16(r, V_MOUTH_TOGGLE, 0);
    wr16(r, V_MOUTH_MOVES, (uint16_t)v2r_d(r, 1));
    wr16(r, V_MOUTH_OPEN, (uint16_t)v2r_d(r, 2));
    wr16(r, V_MOUTH_CLOSED, (uint16_t)v2r_d(r, 3));
    v2r_set_d(r, 4, (v2r_d(r, 4) & 0xFFFFu) << 1);
    offset = (uint32_t)(uint16_t)v2r_d(r, 5) * LINE + v2r_d(r, 4);
    v2r_set_d(r, 5, offset);
    v2r_set_a(r, 2, GVRAM + offset);
    v2r_set_d(r, 7, 0);
    for (;;) {
        const uint32_t at = v2r_a(r, 1);
        uint16_t command;
        uint32_t entry;

        if (rd16(r, at) != (uint16_t)v2r_d(r, 7)) {
            subtitle_step(r, (uint16_t)v2r_d(r, 7), rd16(r, V_SCENE_NUMBER));
            scene_step(r);
            v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
            continue;
        }
        command = rd16(r, at + 2);
        v2r_set_a(r, 1, at + 4);
        v2r_set_d16(r, 0, command);
        if ((int8_t)(uint8_t)command >= 0) {
            scene_callback(r);
            continue;
        }
        v2r_set_d16(r, 0, (uint16_t)((command & 0x7Fu) << 2));
        entry = rd32(r, SCENE_COMMANDS + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0));
        v2r_set_a(r, 3, entry);
        switch (entry) {
        case COMMAND_VOICE:
            sound(r, (uint16_t)(rd16(r, V_SCENE_NUMBER) + 0x300u), 1);
            break;
        case COMMAND_FADE:
            sound_command(r, 0xFFFFFFF5u, 6);
            break;
        case COMMAND_MOUTH_OFF:
            wr16(r, V_MOUTH_MOVES, 0);
            break;
        case COMMAND_MOUTH_ON:
            wr16(r, V_MOUTH_MOVES, 0xFFFF);
            break;
        case COMMAND_END:
            wr32(r, V_SCENE_SCRIPT, v2r_a(r, 1));
            return;
        default: /* $84-$8E: nothing */
            break;
        }
    }
}

/* The scene, its callback the rectangles' copy. */
static void run_scene_copied(v2r_ctx *r)
{
    run_scene(r, SCENE_CALLBACK_COPY);
}

/* The scene, its callback the images drawn. */
static void run_scene_drawn(v2r_ctx *r)
{
    run_scene(r, SCENE_CALLBACK_MOUTH);
}

/* A scene of rectangles from the table at A6, drawn from line y of page 0. */
static void scene_copied(v2r_ctx *r, uint32_t number, uint16_t y)
{
    v2r_set_d(r, 0, number);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 4, 0);
    v2r_set_d16(r, 5, y);
    run_scene_copied(r);
}

/* A scene of images of the set at (images), the mouth still, drawn from line y of page 0. */
static void scene_drawn(v2r_ctx *r, uint32_t number, uint16_t y, uint32_t images)
{
    v2r_set_d(r, 0, number);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 4, 0);
    v2r_set_d16(r, 5, y);
    v2r_set_a(r, 0, rd32(r, images));
    run_scene_drawn(r);
}

/* A scene that speaks: the mouth's images open and shut by turns, drawn from line $100. */
static void scene_spoken(v2r_ctx *r, uint32_t number, uint32_t open, uint32_t shut)
{
    v2r_set_d(r, 0, number);
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    v2r_set_d(r, 2, open);
    v2r_set_d(r, 3, shut);
    v2r_set_d16(r, 4, 0);
    v2r_set_d16(r, 5, 0x100);
    v2r_set_a(r, 0, rd32(r, V_IMAGES));
    run_scene_drawn(r);
}

/* ---------------------------------------------------------------------------------------------
 * The overlay's body
 */

/* The handlers the ending puts on NMI and TRAP #8 to #14 (those of overlays.c). */
static const uint32_t k_vectors[8] = {0x7C, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0, 0xB4, 0xB8};
static const uint32_t k_handlers[8] = {0x009AB4, 0x009ABE, 0x009AC0, 0x009AC2,
                                       0x009ACC, 0x009ACE, 0x009AD0, 0x009AD2};

/* Graphic VRAM cleared from GVRAM, count + 1 times `longs` longs. */
static void graphics_cleared(v2r_ctx *r, uint32_t from, uint32_t count, unsigned longs)
{
    for (uint32_t i = 0; i <= count; ++i) {
        for (unsigned k = 0; k < longs; ++k) {
            wr32(r, from, 0);
            from += 4;
        }
    }
}

/*
 * The screen of the ending: VAL1's vectors kept and the ending's handlers
 * put, the cursor and the frame interrupt off, VAL1's video controller kept,
 * the palettes cleared, 512 x 512 in 256 colours at 31 kHz, the BG and
 * sprites, two patterns (empty and full), the graphic VRAM cleared.
 */
static void ending_screen(v2r_ctx *r)
{
    static const uint16_t k_crtc[][2] = {{0x02, 9},    {0x04, 0x11}, {0x06, 0x51},  {0x08, 0x237},
                                         {0x0A, 5},    {0x0C, 0x28}, {0x0E, 0x228}, {0x00, 0x5B},
                                         {0x10, 0x1B}, {0x12, 0x88}};

    wr32(r, V_WORK, SOUND_SONGS);
    for (unsigned i = 0; i < 8; ++i) {
        wr32(r, V_VECTORS_SAVED + 4u * i, rd32(r, k_vectors[i]));
    }
    for (unsigned i = 0; i < 8; ++i) {
        wr32(r, k_vectors[i], k_handlers[i]);
    }
    v2r_iocs(r, IOCS_B_CUROFF);
    frame_interrupt_off(r);
    wr16(r, V_CLEARED, 0);
    frame(r);
    wr16(r, V_VIDEO_SAVED, rd16(r, VC_R0));
    wr16(r, V_VIDEO_SAVED + 2, rd16(r, VC_R1));
    wr16(r, V_VIDEO_SAVED + 4, rd16(r, VC_R2));
    for (unsigned i = 0; i < 0x200; ++i) {
        wr16(r, PALETTE + 2u * i, 0);
    }
    wr16(r, VC_R0, 1);
    wr16(r, VC_R1, 0x9E4);
    or16(r, VC_R2, 0x4F);
    and16(r, VC_R2, 0xFFDF);
    wr16(r, CRTC_R20, 0x111);
    for (unsigned i = 0; i < sizeof k_crtc / sizeof k_crtc[0]; ++i) {
        wr16(r, CRTC + k_crtc[i][0], k_crtc[i][1]);
    }
    for (unsigned i = 0; i < 10; ++i) { /* R10 to R19: the scrolls */
        wr16(r, CRTC + 0x14u + 2u * i, 0);
    }
    v2r_set_d(r, 7, 0xFFFF);
    scroll_bg(r, 0, 0);
    wr16(r, BG_CONTROL, 0x12);
    wr16(r, 0xEB080A, 0xFF);
    wr16(r, 0xEB080C, 0x15);
    wr16(r, 0xEB080E, 0x28);
    wr16(r, 0xEB0810, 0x11);
    for (unsigned i = 0; i < 4u * SPRITE_COUNT; ++i) {
        wr16(r, SPRITES + 2u * i, 0);
    }
    for (unsigned i = 0; i < 0x40; ++i) {
        wr16(r, PCG + 2u * i, 0);
    }
    for (unsigned i = 0; i < 0x40; ++i) {
        wr16(r, PCG + 0x80u + 2u * i, 0xFFFF);
    }
    v2r_set_d(r, 0, 0xFFFF);
    v2r_set_a(r, 0, SPRITE_PALETTE_1);
    wr16(r, SPRITE_PALETTE_1, 0);
    wr16(r, SPRITE_PALETTE_1 + 0x1E, 1);
    visual_clear_graphics(r);
}

/* The ending's files read: its script, its palettes, the first pictures and their animation
 * frames, Yuko's pictures (unpacked), the second pictures (kept packed). */
static void ending_files(v2r_ctx *r)
{
    static const struct {
        uint8_t image;
        uint32_t to;
    } k_frames[] = {{1, 0xC00280}, {2, 0xC08280}, {4, 0xC10280}, {5, 0xC18280},
                    {7, 0xC002E4}, {8, 0xC102E4}, {9, 0xC00370}, {0xA, 0xC10370}};

    v2r_call(r, LZSS_WINDOW);
    /* The stack is moved to $100000 here (LEA $100000,SP): a rewrite keeps the runtime's. */
    sound_files(r);
    sound_command(r, 0xFFFFFFF4u, 0);
    wr16(r, DRIVE, 1);
    v2r_set_a(r, 0, NAME_SCRIPT);
    v2r_set_a(r, 1, SCRIPT);
    wr32(r, V_SCENE_SCRIPT, SCRIPT);
    read_file(r);
    v2r_set_a(r, 0, NAME_PALETTES);
    v2r_set_a(r, 1, TEXT_VRAM);
    read_file(r);
    v2r_set_a(r, 2, PALETTES);
    lzss_unpack(r, &v2_lzss_ending);
    /* E_1: read to text VRAM, unpacked after it. */
    v2r_set_a(r, 0, NAME_PICTURES_1);
    v2r_set_a(r, 1, TEXT_VRAM);
    v2r_call(r, FILE_SIZE);
    v2r_set_a(r, 2, v2r_a(r, 1) + v2r_d(r, 0));
    wr32(r, V_IMAGES, v2r_a(r, 2));
    read_file(r);
    v2r_set_a(r, 1, TEXT_VRAM);
    lzss_unpack(r, &v2_lzss_ending);
    decode(r, V_IMAGES, 0xC00000, 0, 0);
    decode(r, V_IMAGES, 0xC40000, 0xB, 0);
    decode(r, V_IMAGES, 0xC80000, 3, 0);
    decode(r, V_IMAGES, 0xCC0000, 6, 0);
    v2r_set_a(r, 6, FRAMES_TABLE);
    for (unsigned i = 0; i < sizeof k_frames / sizeof k_frames[0]; ++i) {
        visual_decode_frame(r, V_IMAGES, k_frames[i].image, k_frames[i].to);
    }
    /* E_YUKO: likewise (A1 as the reader left it). */
    v2r_set_a(r, 0, NAME_YUKO);
    v2r_set_a(r, 1, TEXT_VRAM);
    v2r_call(r, FILE_SIZE);
    v2r_set_a(r, 2, v2r_a(r, 1) + v2r_d(r, 0));
    wr32(r, V_IMAGES, v2r_a(r, 2));
    read_file(r);
    lzss_unpack(r, &v2_lzss_ending);
    music(r, 0);
    /* E_2: read to text VRAM, unpacked later. */
    v2r_set_a(r, 0, NAME_PICTURES_2);
    v2r_set_a(r, 1, TEXT_VRAM);
    v2r_call(r, FILE_SIZE);
    read_file(r);
}

/* 65 steps of a fade (D7 from $40 down): a mix, a frame, the palette shown at the next. */
static void fade_by_frame(v2r_ctx *r)
{
    v2r_set_d(r, 7, 0x40);
    do {
        fade_mix(r);
        frame(r);
        fade_show(r);
    } while (dbra(r, 7));
}

/* 65 steps of a fade, three frames more between two. */
static void fade_slowly(v2r_ctx *r)
{
    do {
        fade_mix(r);
        frames(r, 3);
        fade_show(r);
    } while (dbra(r, 7));
}

/* The first part: the picture scrolled up, then the scenes of rectangles on pages 0-1 and
 * 2-3. */
static void ending_part_1(v2r_ctx *r)
{
    frames(r, 1);
    and16(r, VC_R2, 0xFFF0);
    and16(r, BG_CONTROL, 0xFDF6);
    box(r, 0x14, 0xA);
    scroll_bg(r, 0xFFA0, 0xFFE0);
    or16(r, BG_CONTROL, 0x209);
    palette(r, 0);
    v2r_set_d16(r, 0, 0xFFA0);
    v2r_set_d16(r, 1, 0x38);
    scroll_01(r, 0xFFA0, 0x38);
    frame(r);
    or16(r, VC_R2, 3);
    frames(r, 0x1B);
    do {
        frames(r, 3);
        scroll_01(r, (uint16_t)v2r_d(r, 0), (uint16_t)v2r_d(r, 1));
        v2r_set_d16(r, 1, (uint16_t)(v2r_d(r, 1) - 1u));
    } while ((uint16_t)v2r_d(r, 1) != 0xFFE1);
    v2r_set_a(r, 6, FRAMES_TABLE);
    for (uint32_t n = 0; n <= 4; ++n) {
        scene_copied(r, n, 0);
    }
    frames(r, 1);
    and16(r, VC_R2, 0xFFFC);
    scroll_23(r, 0xFFA0, 0xFFE0);
    palette(r, 1);
    or16(r, VC_R2, 0xC);
    v2r_set_a(r, 6, FRAMES_TABLE + 0x20);
    for (uint32_t n = 5; n <= 7; ++n) {
        scene_copied(r, n, 0x200);
    }
    frames(r, 1);
    scroll_23(r, 0xFFC0, 0xE0);
    scroll_bg(r, 0xFFC0, 0xFFE0);
    palette(r, 2);
    box(r, 0x17, 0xC);
    v2r_set_a(r, 6, FRAMES_TABLE + 0x40);
    scene_copied(r, 8, 0x300);
    frames(r, 1);
    scroll_23(r, 0xFFA0, 0xFFE0);
    scroll_bg(r, 0xFFA0, 0xFFE0);
    palette(r, 1);
    box(r, 0x14, 0xA);
    v2r_set_a(r, 6, FRAMES_TABLE + 0x20);
    scene_copied(r, 9, 0x200);
    scene_copied(r, 0xA, 0x200);
}

/*
 * Page 1 scrolled up from line $80 to $E0, two frames a line, rectangles of
 * page 3 copied onto it as the list of steps says (a step: frames to wait,
 * the rectangle), two sounds on the way.
 */
static void ending_rising(v2r_ctx *r)
{
    graphics_cleared(r, 0xC20000, 0x1FFF, 4);
    v2r_set_d(r, 0, 0);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, 0xC40000);
    frames(r, 1);
    or16(r, VC_R2, 0xF);
    scroll_01(r, 0xFFC0, 0x80);
    scroll_23(r, 0xFFC0, 0xE0);
    scroll_bg(r, 0xFFC0, 0xFFE6);
    palette(r, 2);
    box(r, 0x17, 0xB);
    v2r_set_a(r, 6, FRAMES_TABLE + 0x40);
    v2r_set_a(r, 5, ANIMATION_STEPS);
    sound(r, 0x30B, 1);
    wr16(r, V_SCROLL_Y, 0x80);
    v2r_set_d(r, 7, 0);
    do {
        if (rd16(r, V_SCROLL_Y) == 0xB0) {
            sound(r, 0x30C, 1);
        }
        frames(r, 2);
        wr16(r, VISUAL_CRTC_R12, 0xFFC0);
        wr16(r, VISUAL_CRTC_R12 + 2, rd16(r, V_SCROLL_Y));
        wr16(r, VISUAL_CRTC_R12 + 4, 0xFFC0);
        wr16(r, VISUAL_CRTC_R12 + 6, rd16(r, V_SCROLL_Y));
        v2r_set_d8(r, 7, (uint8_t)(v2r_d(r, 7) - 1u));
        if ((int8_t)(uint8_t)v2r_d(r, 7) >= 0) {
            frame(r);
        } else {
            const uint32_t a5 = v2r_a(r, 5);
            uint32_t frame_at;
            uint32_t from;
            uint32_t to;
            uint16_t lines;
            uint16_t width;

            v2r_set_d8(r, 7, v2r_rd8(r, a5));
            v2r_set_d(r, 1, (uint32_t)v2r_rd8(r, a5 + 1) << 4);
            v2r_set_a(r, 5, a5 + 2);
            frame_at = v2r_a(r, 6) + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 1);
            from = rd32(r, frame_at);
            v2r_set_d(r, 0, rd32(r, frame_at + 4));
            v2r_set_d(r, 2, rd32(r, frame_at + 8) - 1u);
            v2r_set_d(r, 3, rd32(r, frame_at + 12) - 1u);
            to = 0xCC0000u + v2r_d(r, 0);
            width = (uint16_t)v2r_d(r, 2);
            lines = (uint16_t)v2r_d(r, 3);
            do {
                for (uint32_t i = 0; i <= width; ++i) {
                    wr16(r, to + 2u * i, rd16(r, from + 2u * i));
                }
                to += LINE;
                from += LINE;
            } while (lines-- != 0);
            v2r_set_d(r, 1, (v2r_d(r, 2) & 0xFFFF0000u) | 0xFFFFu);
            v2r_set_d16(r, 3, 0xFFFF);
            v2r_set_a(r, 0, to);
            v2r_set_a(r, 1, to - LINE + 2u * ((uint32_t)width + 1u));
            v2r_set_a(r, 2, from);
            v2r_set_a(r, 3, from - LINE + 2u * ((uint32_t)width + 1u));
        }
        wr16(r, V_SCROLL_Y, (uint16_t)(rd16(r, V_SCROLL_Y) + 1u));
    } while (rd16(r, V_SCROLL_Y) != 0xE1);
    for (uint32_t n = 0xD; n <= 0xF; ++n) {
        scene_copied(r, n, 0x300);
    }
    scroll_bg(r, 0xFFC0, 0xFFE4);
    v2r_set_d(r, 0, 2);
    fade_split_palette_to(r);
    v2r_set_d(r, 0, 0x1F);
    v2r_set_d(r, 1, 0x1F);
    v2r_set_d(r, 2, 0x1F);
    fade_fill_from(r);
    fade_by_frame(r);
}

/* Yuko's first scene, then the second pictures on page 1 faded in while they scroll. */
static void ending_part_2(v2r_ctx *r)
{
    frames(r, 1);
    and16(r, VC_R2, 0xFFF0);
    decode(r, V_IMAGES, 0xC40000, 0, 0);
    frames(r, 1);
    or16(r, VC_R2, 3);
    scroll_01(r, 0xFFC0, 0xE0);
    scroll_bg(r, 0xFFC0, 0xFFE0);
    palette(r, 7);
    box(r, 0x17, 0xB);
    v2r_set_d(r, 0, 0x10);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 4, 0);
    v2r_set_d16(r, 5, 0x100);
    v2r_set_a(r, 0, rd32(r, V_IMAGES));
    run_scene_drawn(r);
    /* E_2 unpacked after the sound driver's songs. */
    v2r_set_a(r, 1, TEXT_VRAM);
    v2r_set_a(r, 2, rd32(r, V_WORK));
    lzss_unpack(r, &v2_lzss_ending);
    wr32(r, V_IMAGES_2, v2r_a(r, 2));
    decode(r, V_IMAGES_2, 0xC80000, 0, 0);
    music(r, 1);
    v2r_set_d(r, 0, 3);
    fade_split_palette_from(r);
    v2r_set_d(r, 0, 4);
    fade_split_palette_to(r);
    v2r_set_d16(r, 7, 0);
    fade_mix(r);
    wr16(r, V_SCROLL_X, 0xFFA0);
    wr16(r, V_SCROLL_Y, 0x38);
    frames(r, 1);
    and16(r, VC_R2, 0xFFF0);
    scroll_23(r, rd16(r, V_SCROLL_X), rd16(r, V_SCROLL_Y));
    scroll_bg(r, 0xFFA0, 0xFFE0);
    fade_show(r);
    box(r, 0x14, 0xA);
    frames(r, 1);
    or16(r, VC_R2, 0xC);
    frames(r, 0x1B);
    /* Up a line every two frames; the fade starts 32 lines on (a sound with it). */
    v2r_set_d16(r, 7, 0xFFE0);
    do {
        if ((int16_t)(uint16_t)v2r_d(r, 7) >= 0) {
            if ((uint16_t)v2r_d(r, 7) == 0) {
                sound(r, 0x311, 1);
            }
            fade_mix(r);
        }
        frames(r, 2);
        scroll_23(r, rd16(r, V_SCROLL_X), rd16(r, V_SCROLL_Y));
        /* The subtitles of a language: the next one at two of these steps. */
        if ((uint16_t)v2r_d(r, 7) == v2_ending_step(0) ||
            (uint16_t)v2r_d(r, 7) == v2_ending_step(1)) {
            subtitle_next(r);
        }
        fade_show(r);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
        wr16(r, V_SCROLL_Y, (uint16_t)(rd16(r, V_SCROLL_Y) - 1u));
    } while (rd16(r, V_SCROLL_Y) != 0xFFE1);
    do {
        fade_mix(r);
        frames(r, 2);
        fade_show(r);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0x41);
    sound(r, 0x312, 1);
    if (!subtitles_on()) {
        frames(r, 0xC8);
        return;
    }
    /* The subtitles of a language: the next one when so many frames are left. */
    for (uint16_t left = 0xC8; left != 0; --left) {
        frames(r, 1);
        if (left == v2_ending_countdown(0) || left == v2_ending_countdown(1)) {
            subtitle_next(r);
        }
    }
}

/* The scenes of the second pictures and Yuko's, faded to the colours of palette 5. */
static void ending_part_3(v2r_ctx *r)
{
    decode(r, V_IMAGES_2, 0xC00000, 1, 0);
    frames(r, 1);
    or16(r, VC_R2, 3);
    and16(r, VC_R2, 0xFFF3);
    scroll_01(r, 0xFFC0, 0xFFE0);
    scroll_bg(r, 0xFFC0, 0xFFE0);
    palette(r, 5);
    box(r, 0x17, 0xA);
    scene_drawn(r, 0x13, 0, V_IMAGES_2);
    scene_drawn(r, 0x14, 0, V_IMAGES_2);
    scene_drawn(r, 0x15, 0, V_IMAGES_2);
    v2r_set_d(r, 0, 5);
    fade_split_palette_to(r);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0x10);
    v2r_set_d(r, 2, 0x12);
    fade_fill_from(r);
    v2r_set_d(r, 7, 0x40);
    fade_slowly(r);
    frames(r, 0x1E);
    decode(r, V_IMAGES, 0xC40000, 0xB, 0);
    frame(r);
    scroll_01(r, 0xFFC0, 0xE0);
    palette(r, 7);
    frames(r, 0x14);
    scene_spoken(r, 0x16, 0xB, 0xC);
    /* E_3: read after the songs, unpacked after itself. */
    v2r_set_a(r, 0, NAME_PICTURES_3);
    v2r_set_a(r, 1, rd32(r, V_WORK));
    v2r_call(r, FILE_SIZE);
    v2r_set_a(r, 2, v2r_a(r, 1) + v2r_d(r, 0));
    wr32(r, V_IMAGES_2, v2r_a(r, 2));
    read_file(r);
    lzss_unpack(r, &v2_lzss_ending);
    decode(r, V_IMAGES_2, 0xC00000, 0, 0);
    frames(r, 1);
    scroll_01(r, 0xFFC0, 0xFFE0);
    v2r_set_d(r, 0, 6);
    fade_split_palette_from(r);
    v2r_set_d(r, 0, 0x1F);
    v2r_set_d(r, 1, 0x1F);
    v2r_set_d(r, 2, 0x1F);
    fade_fill_to(r);
    v2r_set_d(r, 7, 0x40);
    fade_mix(r);
    fade_show(r);
    fade_slowly(r);
}

/* Yuko's picture on page 0 or the third pictures', by turns. */
static void yuko_shown(v2r_ctx *r, uint32_t image)
{
    decode(r, V_IMAGES, 0xC40000, image, 0);
    frame(r);
    scroll_01(r, 0xFFC0, 0xE0);
    palette(r, 7);
}

static void pictures_shown(v2r_ctx *r)
{
    frame(r);
    scroll_01(r, 0xFFC0, 0xFFE0);
    palette(r, 6);
}

/*
 * Page 1 copied onto page 0 in eight passes, a column of every eighth word
 * from each side at a time (even lines from the left, odd lines from the
 * right), three frames before each pass.
 */
static void blinds(v2r_ctx *r)
{
    const uint32_t from = 0xC40000;
    const uint32_t to = GVRAM;

    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    v2r_set_d(r, 7, 0);
    v2r_set_d(r, 6, 0xE);
    do {
        const int16_t left = (int16_t)(uint16_t)v2r_d(r, 7);
        const int16_t right = (int16_t)(uint16_t)v2r_d(r, 6);
        uint32_t a2 = from + (uint32_t)(int32_t)left;
        uint32_t a3 = to + (uint32_t)(int32_t)left;
        uint32_t a4 = from + (uint32_t)(int32_t)right + LINE;
        uint32_t a5 = to + (uint32_t)(int32_t)right + LINE;

        v2r_set_d16(r, 0, 0x4F);
        frames(r, 3);
        do {
            for (uint32_t d1 = 0; d1 != 0x300; d1 += 0x10) {
                wr16(r, a3 + d1, rd16(r, a2 + d1));
                wr16(r, a5 + d1, rd16(r, a4 + d1));
            }
            v2r_set_d(r, 1, 0x300);
            a2 += 0x800;
            a3 += 0x800;
            a4 += 0x800;
            a5 += 0x800;
        } while (dbra(r, 0));
        v2r_set_a(r, 2, a2);
        v2r_set_a(r, 3, a3);
        v2r_set_a(r, 4, a4);
        v2r_set_a(r, 5, a5);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 2u));
        v2r_set_d16(r, 6, (uint16_t)(v2r_d(r, 6) - 2u));
    } while ((int16_t)(uint16_t)v2r_d(r, 6) >= 0);
}

/* The third pictures' scenes and Yuko's by turns, the blinds, the last scenes, the fade to
 * black with Yuko's two images flashing. */
static void ending_part_4(v2r_ctx *r)
{
    scene_drawn(r, 0x17, 0, V_IMAGES_2);
    scene_drawn(r, 0x18, 0, V_IMAGES_2);
    scene_drawn(r, 0x19, 0, V_IMAGES_2);
    yuko_shown(r, 1);
    scene_spoken(r, 0x1A, 0xF, 0x10);
    pictures_shown(r);
    scene_drawn(r, 0x1B, 0, V_IMAGES_2);
    scene_drawn(r, 0x1C, 0, V_IMAGES_2);
    frame(r);
    scroll_01(r, 0xFFC0, 0xE0);
    palette(r, 7);
    scene_spoken(r, 0x1D, 0xF, 0x10);
    pictures_shown(r);
    decode(r, V_IMAGES_2, 0xC40000, 7, 0);
    blinds(r);
    sound(r, 0x31E, 1);
    frames(r, 0x5A);
    for (uint32_t n = 0x1F; n <= 0x22; ++n) {
        scene_drawn(r, n, 0, V_IMAGES_2);
    }
    yuko_shown(r, 2);
    scene_spoken(r, 0x23, 0xD, 0xE);
    sound_command(r, 0xFFFFFFF4u, 0xFFFFFFFFu);
    scene_spoken(r, 0x24, 0xD, 0xE);
    v2r_set_d(r, 0, 7);
    fade_split_palette_to(r);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0);
    fade_fill_from(r);
    v2r_set_d(r, 7, 0x40);
    do {
        uint16_t flash;

        fade_mix(r);
        frame(r);
        fade_show(r);
        flash = (uint16_t)~rd16(r, V_FLASH);
        wr16(r, V_FLASH, flash);
        frame(r);
        decode(r, V_IMAGES, 0xC40000, flash != 0 ? 0xD : 0xE, 0);
    } while (dbra(r, 7));
}

/*
 * The cast: E_END read and unpacked into text VRAM, a picture on page 1, a
 * scrolling picture drawn in steps on page 0, the BG scrolled into place by
 * the frame interrupt meanwhile; then the pages of the cast, four lines
 * every 15 steps, while the music plays; the last fade starts when the
 * music reaches its pattern $44, and the cast ends with the music.
 */
static void ending_cast(v2r_ctx *r)
{
    v2r_set_a(r, 0, NAME_END);
    v2r_set_a(r, 1, rd32(r, V_WORK));
    read_file(r);
    v2r_set_a(r, 2, TEXT_VRAM);
    wr32(r, V_IMAGES, TEXT_VRAM);
    lzss_unpack(r, &v2_lzss_ending);
    frame(r);
    and16(r, VC_R2, 0xFFF0);
    or16(r, BG_CONTROL, 0x209);
    scroll_23(r, 0, 0);
    scroll_bg(r, 0, 0x87);
    box(r, 0x20, 0x10);
    graphics_cleared(r, GVRAM, 0x7FFF, 8);
    v2r_set_d(r, 0, 0);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, 0xD00000);
    palette(r, 8);
    decode(r, V_IMAGES, 0xC80000, 0, 0);
    wr16(r, TEXT_PALETTE, 0);
    wr16(r, TEXT_PALETTE + 2, 0xFFFE);
    wr16(r, TEXT_PALETTE + 4, 0x1FE);
    wr16(r, TEXT_PALETTE + 6, 0);
    music(r, 2);
    frame(r);
    or16(r, VC_R2, 3);
    scroll_01(r, 0, 0);
    wr16(r, V_SCROLL_Y, 0);
    wr16(r, V_SCROLL_X, 0xFEE0);
    wr16(r, V_PICTURE, 1);
    /* The scrolling picture's first twelve images, 24 points apart. */
    do {
        picture_drawn(r);
        frames(r, 7);
        scroll_01_at(r, (uint16_t)v2r_d(r, 0));
        wr16(r, V_SCROLL_X, (uint16_t)(rd16(r, V_SCROLL_X) + 0x18u));
        wr16(r, V_PICTURE, (uint16_t)(rd16(r, V_PICTURE) + 1u));
    } while (rd16(r, V_PICTURE) != 0xD);
    wr16(r, V_SCROLL_X, (uint16_t)(rd16(r, V_SCROLL_X) - 0xCu));
    wr16(r, V_BG_X, 0x1200);
    wr16(r, V_BG_Y, 0x870);
    frame_interrupt_off(r);
    v2r_set_a(r, 1, 0x009AE0);
    v2r_set_d16(r, 1, 1);
    v2r_iocs(r, IOCS_VDISPST);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_SCROLL_Y) - 0x20u));
    v2r_set_d16(r, 1, (uint16_t)(rd16(r, V_BG_Y) >> 4));
    v2r_set_d16(r, 2, (uint16_t)(rd16(r, V_BG_X) >> 4));
    frame(r);
    scroll_01_at(r, (uint16_t)v2r_d(r, 0));
    or16(r, VC_R2, 0xC);
    scroll_bg(r, (uint16_t)v2r_d(r, 2), (uint16_t)v2r_d(r, 1));
    /* A rectangle of pages 0 and 1 made colour 0 (the low byte of 36 words of 106 lines). */
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0x69);
    for (uint32_t line = 0; line < 0x6A; ++line) {
        for (uint32_t w = 0; w < 36; ++w) {
            v2r_wr8(r, 0xC00175u + line * LINE + 2u * w, 0);
        }
        for (uint32_t w = 0; w < 36; ++w) {
            v2r_wr8(r, 0xC40175u + line * LINE + 2u * w, 0);
        }
    }
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, 0xC00174u + 0x6Au * LINE);
    v2r_set_a(r, 1, 0xC40174u + 0x6Au * LINE);
    wr16(r, V_PICTURE, 0xD);
    /* Until the frame interrupt has brought the BG into place. */
    do {
        picture_step(r);
    } while (rd16(r, V_BG_Y) != 0);
    frame_interrupt_off(r);
    text_reset(r);
    wr32(r, V_CAST_AT, v2_ending_credits() != 0 ? v2_ending_credits() : CAST);
    v2r_set_d(r, 0, 8);
    fade_split_palette_to(r);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0);
    fade_fill_from(r);
    wr16(r, V_FADE_ASKED, 0);
    wr16(r, V_PATTERN_41, 0);
    wr16(r, V_CAST_WAIT, 0);
    wr16(r, V_FADE_STEP, 0x40);
    for (;;) {
        wr16(r, V_CAST_WAIT, (uint16_t)(rd16(r, V_CAST_WAIT) - 1u));
        if ((int16_t)rd16(r, V_CAST_WAIT) < 0) {
            const uint32_t page = rd32(r, V_CAST_AT);

            v2r_set_d(r, 0, page);
            if ((int32_t)page >= 0) {
                v2r_set_a(r, 0, page);
                frame(r);
                text_reset(r);
                for (uint32_t line = 0xB; line <= 0xE; ++line) {
                    v2r_set_d(r, 1, line);
                    text_line(r);
                }
                wr32(r, V_CAST_AT, rd16(r, v2r_a(r, 0)) == 0xFFFF ? 0xFFFFFFFFu : v2r_a(r, 0));
            }
            wr16(r, V_CAST_WAIT, 0xE);
        }
        picture_step(r);
        if ((int16_t)rd16(r, V_FADE_ASKED) < 0) {
            if (rd16(r, V_FADE_STEP) == 0x3F) {
                text_reset(r);
            }
            wr16(r, V_FADE_STEP, (uint16_t)(rd16(r, V_FADE_STEP) - 1u));
            if ((int16_t)rd16(r, V_FADE_STEP) < 0) {
                wr16(r, V_FADE_STEP, 0);
            }
        }
        v2r_set_d16(r, 7, rd16(r, V_FADE_STEP));
        fade_mix(r);
        frame(r);
        fade_show(r);
        v2r_call(r, PATTERN_READ);
        if ((uint16_t)v2r_d(r, 0) == 0) {
            break;
        }
        if ((uint16_t)v2r_d(r, 0) == 0x44) {
            wr16(r, V_FADE_ASKED, 0xFFFF);
        }
        if ((uint16_t)v2r_d(r, 0) == 0x41 && (int16_t)rd16(r, V_PATTERN_41) >= 0) {
            wr16(r, V_PATTERN_41, 0xFFFF);
        }
    }
}

/*
 * The contest screen: E_ZAN unpacked into text VRAM, its palette shown, its
 * first image on page 2, then for ever its animation and the ticker, a step
 * every 19 frames (a character of the ticker each step, a pause of 40 steps
 * at its marks; the text from its start again after $8197).
 */
static void ending_contest(v2r_ctx *r)
{
    uint32_t ticker = TICKER_TEXT;

    frame(r);
    and16(r, VC_R2, 0xFFF0);
    and16(r, BG_CONTROL, 0xFDF6);
    v2r_set_a(r, 0, NAME_LAST);
    v2r_set_a(r, 1, rd32(r, V_WORK));
    v2r_set_a(r, 2, TEXT_VRAM);
    read_file(r);
    lzss_unpack(r, &v2_lzss_ending);
    graphics_cleared(r, GVRAM, 0x7FFF, 4);
    v2r_set_d16(r, 0, 0xFFFF);
    for (unsigned i = 0; i < 0x100; ++i) {
        wr16(r, PALETTE + 2u * i, rd16(r, TEXT_VRAM + 2u * i));
    }
    v2r_set_a(r, 0, TEXT_VRAM + 0x200);
    v2r_set_a(r, 1, PALETTE + 0x200);
    wr32(r, V_IMAGES, TEXT_VRAM + 0x200);
    sprites_cleared(r);
    decode(r, V_IMAGES, 0xC80000, 0, 0);
    scroll_01(r, 0, 0);
    scroll_23(r, 0, 0);
    frame(r);
    or16(r, VC_R2, 0xF);
    wr16(r, V_TICKER_WAIT, 0);
    wr16(r, V_CONTEST_FRAME, 0);
    wr16(r, V_CONTEST_PAGE, 0);
    wr16(r, V_CONTEST_X, 0xFE80);
    v2r_set_a(r, 4, TICKER_TEXT);
    music(r, 3);
    /* A language's ticker: half-width, the translation's own; full-width, in place of the text. */
    if (v2_ending_contest_half_width()) {
        visual_language_ticker(r, v2_ending_contest(), TICKER_TEXT, CONTEST_STEP);
        return;
    }
    if (v2_ending_contest() != 0) {
        ticker = v2_ending_contest();
        v2r_set_a(r, 4, ticker);
    }
    for (;;) {
        uint32_t a4;

        frames(r, 0x13);
        contest_step(r);
        wr16(r, V_TICKER_WAIT, (uint16_t)(rd16(r, V_TICKER_WAIT) - 1u));
        if ((int16_t)rd16(r, V_TICKER_WAIT) >= 0) {
            continue;
        }
        a4 = v2r_a(r, 4);
        v2r_set_d16(r, 0, rd16(r, a4));
        v2r_set_a(r, 4, a4 + 2);
        if ((uint16_t)v2r_d(r, 0) == TICKER_LOOP) {
            v2r_set_d16(r, 0, rd16(r, ticker));
            v2r_set_a(r, 4, ticker + 2);
        }
        if ((uint16_t)v2r_d(r, 0) == TICKER_PAUSE) {
            wr16(r, V_TICKER_WAIT, 0x28);
            continue;
        }
        v2r_set_d(r, 3, 1);
        v2r_set_d(r, 4, 2);
        ticker_character(r);
        wr16(r, V_TICKER_WAIT, 0);
    }
}

/*
 * The overlay's body, from its start, called by VAL1 at $8000: the screen,
 * the files, the scenes, the cast, and the contest screen, which never ends
 * (the game is over: only a reset leaves it). It sets a screen mode (CRTC
 * R20) at once and never returns: it is never compared, and is written for
 * the time the rewrites run in place of the translated code.
 */
static void start(v2r_ctx *r)
{
    subtitles_begin(r);
    ending_screen(r);
    ending_files(r);
    ending_part_1(r);
    ending_rising(r);
    ending_part_2(r);
    ending_part_3(r);
    ending_part_4(r);
    ending_cast(r);
    ending_contest(r);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

enum {
    SCENE_BUDGET = 300000000, /* a whole scene, its images drawn at each step */
    FILES_BUDGET = 100000000  /* the sound driver's files read */
};

#define ROUTINE(entry, run) {"ENDING", entry, run, "ending_" #run, NULL, 0, false, 0, false, false}
#define BIG(entry, run, budget)                                                                    \
    {"ENDING", entry, run, "ending_" #run, NULL, 0, false, budget, false, false}
#define HANDLER(entry, run) {"ENDING", entry, run, "ending_" #run, NULL, 0, false, 0, true, false}
#define VISUAL(entry, run) {"ENDING", entry, run, "visual_" #run, NULL, 0, false, 0, false, false}
#define PUBLIC(entry, run) {"ENDING", entry, run, #run, NULL, 0, false, 0, false, false}

/*
 * The overlay's body (start) is attached with the usual budget: the
 * translated run is always cut short (it sets CRTC R20 and never returns),
 * so it costs one short run alone at the start of the ending and is counted
 * as skipped.
 */
const v2r_routine v2_ending_table[] = {
    ROUTINE(0x008000, start),
    ROUTINE(0x0098B0, contest_step),
    ROUTINE(0x0098F8, contest_picture),
    ROUTINE(0x0099C0, text_line),
    ROUTINE(0x0099EA, picture_step),
    ROUTINE(0x009A80, text_box),
    HANDLER(0x009AE0, bg_scroll_interrupt),
    PUBLIC(0x00ECD2, visual_decode_image),
    VISUAL(0x00F500, fade_split_palette_from),
    VISUAL(0x00F508, fade_split_palette_to),
    VISUAL(0x00F510, fade_fill_from),
    VISUAL(0x00F518, fade_fill_to),
    VISUAL(0x00F570, palette_set),
    VISUAL(0x00F580, fade_mix),
    VISUAL(0x00F5E2, fade_show),
    BIG(0x00F750, run_scene_copied, SCENE_BUDGET),
    BIG(0x00F758, run_scene_drawn, SCENE_BUDGET),
    ROUTINE(0x00F7BC, scene_step),
    ROUTINE(0x00F89C, scene_copy),
    ROUTINE(0x00F8F2, scene_mouth),
    ROUTINE(0x00F942, sprites_cleared),
    ROUTINE(0x00F982, ticker_character),
    ROUTINE(0x00FBE6, text_reset),
    ROUTINE(0x00FC4C, character),
    BIG(0x0112F0, sound_files, FILES_BUDGET),
    ROUTINE(0x011422, read_sized),
};

const size_t v2_ending_table_count = sizeof v2_ending_table / sizeof v2_ending_table[0];

/* The reader's tries until it works: each loops back to its first instruction. */
const v2r_routine v2_ending_probes[] = {
    ROUTINE(0x009BAC, read_tables),
    ROUTINE(0x009BBC, file_entry),
    ROUTINE(0x009BF0, read_file),
};

const size_t v2_ending_probes_count = sizeof v2_ending_probes / sizeof v2_ending_probes[0];
