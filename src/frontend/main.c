/*
 * Program entry point.
 *
 * Mounts the disk images, builds the emulated machine, its character ROM
 * image and its system software, boots the game and runs it in real time (one
 * emulated frame at the frame rate the CRTC is programmed for). The window
 * shows the picture drawn line by line by the video renderer; the sound of
 * each frame goes to the audio device (and to a WAV file on request).
 *
 * The keyboard and the gamepads are given to the game as the part of it under
 * way wants them (frontend/controls.h).
 *
 * Nothing is waited for that only stood for the machine's slowness: the disk
 * accesses and what the game loads take no time (instant loading, see
 * native/rewrite.h), the windows asking for a disk are left out, and frames
 * with nothing to see or hear run at full speed (frontend/blank.h).
 * valis2_dev --original-loading keeps the machine's times (the references).
 *
 * Yuko plays as the enhanced gameplay has her (her jumps, the enemies, the
 * camera: valis2/gameplay.h; the enemies fading in are drawn through the
 * sprites' opacity, video/sprite_alpha.h), unless the settings choose the
 * classic one, the game's own (valis2_dev --gameplay classic: the
 * references); the choice applies at once, even over a game.
 *
 * Built twice:
 *  - valis2, the game: no command line; it opens on its menu (a new game,
 *    a game to continue, the music mode, the settings), which also opens over
 *    a game (Esc or Backspace, or Back on a gamepad); it keeps its settings
 *    in a file beside the games, and each game made in its menu in a
 *    directory of its own (frontend/games.h: its settings, its cheats, its
 *    saves, its thumbnail, its savestates when it was made with them:
 *    frontend/savestates.h);
 *  - valis2_dev (V2_DEVELOPER): the same program, run by its command line
 *    (automated runs, recordings, diagnosis); a game starts at once, the
 *    menu opens over it (or first, with --menu) and nothing is kept.
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "base/bytes.h"
#include "base/compiler.h"
#include "base/crc32.h"
#include "base/fs.h"
#include "base/log.h"
#include "base/png.h"
#include "base/wav.h"
#include "disk/disk_set.h"
#include "formats/human_exe.h"
#include "font/cgrom.h"
#include "frontend/audio.h"
#include "frontend/blank.h"
#include "frontend/controls.h"
#include "frontend/display.h"
#include "frontend/gamepad.h"
#include "frontend/games.h"
#include "frontend/keymap.h"
#include "frontend/menu.h"
#include "frontend/preview.h"
#include "frontend/savestates.h"
#include "frontend/settings.h"
#include "frontend/tutorial.h"
#include "game/patch.h"
#include "game/save.h"
#include "hle/hle.h"
#include "input/input.h"
#include "lang/ending.h"
#include "lang/glyphs.h"
#include "lang/images.h"
#include "lang/lang.h"
#include "lang/scripts.h"
#include "lang/texts.h"
#include "machine/machine.h"
#include "native/native.h"
#include "sound/sound.h"
#include "v2_version.h"
#include "valis2/facts.h"
#include "valis2/gameplay.h"
#include "valis2/opening_parts.h"
#include "valis2/phase.h"
#include "valis2/title_music.h"
#include "valis2/valis2.h"
#include "video/video.h"

#ifndef V2_DEVELOPER
#define V2_DEVELOPER 0
#endif

#define LOG_TAG "main"
#if V2_DEVELOPER
#define LOG_FILE_NAME "valis2_dev.log"
#else
#define LOG_FILE_NAME "valis2.log"
#endif
#define TRACE_FILE_NAME "valis2_trace.tsv"
#define SAVE_DIR_NAME "save"
#define CGROM_FILE_NAME "CGROM.DAT"
#define ARTWORK_FILE_NAME "artwork/title.png" /* the start menu's picture, beside the program */

enum {
    WINDOW_HEIGHT = 768,
    PATH_CAPACITY = 1024,
    MAX_FRAMES_PER_UPDATE = 4,
    FAST_FRAMES_PER_UPDATE = 16,
    MAX_PRESSES = 64,
    MAX_CAPTURES = 64,
    /* Black and silent frames (blank.h): a picture drawn every so many to see when something shows,
       as many as fit in a slice of host time between two looks at the events. */
    BLANK_CHECK_FRAMES = 4,
    BLANK_MAX_FRAMES = 4000,
    BLANK_SLICE_MS = 25, /* the window's picture (and its wait for the display) between two */
    BLANK_LOGGED_FRAMES = 8, /* shorter runs: logged at the debug level */
    PRESS_FRAMES = 6,       /* how long a scripted key stays down */
    CHECKPOINT_PERIOD = 64, /* frames between two state hashes of a recording */
    /* How long the game's developer keys are held for a developer function of the menu. */
    DEVELOPER_KEY_FRAMES = 8,
    STICK_THRESHOLD = 16000, /* the left stick moving through the menu */
    /* The title screen's music: silent frames after its end before the sound stops (more than
       the audio device keeps queued). */
    TITLE_QUIET_FRAMES = 12,
    TITLE_MUSIC_MAX_FRAMES = 20000 /* valis2_dev --title-music: the run's end at the latest */
};

/*
 * The X68000 keys of the game's developer functions, read on the keyboard:
 * SHIFT alone of SHIFT, CTRL, OPT.1 and OPT.2, with W at a new game (every
 * weapon, suit and magic), H and Y (the health refilled) or M and C (the act
 * ended) during the action.
 */
enum {
    X68_SHIFT = 0x70,
    X68_W = 0x12,
    X68_H = 0x23,
    X68_Y = 0x16,
    X68_M = 0x30,
    X68_C = 0x2C,
    X68_RETURN = 0x1D
};

/* Exit code of a run whose replay left the recorded course. */
enum { EXIT_REPLAY_DIVERGED = 3 };

typedef struct key_press {
    uint64_t frame;
    unsigned code;
    unsigned frames; /* how long the key stays down */
} key_press;

typedef struct capture {
    uint64_t frame;
    const char *path;
} capture;

typedef struct options {
    const char *screenshot_path;
    const char *raw_screenshot_path;
    const char *dump_ram_path;
    const char *dump_memory_path; /* --dump-memory */
    uint32_t dump_memory_start;
    uint32_t dump_memory_length;
    key_press press[MAX_PRESSES];
    unsigned press_count;
    capture capture[MAX_CAPTURES];
    unsigned capture_count;
    unsigned capture_every; /* --capture-every: period in frames (0: off) */
    const char *capture_prefix;
    const char *log_path;
    v2_log_level log_level;
    long long max_frames; /* 0: run until the window is closed */
    bool fullscreen;
    bool vsync;
    bool window;
    bool trace;
    bool fast_disk;
    bool instant_loading; /* loads take no time, nothing waited for (--original-loading: off) */
    bool enhanced_gameplay; /* Yuko's enhanced jumps (--gameplay classic: off) */
    bool opening_parted; /* a press passes a part of the opening (--opening-skip whole: off) */
    bool sound;
    unsigned volume; /* percent */
    const char *wav_path;
    const char *rom_dir;
    const char *trace_path;
    const char *save_dir;
    bool no_image_save; /* the save carried by the image of disk B left out (--no-image-save) */
    const char *font_dir;
    const char *cgrom_path;
    const char *patch_path;
    const char *lang;      /* --lang: NULL for the default */
    const char *lang_dir;  /* --lang-dir */
    const char *subtitles; /* --subtitles: NULL for the language of the texts, "off" for none */
    const char *record_path;
    const char *replay_path;
    const char *state_in;  /* --state-in, or the state of a game of the menu taken up again */
    const char *state_out; /* --state-out */
    bool states;           /* states of the game taken at the safe points (a game kept, those two) */
    uint64_t save_slot_frame;   /* --save-slot: the frame the last state is written at, */
    const char *save_slot_path; /* to this file (NULL: none) */
    uint64_t load_slot_frame;   /* --load-slot: the frame the game is taken up again at, */
    const char *load_slot_path; /* from this file, in a new session (NULL: none) */
    unsigned layers;
    unsigned ram_mb;
    unsigned stage;      /* --stage: 0 for the normal start */
    bool developer_menu; /* --dev-menu */
    bool full_equipment; /* --full-equipment */
    bool skip_opening;   /* --skip-opening */
    bool music_mode;     /* --music-mode */
    bool interpreter;    /* --interpreter: no native code */
    bool native_check;   /* --native-check: native code compared with the interpreter */
    bool rewrites;       /* --rewrites check (default): rewritten routines compared */
    bool probes;         /* --rewrites probe: and those not called, from states of the game */
    bool run_rewrites;   /* --rewrites run: they run in place of the translated code */
    bool run_compared;   /* --rewrites run-check: and each one is compared with it first */
    bool menu;           /* --menu: the start menu first (valis2 always) */
    bool title_music;    /* the title screen's music alone: behind the start menu, or --title-music */
} options;

#if V2_DEVELOPER
typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

static void print_usage(void)
{
    printf(
        "%s %s (developer build)\n"
        "\n"
        "Usage: valis2_dev [options]\n"
        "\n"
        "The game itself is valis2, which takes no options: everything is in its menu.\n"
        "\n"
        "  --rom DIR          directory of the disk images (default: rom/ found next to\n"
        "                     the executable or above it)\n"
        "  --font-dir DIR     directory of the BDF fonts used for the character ROM\n"
        "                     (default: fonts/ or bdf/ next to the executable, or\n"
        "                     third_party/bdf found above it)\n"
        "  --cgrom FILE       dump of a real character ROM (default: " CGROM_FILE_NAME
        " in the\n"
        "                     disk image directory or next to the executable, if present)\n"
        "  --patch FILE       apply an IPS patch (such as a translation) to disk 1, in\n"
        "                     memory only; such a game keeps its saves in " SAVE_DIR_NAME
        "/patch-CRC\n"
        "  --lang CODE        language of the texts: a directory of the languages (default:\n"
        "                     en; the original Japanese when it is missing); a language\n"
        "                     needs the rewritten routines running (--rewrites run)\n"
        "  --lang-dir DIR     directory of the languages (default: lang/ next to the\n"
        "                     executable, or above it)\n"
        "  --subtitles CODE   language of the subtitles of the opening and the ending\n"
        "                     (default: that of --lang; off: none, the original scenes)\n",
        V2_PROJECT_TITLE, V2_VERSION_STRING);
    printf(
        "  --original-loading the game loads as on the machine: disk accesses take the\n"
        "                     time of the drive, unpacking that of the CPU, the windows\n"
        "                     asking for a disk and the notice of the opening are shown,\n"
        "                     black silent screens last (default: none of it, as valis2)\n"
        "  --fast-disk        with --original-loading: disk accesses take no time (the\n"
        "                     game uses its loading times as delays, the opening most of\n"
        "                     all)\n"
        "  --gameplay MODE    enhanced (default, as valis2): Yuko's jumps leave the ground\n"
        "                     at once, rise and fall under a gravity, are steered in the\n"
        "                     air and cut short by letting up go; the enemies carry her\n"
        "                     only from above; the screen shows more ahead of her and,\n"
        "                     as she falls, below her; the flying enemies glide and\n"
        "                     turn round, and slow down as they come into sight; the\n"
        "                     enemies are made out of sight, kept a little past the\n"
        "                     screen and faded in when they show up in it; the bosses\n"
        "                     are fought at full pace, and a hit no longer stops the\n"
        "                     action to draw the health gauge again; the enemies' shots\n"
        "                     end at the walls, the blocks of act 3 are walls; the\n"
        "                     laser flyers of act 5 fall at the third press of the\n"
        "                     attack that hits them and carry her unhurt (the rewritten\n"
        "                     routines running); classic: the game's own play\n"
        "  --stage N          the main program starts at stage N, 1 to 9 or 13 to 16 (its\n"
        "                     own development feature; acts 1 to 6 begin at stages 1, 4,\n"
        "                     7, 9, 13 and 16)\n"
        "  --dev-menu         open the developer menu of the main program as it starts\n"
        "                     (stage, gameplay and cutscene skipping, invincibility:\n"
        "                     trigger A changes a line, trigger B moves on)\n"
        "  --full-equipment   every weapon, suit and magic at each new game (SHIFT and W\n"
        "                     held while the game shows its window of a new game: its\n"
        "                     own development feature)\n"
        "  --skip-opening     skip the opening (as RETURN held when the game starts)\n"
        "  --opening-skip HOW parts (default, as valis2): a press passes the part of the\n"
        "                     opening under way, the logo, the story or the title screen\n"
        "                     (the rewritten routines running); whole: the whole opening,\n"
        "                     as in the game\n"
        "  --music-mode       the game's music mode instead of the game (as F5 held when\n"
        "                     the game starts)\n");
    printf(
        "  --title-music      with --no-window: the music of the title screen alone, once,\n"
        "                     as valis2's start menu plays it (--wav to keep it); the run\n"
        "                     ends once it has been heard to its end (or at --frames N)\n"
        "  --no-sound         no audio output\n"
        "  --volume N         audio output volume, 0 to 100 (default 100)\n"
        "  --wav FILE         record the sound to a WAV file (62500 Hz, 16-bit stereo),\n"
        "                     with or without a window\n"
        "  --record FILE      record the inputs of the session (keys, joysticks), with a\n"
        "                     hash of the machine state every %d frames; with --replay,\n"
        "                     the inputs replayed, with the hashes of this session (a\n"
        "                     reference for another way of running the game)\n"
        "  --replay FILE      replay recorded inputs (same disk images and options);\n"
        "                     the live inputs take over at the end of the recording;\n"
        "                     the state hashes are checked (exit code %d without a window\n"
        "                     when the replay leaves the recorded course)\n"
        "  --interpreter      interpret the game's programs instead of running their\n"
        "                     native code\n"
        "  --native-check     run the native code and the interpreter on every stretch\n"
        "                     of code and compare them (several times slower; the\n"
        "                     differences are logged)\n"
        "  --rewrites MODE    run (default): the game's routines rewritten in C run in\n"
        "                     place of their translated code; run-check: they run, each\n"
        "                     one compared with it first; check: they are compared at\n"
        "                     every call, the translated code keeps running (the game as\n"
        "                     translated, to the cycle); probe: check, and also those the\n"
        "                     game has not called yet, from states of the game (a\n"
        "                     development tool, slower); off: neither\n"
        "  --ram MB           main memory size, 1 to 12 MiB (default: 2)\n",
        CHECKPOINT_PERIOD, EXIT_REPLAY_DIVERGED);
    printf(
        "  --save-dir DIR     where the sectors the game writes are kept (default: " SAVE_DIR_NAME
        "/ next to the executable)\n"
        "  --no-image-save    leave out the save the image of disk B may carry (that of a\n"
        "                     game once played on the dumped disk): the game finds only\n"
        "                     the saves of --save-dir, as each game of valis2's menu\n"
        "  --state-out FILE   write the state of the game when the session ends: that of\n"
        "                     the start of the last frame of the action (as valis2 keeps\n"
        "                     a game left); needs the rewritten routines running\n"
        "  --state-in FILE    take the game up again from such a state (the same disk\n"
        "                     images, language and saves); with --replay, the inputs\n"
        "                     recorded after its frame are replayed and checked\n");
    printf(
        "  --save-slot F:FILE with --no-window: after frame F, write the last state of\n"
        "                     the game taken to FILE, as valis2 saves a savestate\n"
        "  --load-slot F:FILE with --no-window: after frame F, end the session and take\n"
        "                     the game up again from FILE in a new one, as valis2 loads a\n"
        "                     savestate; with --replay, the inputs recorded after its frame\n"
        "                     are replayed and checked (not with --record or --wav)\n"
        "  --trace FILE       execution trace file (default: " TRACE_FILE_NAME
        " next to the executable)\n"
        "  --no-trace         do not write the execution trace\n"
        "  --log FILE         write the log to FILE (default: " LOG_FILE_NAME
        " next to the executable)\n"
        "  --log-level LEVEL  trace, debug, info, warn, error or off (default: info)\n"
        "  --fullscreen       start in fullscreen\n"
        "  --no-vsync         do not synchronize with the display refresh\n"
        "  --frames N         quit after N emulated frames (automated runs)\n"
        "  --no-window        run without a window (needs --frames or --replay)\n"
        "  --press F:CODE[:N] press the X68000 key CODE (hex scan code) at frame F, for\n"
        "                     N frames (default %d; repeatable; automated runs)\n"
        "  --capture F:FILE   save the picture of frame F as PNG (repeatable)\n"
        "  --capture-every N:PREFIX  save the picture of every Nth frame as\n"
        "                     PREFIX_FRAME.png\n"
        "  --screenshot FILE  save the picture as PNG when quitting\n"
        "  --raw-screenshot FILE  save the raw video memory view as PNG when quitting\n"
        "  --dump-ram FILE    save the main memory when quitting (diagnosis)\n"
        "  --dump-memory START:LENGTH:FILE  save a memory range (hexadecimal; main\n"
        "                     memory, graphic and text VRAM, palettes, sprites and BG)\n"
        "                     when quitting\n"
        "  --layers LIST      layers to show, any of t (text), g (graphics), s (sprites)\n"
        "                     and b (BG); default tgsb (diagnosis)\n"
        "  --menu             open the start menu first, as valis2 does (the options\n"
        "                     above stay those of every game started from it; nothing\n"
        "                     chosen in the menu is kept, and no game either)\n"
        "  --help             show this help\n"
        "\n"
        "Keys, given to the game as the part of it under way wants them: the arrows\n"
        "or the keypad's 1-9 move (up jumps), Space or X attacks, Z casts the magic,\n"
        "Enter opens the equipment screen, skips the opening and the cutscenes and\n"
        "leaves a visual scene (Space goes on in it at once); Esc or Backspace opens\n"
        "the menu. Tab (held) runs as fast as possible, F11 or Alt+Enter toggles\n"
        "fullscreen; close the window to quit. Gamepads, all of them (Xbox names):\n"
        "D-pad or left stick, A or LT jumps, B or RT attacks, X or Y casts the magic,\n"
        "Start opens the equipment screen, Back the menu. A game of the menu made\n"
        "with its savestates: LB or L opens them to load one, RB or S to save. The\n"
        "cheats over a game (the game's developer functions: health refilled, scene\n"
        "ended) are in the menu; a new game of the menu chooses its own.\n",
        PRESS_FRAMES);
}

static bool needs_value(const char *arg)
{
    static const char *const with_value[] = {
        "--log",      "--log-level", "--frames",     "--rom",     "--ram",
        "--trace",    "--save-dir",  "--press",      "--capture", "--screenshot",
        "--font-dir", "--cgrom",     "--raw-screenshot", "--layers",  "--patch",
        "--capture-every", "--dump-ram", "--record", "--replay", "--wav", "--volume", "--stage",
        "--dump-memory", "--rewrites", "--lang", "--lang-dir", "--subtitles", "--gameplay",
        "--state-in", "--state-out", "--save-slot", "--load-slot", "--opening-skip"};

    for (size_t i = 0; i < V2_ARRAY_COUNT(with_value); ++i) {
        if (strcmp(arg, with_value[i]) == 0) {
            return true;
        }
    }
    return false;
}

static parse_result parse_options(int argc, char **argv, options *opt)
{
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *value = (i + 1 < argc) ? argv[i + 1] : NULL;

        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            print_usage();
            return PARSE_EXIT;
        } else if (strcmp(arg, "--fullscreen") == 0) {
            opt->fullscreen = true;
        } else if (strcmp(arg, "--no-vsync") == 0) {
            opt->vsync = false;
        } else if (strcmp(arg, "--no-window") == 0) {
            opt->window = false;
        } else if (strcmp(arg, "--no-trace") == 0) {
            opt->trace = false;
        } else if (strcmp(arg, "--fast-disk") == 0) {
            opt->fast_disk = true;
        } else if (strcmp(arg, "--original-loading") == 0) {
            opt->instant_loading = false;
        } else if (strcmp(arg, "--no-sound") == 0) {
            opt->sound = false;
        } else if (strcmp(arg, "--dev-menu") == 0) {
            opt->developer_menu = true;
        } else if (strcmp(arg, "--full-equipment") == 0) {
            opt->full_equipment = true;
        } else if (strcmp(arg, "--skip-opening") == 0) {
            opt->skip_opening = true;
        } else if (strcmp(arg, "--music-mode") == 0) {
            opt->music_mode = true;
        } else if (strcmp(arg, "--interpreter") == 0) {
            opt->interpreter = true;
        } else if (strcmp(arg, "--native-check") == 0) {
            opt->native_check = true;
        } else if (strcmp(arg, "--menu") == 0) {
            opt->menu = true;
        } else if (strcmp(arg, "--no-image-save") == 0) {
            opt->no_image_save = true;
        } else if (strcmp(arg, "--title-music") == 0) {
            opt->title_music = true;
        } else if (needs_value(arg)) {
            if (value == NULL) {
                fprintf(stderr, "error: %s needs a value\n", arg);
                return PARSE_ERROR;
            }
            ++i;
            if (strcmp(arg, "--log") == 0) {
                opt->log_path = value;
            } else if (strcmp(arg, "--rom") == 0) {
                opt->rom_dir = value;
            } else if (strcmp(arg, "--trace") == 0) {
                opt->trace_path = value;
            } else if (strcmp(arg, "--save-dir") == 0) {
                opt->save_dir = value;
            } else if (strcmp(arg, "--state-in") == 0) {
                opt->state_in = value;
                opt->states = true;
            } else if (strcmp(arg, "--state-out") == 0) {
                opt->state_out = value;
                opt->states = true;
            } else if (strcmp(arg, "--save-slot") == 0 || strcmp(arg, "--load-slot") == 0) {
                const bool save = strcmp(arg, "--save-slot") == 0;
                char *end = NULL;
                const unsigned long long frame = strtoull(value, &end, 10);

                if (end == value || *end != ':' || end[1] == '\0') {
                    fprintf(stderr, "error: %s takes FRAME:FILE, e.g. 3000:slot.dat\n", arg);
                    return PARSE_ERROR;
                }
                if (save) {
                    opt->save_slot_frame = frame;
                    opt->save_slot_path = end + 1;
                } else {
                    opt->load_slot_frame = frame;
                    opt->load_slot_path = end + 1;
                }
                opt->states = true;
            } else if (strcmp(arg, "--screenshot") == 0) {
                opt->screenshot_path = value;
            } else if (strcmp(arg, "--raw-screenshot") == 0) {
                opt->raw_screenshot_path = value;
            } else if (strcmp(arg, "--dump-ram") == 0) {
                opt->dump_ram_path = value;
            } else if (strcmp(arg, "--dump-memory") == 0) {
                char *end = NULL;
                const unsigned long start = strtoul(value, &end, 16);
                unsigned long length = 0;

                if (end != value && *end == ':') {
                    const char *p = end + 1;

                    length = strtoul(p, &end, 16);
                    if (end == p) {
                        length = 0;
                    }
                }
                if (length == 0 || length > 0x1000000ul || start > 0xFFFFFFul || *end != ':' ||
                    end[1] == '\0') {
                    fprintf(stderr, "error: --dump-memory takes START:LENGTH:FILE, e.g. "
                                    "E60000:4000:tvram.bin\n");
                    return PARSE_ERROR;
                }
                opt->dump_memory_start = (uint32_t)start;
                opt->dump_memory_length = (uint32_t)length;
                opt->dump_memory_path = end + 1;
            } else if (strcmp(arg, "--font-dir") == 0) {
                opt->font_dir = value;
            } else if (strcmp(arg, "--cgrom") == 0) {
                opt->cgrom_path = value;
            } else if (strcmp(arg, "--patch") == 0) {
                opt->patch_path = value;
            } else if (strcmp(arg, "--lang") == 0) {
                if (!v2_language_code_valid(value)) {
                    fprintf(stderr, "error: --lang takes a language code (letters, digits, '-')\n");
                    return PARSE_ERROR;
                }
                opt->lang = value;
            } else if (strcmp(arg, "--lang-dir") == 0) {
                opt->lang_dir = value;
            } else if (strcmp(arg, "--subtitles") == 0) {
                if (strcmp(value, "off") != 0 && !v2_language_code_valid(value)) {
                    fprintf(stderr, "error: --subtitles takes a language code or off\n");
                    return PARSE_ERROR;
                }
                opt->subtitles = value;
            } else if (strcmp(arg, "--record") == 0) {
                opt->record_path = value;
            } else if (strcmp(arg, "--replay") == 0) {
                opt->replay_path = value;
            } else if (strcmp(arg, "--wav") == 0) {
                opt->wav_path = value;
            } else if (strcmp(arg, "--gameplay") == 0) {
                if (strcmp(value, "enhanced") != 0 && strcmp(value, "classic") != 0) {
                    fprintf(stderr, "error: --gameplay takes enhanced or classic\n");
                    return PARSE_ERROR;
                }
                opt->enhanced_gameplay = strcmp(value, "enhanced") == 0;
            } else if (strcmp(arg, "--opening-skip") == 0) {
                if (strcmp(value, "parts") != 0 && strcmp(value, "whole") != 0) {
                    fprintf(stderr, "error: --opening-skip takes parts or whole\n");
                    return PARSE_ERROR;
                }
                opt->opening_parted = strcmp(value, "parts") == 0;
            } else if (strcmp(arg, "--rewrites") == 0) {
                if (strcmp(value, "check") == 0 || strcmp(value, "probe") == 0 ||
                    strcmp(value, "run") == 0 || strcmp(value, "run-check") == 0 ||
                    strcmp(value, "off") == 0) {
                    opt->rewrites = strcmp(value, "off") != 0;
                    opt->probes = strcmp(value, "probe") == 0;
                    opt->run_rewrites = strncmp(value, "run", 3) == 0;
                    opt->run_compared = strcmp(value, "run-check") == 0;
                } else {
                    fprintf(stderr, "error: --rewrites takes check, probe, run, run-check or off\n");
                    return PARSE_ERROR;
                }
            } else if (strcmp(arg, "--layers") == 0) {
                opt->layers = 0;
                for (const char *c = value; *c != '\0'; ++c) {
                    const char *letters = "tgsb";
                    const char *found = strchr(letters, *c);

                    if (found == NULL) {
                        fprintf(stderr, "error: --layers takes letters among t, g, s and b\n");
                        return PARSE_ERROR;
                    }
                    opt->layers |= 1u << (found - letters);
                }
            } else if (strcmp(arg, "--press") == 0) {
                char *end = NULL;
                const unsigned long long frame = strtoull(value, &end, 10);
                unsigned long code;

                if (end == value || *end != ':' || opt->press_count == MAX_PRESSES) {
                    fprintf(stderr, "error: --press takes FRAME:CODE, e.g. 3000:35\n");
                    return PARSE_ERROR;
                }
                code = strtoul(end + 1, &end, 16);
                if ((*end != '\0' && *end != ':') || code == 0 || code > 0x7F) {
                    fprintf(stderr, "error: invalid scan code in '%s'\n", value);
                    return PARSE_ERROR;
                }
                opt->press[opt->press_count].frames = PRESS_FRAMES;
                if (*end == ':') {
                    const unsigned long frames = strtoul(end + 1, &end, 10);

                    if (*end != '\0' || frames == 0) {
                        fprintf(stderr, "error: invalid duration in '%s'\n", value);
                        return PARSE_ERROR;
                    }
                    opt->press[opt->press_count].frames = (unsigned)frames;
                }
                opt->press[opt->press_count].frame = frame;
                opt->press[opt->press_count].code = (unsigned)code;
                ++opt->press_count;
            } else if (strcmp(arg, "--capture-every") == 0) {
                char *end = NULL;
                const unsigned long period = strtoul(value, &end, 10);

                if (end == value || *end != ':' || end[1] == '\0' || period == 0) {
                    fprintf(stderr, "error: --capture-every takes FRAMES:PREFIX, e.g. 55:shots/f\n");
                    return PARSE_ERROR;
                }
                opt->capture_every = (unsigned)period;
                opt->capture_prefix = end + 1;
            } else if (strcmp(arg, "--capture") == 0) {
                char *end = NULL;
                const unsigned long long frame = strtoull(value, &end, 10);

                if (end == value || *end != ':' || end[1] == '\0' ||
                    opt->capture_count == MAX_CAPTURES) {
                    fprintf(stderr, "error: --capture takes FRAME:FILE, e.g. 3000:shot.png\n");
                    return PARSE_ERROR;
                }
                opt->capture[opt->capture_count].frame = frame;
                opt->capture[opt->capture_count].path = end + 1;
                ++opt->capture_count;
            } else if (strcmp(arg, "--log-level") == 0) {
                if (!v2_log_parse_level(value, &opt->log_level)) {
                    fprintf(stderr, "error: unknown log level '%s'\n", value);
                    return PARSE_ERROR;
                }
            } else {
                char *end = NULL;
                const long long number = strtoll(value, &end, 10);

                if (end == value || *end != '\0' || number < 0) {
                    fprintf(stderr, "error: invalid number '%s' for %s\n", value, arg);
                    return PARSE_ERROR;
                }
                if (strcmp(arg, "--ram") == 0) {
                    if (number < 1 || number > 12) {
                        fprintf(stderr, "error: --ram takes 1 to 12 (MiB)\n");
                        return PARSE_ERROR;
                    }
                    opt->ram_mb = (unsigned)number;
                } else if (strcmp(arg, "--volume") == 0) {
                    if (number > 100) {
                        fprintf(stderr, "error: --volume takes 0 to 100\n");
                        return PARSE_ERROR;
                    }
                    opt->volume = (unsigned)number;
                } else if (strcmp(arg, "--stage") == 0) {
                    if (number > V2_HLE_STAGE_MAX || !v2_hle_stage_startable((unsigned)number)) {
                        fprintf(stderr, "error: --stage takes 1 to 9 or 13 to 16 (the game cannot "
                                        "start at the other stages)\n");
                        return PARSE_ERROR;
                    }
                    opt->stage = (unsigned)number;
                } else {
                    opt->max_frames = number;
                }
            }
        } else {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", arg);
            return PARSE_ERROR;
        }
    }
    if (!opt->window && opt->max_frames == 0 && opt->replay_path == NULL && !opt->title_music) {
        fprintf(stderr, "error: --no-window needs --frames N (or --replay FILE)\n");
        return PARSE_ERROR;
    }
    if (opt->title_music &&
        (opt->window || opt->menu || opt->replay_path != NULL || opt->record_path != NULL ||
         opt->patch_path != NULL || opt->state_in != NULL || opt->stage != 0 ||
         opt->developer_menu || opt->skip_opening || opt->music_mode)) {
        fprintf(stderr, "error: --title-music goes with --no-window, and without a game's options "
                        "(the window's start menu plays it on its own)\n");
        return PARSE_ERROR;
    }
    if (opt->title_music && (opt->interpreter || !opt->rewrites || !opt->run_rewrites)) {
        fprintf(stderr, "error: --title-music needs the native code and the rewritten routines "
                        "running (--rewrites run or run-check)\n");
        return PARSE_ERROR;
    }
    if (opt->stage != 0 && opt->developer_menu) {
        fprintf(stderr, "error: --stage and --dev-menu cannot be used together\n");
        return PARSE_ERROR;
    }
    if (opt->music_mode && (opt->stage != 0 || opt->developer_menu)) {
        fprintf(stderr, "error: --music-mode leaves the game aside: no --stage or --dev-menu\n");
        return PARSE_ERROR;
    }
    if (opt->interpreter && opt->native_check) {
        fprintf(stderr, "error: --native-check needs the native code: no --interpreter\n");
        return PARSE_ERROR;
    }
    if (opt->menu && !opt->window) {
        fprintf(stderr, "error: --menu needs the window: no --no-window\n");
        return PARSE_ERROR;
    }
    if ((opt->save_slot_path != NULL || opt->load_slot_path != NULL) && opt->window) {
        fprintf(stderr, "error: --save-slot and --load-slot go with --no-window (the menu of "
                        "valis2 has the savestates)\n");
        return PARSE_ERROR;
    }
    if (opt->load_slot_path != NULL &&
        (opt->record_path != NULL || opt->wav_path != NULL || opt->title_music)) {
        fprintf(stderr, "error: --load-slot goes without --record, --wav or --title-music (a new "
                        "session would start them again)\n");
        return PARSE_ERROR;
    }
    return PARSE_OK;
}
#endif /* V2_DEVELOPER */

/* Forwards SDL's own messages to the project log. */
static void SDLCALL sdl_log_bridge(void *userdata, int category, SDL_LogPriority priority,
                                   const char *message)
{
    static const char *const categories[] = {
        "application", "error",  "assert", "system", "audio",
        "video",       "render", "input",  "test",   "gpu",
    };
    v2_log_level level;

    (void)userdata;
    switch (priority) {
    case SDL_LOG_PRIORITY_TRACE:
    case SDL_LOG_PRIORITY_VERBOSE:
        level = V2_LOG_TRACE;
        break;
    case SDL_LOG_PRIORITY_DEBUG:
        level = V2_LOG_DEBUG;
        break;
    case SDL_LOG_PRIORITY_INFO:
        level = V2_LOG_INFO;
        break;
    case SDL_LOG_PRIORITY_WARN:
        level = V2_LOG_WARN;
        break;
    default:
        level = V2_LOG_ERROR;
        break;
    }
    if (category >= 0 && (size_t)category < V2_ARRAY_COUNT(categories)) {
        v2_log_write(level, "sdl", "%s: %s", categories[category], message);
    } else {
        v2_log_write(level, "sdl", "category %d: %s", category, message);
    }
}

/* Path of a file next to the executable. */
static void beside_executable(const char *name, char *out, size_t capacity)
{
    const char *base = SDL_GetBasePath();

    SDL_snprintf(out, capacity, "%s%s", (base != NULL) ? base : "", name);
}

static void open_log(const options *opt)
{
    char path[PATH_CAPACITY];

    if (opt->log_path != NULL) {
        SDL_strlcpy(path, opt->log_path, sizeof path);
    } else {
        beside_executable(LOG_FILE_NAME, path, sizeof path);
    }
    v2_log_set_level(opt->log_level);
    if (!v2_log_open(path) && !v2_log_open(LOG_FILE_NAME)) {
        V2_LOGW(LOG_TAG, "cannot open a log file (tried '%s'), logging to stderr only", path);
    }
}

static void log_startup(int argc, char **argv)
{
    const int sdl = SDL_GetVersion();
    const char *log_file = v2_log_file_path();

    V2_LOGI(LOG_TAG, "%s %s (%s build, %s, built " __DATE__ ")", V2_PROJECT_TITLE,
            V2_VERSION_STRING, V2_BUILD_TYPE, V2_COMPILER_NAME);
    V2_LOGI(LOG_TAG, "platform %s, %d logical CPU cores, %d MiB RAM", SDL_GetPlatform(),
            SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
    V2_LOGI(LOG_TAG, "SDL %d.%d.%d (%s), built against %d.%d.%d", SDL_VERSIONNUM_MAJOR(sdl),
            SDL_VERSIONNUM_MINOR(sdl), SDL_VERSIONNUM_MICRO(sdl), SDL_GetRevision(),
            SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);
    V2_LOGI(LOG_TAG, "log file: %s, level %s", (log_file != NULL) ? log_file : "(none)",
            v2_log_level_name(v2_log_get_level()));
    for (int i = 1; i < argc; ++i) {
        V2_LOGD(LOG_TAG, "argument %d: %s", i, argv[i]);
    }
}

static void report_fatal(const char *message, bool show_dialog)
{
    V2_LOGE(LOG_TAG, "%s", message);
    if (show_dialog) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, V2_PROJECT_TITLE, message, NULL);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Emulation session
 */

typedef struct session {
    const options *opt;
    v2_disk_set disks;
    char rom_dir[PATH_CAPACITY];
    v2_machine machine;
    bool machine_ready;
    v2_video *video;
    v2_hle *hle;
    v2_native *native; /* NULL when the game is interpreted */
    v2_sound *sound;   /* NULL when the sound is neither played nor recorded */
    v2_audio *audio; /* NULL without an audio device */
    v2_wav wav;      /* --wav */
    bool wav_open;
    char trace_path[PATH_CAPACITY];
    uint32_t patch_crc; /* CRC32 of the --patch file, 0 without one */
    char text_language[V2_LANGUAGE_CODE];      /* the language of the texts in use */
    char subtitles_language[V2_LANGUAGE_CODE]; /* that of the subtitles */
    bool fast;
    bool stop_logged;
    bool enhanced;          /* Yuko's enhanced jumps in effect (valis2/gameplay.h) */
    bool opening_parted;    /* a press passes a part of the opening (valis2/opening_parts.h) */
    bool frame_silent;      /* the sound of the frame just run is silent (or nobody hears it) */
    uint64_t title_sound;   /* the title screen's music: the frame of its first sound (0: none), */
    uint64_t title_quiet;   /* and the frame its sound went quiet at its end (0: not yet) */
    bool blank;             /* black and silent: the frames run as fast as they can (blank.h) */
    uint64_t blank_start;   /* the frame where it began */
    Uint64 blank_start_ns;

    /*
     * Inputs: the host's controls (frontend/controls.h) given to the game by phase, the
     * scripted presses, the developer keys; what the machine was last given.
     */
    v2_host_controls key_controls[SDL_SCANCODE_COUNT]; /* the control of each host key held */
    v2_controls controls;
    v2_phase phase_logged;
    unsigned press_keys[128];       /* scripted presses (--press) in progress */
    uint8_t developer_keys[3];      /* the developer keys of a function of the menu */
    unsigned developer_frames;      /* the frames they are still held */
    bool full_equipment;            /* SHIFT and W held at the window of a new game */
    bool full_equipment_logged;
    bool applied_keys[128];
    uint8_t applied_port[2];
    v2_gamepads *gamepads;       /* NULL without a window */
    const v2_bindings *bindings; /* the keys and buttons of Yuko's actions (NULL without a window) */
    v2_input_log record; /* --record */
    v2_input_log replay; /* --replay */
    bool recording;
    bool replaying;
    uint64_t checks_passed; /* replay checkpoints met */
    uint64_t checks_failed;
    uint64_t divergence_frame; /* first checkpoint that differed */

    /*
     * States of the game (opt->states): the last one, taken at a safe point of
     * the action (the start of a frame of the act), with the scene and the
     * picture then; the session taken up from a state.
     */
    v2_blob state;
    v2_blob state_next; /* the one being taken */
    bool state_valid;
    uint64_t state_frame;
    unsigned state_stage;
    uint32_t *state_thumbnail; /* V2_THUMBNAIL_WIDTH x V2_THUMBNAIL_HEIGHT */
    uint64_t states_taken;
    const char *state_refused; /* why the last one could not be taken (logged once) */
    bool state_failed;         /* the state to take the game up from could not be read */
    bool resumed;              /* taken up from a state: its first frame's inputs are given */
} session;

static void save_picture(session *s, const char *path)
{
    int width;
    int height;
    int pitch;
    const uint32_t *picture = v2_video_picture(s->video, &width, &height, &pitch);
    uint32_t *pixels = malloc((size_t)width * (size_t)height * sizeof *pixels);

    if (pixels == NULL) {
        return;
    }
    for (int y = 0; y < height; ++y) {
        memcpy(pixels + (size_t)y * (size_t)width, picture + (size_t)y * (size_t)pitch,
               (size_t)width * sizeof *pixels);
    }
    if (v2_png_write(path, pixels, width, height)) {
        V2_LOGI(LOG_TAG, "picture of frame %llu (%dx%d) saved to %s",
                (unsigned long long)s->machine.raster.frame, width, height, path);
    } else {
        V2_LOGW(LOG_TAG, "cannot write the screenshot %s", path);
    }
    free(pixels);
}

static void save_raw_view(session *s, const char *path)
{
    uint32_t *pixels = calloc((size_t)V2_PREVIEW_WIDTH * V2_PREVIEW_HEIGHT, sizeof *pixels);

    if (pixels == NULL) {
        return;
    }
    v2_preview_draw(&s->machine, pixels, V2_PREVIEW_WIDTH, V2_PREVIEW_HEIGHT);
    if (v2_png_write(path, pixels, V2_PREVIEW_WIDTH, V2_PREVIEW_HEIGHT)) {
        V2_LOGI(LOG_TAG, "raw video memory view of frame %llu saved to %s",
                (unsigned long long)s->machine.raster.frame, path);
        v2_video_log_state(&s->machine);
    } else {
        V2_LOGW(LOG_TAG, "cannot write the screenshot %s", path);
    }
    free(pixels);
}

/* Scripted key presses (--press). */
static void update_presses(session *s)
{
    const uint64_t frame = s->machine.raster.frame;

    for (unsigned i = 0; i < s->opt->press_count; ++i) {
        const key_press *p = &s->opt->press[i];

        if (frame == p->frame) {
            V2_LOGI("input", "frame %llu: key $%02X pressed (script)", (unsigned long long)frame,
                    p->code);
            ++s->press_keys[p->code];
        } else if (frame == p->frame + p->frames && s->press_keys[p->code] > 0) {
            --s->press_keys[p->code];
        }
    }
}

static void give_key(session *s, unsigned code, bool down)
{
    s->applied_keys[code] = down;
    v2_hle_set_key(s->hle, code, down);
    if (s->recording) {
        v2_input_log_add(&s->record, s->machine.raster.frame, V2_INPUT_KEY, code, down ? 1u : 0u);
    }
    v2_opening_note_keys(s->applied_keys[X68_RETURN], s->applied_port[0]); /* its presses */
}

static void give_port(session *s, unsigned port, uint8_t value)
{
    s->applied_port[port] = value;
    v2_hle_set_joystick(s->hle, port, value);
    if (s->recording) {
        v2_input_log_add(&s->record, s->machine.raster.frame, V2_INPUT_JOY, port, value);
    }
    v2_opening_note_keys(s->applied_keys[X68_RETURN], s->applied_port[0]);
}

/* Compares the machine state with a checkpoint of the recording. */
static void check_replay(session *s, uint32_t recorded)
{
    const uint32_t hash = v2_machine_state_hash(&s->machine);

    if (hash == recorded) {
        ++s->checks_passed;
        return;
    }
    if (s->checks_failed++ == 0) {
        s->divergence_frame = s->machine.raster.frame;
        V2_LOGW("input",
                "the replay leaves the recorded course at frame %llu (state hash %08X, recorded "
                "%08X): it diverged during the last %d frames",
                (unsigned long long)s->machine.raster.frame, (unsigned)hash, (unsigned)recorded,
                CHECKPOINT_PERIOD);
    }
}

/* Applies the replayed inputs due before the next frame, and checks the checkpoints met. */
static void replay_inputs(session *s)
{
    const v2_input_event *e;

    while ((e = v2_input_log_next(&s->replay, s->machine.raster.frame)) != NULL) {
        switch (e->kind) {
        case V2_INPUT_KEY:
            give_key(s, e->code, e->value != 0);
            break;
        case V2_INPUT_JOY:
            give_port(s, e->code, (uint8_t)e->value);
            break;
        case V2_INPUT_CHECK:
            check_replay(s, e->value);
            break;
        default:
            s->replaying = false; /* the live inputs take over */
            V2_LOGI("input", "replay finished at frame %llu",
                    (unsigned long long)s->machine.raster.frame);
            break;
        }
    }
}

/* Recording: the state hash once every CHECKPOINT_PERIOD frames, before this frame's inputs. */
static void record_checkpoint(session *s)
{
    const uint64_t frame = s->machine.raster.frame;

    if (s->recording && frame % CHECKPOINT_PERIOD == 0) {
        v2_input_log_add(&s->record, frame, V2_INPUT_CHECK, 0, v2_machine_state_hash(&s->machine));
    }
}

/* The host's controls held: the keyboard's and the gamepads'. */
static v2_host_controls host_controls(const session *s)
{
    v2_host_controls held = 0;

    for (size_t i = 0; i < SDL_SCANCODE_COUNT; ++i) {
        held |= s->key_controls[i];
    }
    if (s->gamepads != NULL) {
        held |= v2_gamepads_controls(s->gamepads, s->bindings);
    }
    return held;
}

/* A developer function of the menu: the game's keys for it held a few frames. */
static void hold_developer_keys(session *s, uint8_t a, uint8_t b, const char *what)
{
    s->developer_keys[0] = X68_SHIFT;
    s->developer_keys[1] = a;
    s->developer_keys[2] = b;
    s->developer_frames = DEVELOPER_KEY_FRAMES;
    V2_LOGI("input", "frame %llu: %s (the game's developer keys held %d frames)",
            (unsigned long long)s->machine.raster.frame, what, DEVELOPER_KEY_FRAMES);
}

/* The developer keys held for this frame: a function of the menu, the full equipment. */
static void developer_inputs(session *s, v2_phase phase, v2_game_inputs *game)
{
    if (s->developer_frames > 0) {
        --s->developer_frames;
        for (size_t i = 0; i < V2_ARRAY_COUNT(s->developer_keys); ++i) {
            game->keys[s->developer_keys[i]] = true;
        }
    }
    if (s->full_equipment && phase == V2_PHASE_NEW_GAME) {
        game->keys[X68_SHIFT] = true;
        game->keys[X68_W] = true;
        if (!s->full_equipment_logged) {
            s->full_equipment_logged = true;
            V2_LOGI("input", "frame %llu: SHIFT and W held for the new game (full equipment)",
                    (unsigned long long)s->machine.raster.frame);
        }
    } else {
        s->full_equipment_logged = false;
    }
}

/*
 * Before each frame: gives the machine the state of the keys and joystick
 * ports, from the replay, or else from the keyboard and the gamepads (by the
 * phase of the game), the developer keys and the scripted presses. Inputs
 * therefore only change between two frames, which keeps a session
 * reproducible from its recording.
 */
static void sync_inputs(session *s)
{
    const v2_phase phase = v2_phase_now();
    v2_game_inputs game;

    record_checkpoint(s);
    update_presses(s);
    if (phase != s->phase_logged) {
        s->phase_logged = phase;
        V2_LOGI("input", "frame %llu: phase of the game: %s",
                (unsigned long long)s->machine.raster.frame, v2_phase_name(phase));
    }
    if (s->replaying) {
        replay_inputs(s);
        return;
    }
    v2_controls_update(&s->controls, phase, host_controls(s), &game);
    developer_inputs(s, phase, &game);
    for (unsigned code = 1; code < 128; ++code) {
        const bool down = game.keys[code] || s->press_keys[code] > 0;

        if (down != s->applied_keys[code]) {
            give_key(s, code, down);
        }
    }
    if (game.joystick != s->applied_port[0]) {
        give_port(s, 0, game.joystick);
    }
}

/* Last frame of a recording (its end event), or 0 when it has none. */
static uint64_t recording_end(const v2_input_log *log)
{
    for (size_t i = log->count; i-- > 0;) {
        if (log->events[i].kind == V2_INPUT_END) {
            return log->events[i].frame;
        }
    }
    return 0;
}

/* Settings that change the course of the game, kept with a recording and checked on replay. */
enum { COURSE_OPTIONS = 12 };

typedef struct course_option {
    const char *name;
    const char *absent; /* value of a recording made before the option existed */
    char value[16];
} course_option;

static void course_options(const session *s, course_option out[COURSE_OPTIONS])
{
    const options *opt = s->opt;

    out[0] = (course_option){"patch", NULL, ""};
    SDL_snprintf(out[0].value, sizeof out[0].value, s->patch_crc != 0 ? "%08X" : "none",
                 (unsigned)s->patch_crc);
    out[1] = (course_option){"fast-disk", NULL, ""};
    SDL_snprintf(out[1].value, sizeof out[1].value, "%d",
                 opt->fast_disk || opt->instant_loading ? 1 : 0);
    out[2] = (course_option){"ram", NULL, ""};
    SDL_snprintf(out[2].value, sizeof out[2].value, "%u", opt->ram_mb);
    out[3] = (course_option){"stage", "0", ""};
    SDL_snprintf(out[3].value, sizeof out[3].value, "%u", opt->stage);
    out[4] = (course_option){"dev-menu", "0", ""};
    SDL_snprintf(out[4].value, sizeof out[4].value, "%d", opt->developer_menu ? 1 : 0);
    out[5] = (course_option){"skip-opening", "0", ""};
    SDL_snprintf(out[5].value, sizeof out[5].value, "%d", opt->skip_opening ? 1 : 0);
    out[6] = (course_option){"music-mode", "0", ""};
    SDL_snprintf(out[6].value, sizeof out[6].value, "%d", opt->music_mode ? 1 : 0);
    out[7] = (course_option){"lang", V2_LANGUAGE_ORIGINAL, ""};
    SDL_snprintf(out[7].value, sizeof out[7].value, "%s", s->text_language);
    out[8] = (course_option){"subtitles", V2_LANGUAGE_ORIGINAL, ""};
    SDL_snprintf(out[8].value, sizeof out[8].value, "%s", s->subtitles_language);
    out[9] = (course_option){"loading", "original", ""};
    SDL_snprintf(out[9].value, sizeof out[9].value, "%s",
                 opt->instant_loading ? "instant" : "original");
    out[10] = (course_option){"gameplay", "classic", ""};
    SDL_snprintf(out[10].value, sizeof out[10].value, "%s", s->enhanced ? "enhanced" : "classic");
    out[11] = (course_option){"opening-skip", "whole", ""};
    SDL_snprintf(out[11].value, sizeof out[11].value, "%s", s->opening_parted ? "parts" : "whole");
}

static bool start_inputs(session *s, char *message, size_t capacity)
{
    course_option course[COURSE_OPTIONS];

    s->applied_port[0] = s->applied_port[1] = V2_JOY_IDLE;
    v2_opening_note_keys(false, V2_JOY_IDLE); /* nothing held at the start */
    v2_controls_init(&s->controls);
    s->phase_logged = V2_PHASE_NONE;
    s->full_equipment = s->opt->full_equipment;
    v2_input_log_init(&s->record);
    v2_input_log_init(&s->replay);
    course_options(s, course);
    if (s->opt->replay_path != NULL) {
        char why[160];

        if (!v2_input_log_load(&s->replay, s->opt->replay_path, why, sizeof why)) {
            SDL_snprintf(message, capacity, "The recording %s cannot be read: %s.",
                         s->opt->replay_path, why);
            return false;
        }
        for (unsigned i = 0; i < COURSE_OPTIONS; ++i) {
            const char *recorded = v2_input_log_get_option(&s->replay, course[i].name);

            if (recorded == NULL) {
                recorded = course[i].absent;
            }
            if (recorded != NULL && strcmp(recorded, course[i].value) != 0) {
                V2_LOGW("input", "the recording was made with %s %s, this session has %s: the "
                                 "replay will not follow the same course",
                        course[i].name, recorded, course[i].value);
            }
        }
        s->replaying = true;
        V2_LOGI("input", "replaying %s: %zu events, %zu checkpoints", s->opt->replay_path,
                s->replay.count, v2_input_log_checkpoints(&s->replay));
    }
    if (s->opt->record_path != NULL) {
        for (unsigned i = 0; i < COURSE_OPTIONS; ++i) {
            v2_input_log_option(&s->record, course[i].name, course[i].value);
        }
        s->recording = true;
        V2_LOGI("input", "recording the inputs to %s", s->opt->record_path);
    }
    return true;
}

/* At the end of a session: the checkpoints of the last frame, then the outcome of the replay. */
static void finish_replay(session *s)
{
    if (s->opt->replay_path == NULL || !s->machine_ready) {
        return;
    }
    if (s->replaying) {
        const v2_input_event *e;

        while ((e = v2_input_log_next(&s->replay, s->machine.raster.frame)) != NULL) {
            if (e->kind == V2_INPUT_CHECK) {
                check_replay(s, e->value);
            }
        }
    }
    if (s->checks_failed != 0) {
        V2_LOGW("input",
                "replay: %llu of %llu checkpoints differ from the recording, from frame %llu on",
                (unsigned long long)s->checks_failed,
                (unsigned long long)(s->checks_failed + s->checks_passed),
                (unsigned long long)s->divergence_frame);
    } else if (s->checks_passed != 0) {
        V2_LOGI("input", "replay: the %llu checkpoints met agree with the recording",
                (unsigned long long)s->checks_passed);
    } else {
        V2_LOGI("input", "replay: the recording has no checkpoint to compare with");
    }
}

static void end_inputs(session *s)
{
    finish_replay(s);
    if (s->recording && s->machine_ready) {
        char header[96];
        const uint64_t frame = s->machine.raster.frame;
        bool checked = false;

        for (size_t i = s->record.count; i-- > 0 && s->record.events[i].frame == frame;) {
            checked = checked || s->record.events[i].kind == V2_INPUT_CHECK;
        }
        if (!checked) {
            v2_input_log_add(&s->record, frame, V2_INPUT_CHECK, 0,
                             v2_machine_state_hash(&s->machine));
        }
        v2_input_log_add(&s->record, frame, V2_INPUT_END, 0, 0);
        SDL_snprintf(header, sizeof header, "%s %s input recording", V2_PROJECT_TITLE,
                     V2_VERSION_STRING);
        if (v2_input_log_save(&s->record, s->opt->record_path, header)) {
            V2_LOGI("input", "inputs of %llu frames recorded to %s (%zu events)",
                    (unsigned long long)s->machine.raster.frame, s->opt->record_path,
                    s->record.count);
        } else {
            V2_LOGW("input", "cannot write the recording %s", s->opt->record_path);
        }
    }
    s->recording = false;
    v2_input_log_free(&s->record);
    v2_input_log_free(&s->replay);
}

/* True when the picture of frame number `frame` is to be saved (--capture). */
static bool capture_wanted(const session *s, uint64_t frame)
{
    if (s->opt->capture_every != 0 && frame % s->opt->capture_every == 0) {
        return true;
    }
    for (unsigned i = 0; i < s->opt->capture_count; ++i) {
        if (s->opt->capture[i].frame == frame) {
            return true;
        }
    }
    return false;
}

static void save_captures(session *s)
{
    const uint64_t frame = s->machine.raster.frame;

    for (unsigned i = 0; i < s->opt->capture_count; ++i) {
        if (s->opt->capture[i].frame == frame) {
            save_picture(s, s->opt->capture[i].path);
        }
    }
    if (s->opt->capture_every != 0 && frame % s->opt->capture_every == 0) {
        char path[PATH_CAPACITY];

        SDL_snprintf(path, sizeof path, "%s_%06llu.png", s->opt->capture_prefix,
                     (unsigned long long)frame);
        save_picture(s, path);
    }
}

static bool mount_disks(session *s, const options *opt, char *message, size_t capacity)
{
    size_t mounted;

    if (opt->rom_dir != NULL) {
        SDL_strlcpy(s->rom_dir, opt->rom_dir, sizeof s->rom_dir);
    } else if (!v2_disk_set_find_rom_dir(s->rom_dir, sizeof s->rom_dir)) {
        SDL_snprintf(message, capacity,
                     V2_DEVELOPER ? "The disk images were not found: put them in a folder named "
                                    "rom next to the executable, or give the folder with --rom."
                                  : "The disk images of the game were not found: put them in a "
                                    "folder named rom next to the program.");
        return false;
    }
    mounted = v2_disk_set_open_dir(&s->disks, s->rom_dir);
    V2_LOGI(LOG_TAG, "disk images in %s: %zu mounted", s->rom_dir, mounted);
    for (size_t i = 0; i < s->disks.count; ++i) {
        const v2_game_disk *d = &s->disks.disks[i];

        if (d->mounted) {
            V2_LOGI(LOG_TAG, "disk %u: %s%s", d->number, v2_path_file_name(d->path),
                    d->numbered_by_position ? " (numbered by position)" : "");
        }
    }
    if (mounted == 0) {
        SDL_snprintf(message, capacity, "No disk image could be mounted from %s.", s->rom_dir);
        return false;
    }
    return true;
}

/* Applies the --patch file to the boot disk (disk 1) in memory. */
static bool apply_patch(session *s, const char *path, char *message, size_t capacity)
{
    uint8_t *data = NULL;
    size_t size = 0;
    char why[160];
    game_patch_result result;
    bool ok;

    if (!v2_fs_read_file(path, 16u * 1024u * 1024u, &data, &size)) {
        SDL_snprintf(message, capacity, "The patch %s cannot be read.", path);
        return false;
    }
    ok = game_patch_disk(&s->disks, 1, data, size, &result, why, sizeof why);
    free(data);
    if (!ok) {
        SDL_snprintf(message, capacity, "The patch %s cannot be applied to disk 1: %s.", path, why);
        return false;
    }
    s->patch_crc = result.crc32;
    V2_LOGI(LOG_TAG, "patch %s applied to disk 1 (%u files changed, %u added)",
            v2_path_file_name(path), result.files_changed, result.files_added);
    return true;
}

/* Directory of BDF fonts: next to the executable, or third_party/bdf above it. */
static bool find_font_dir(char *out, size_t capacity)
{
    static const char *const relative[] = {
        "fonts",
        "bdf",
        "third_party/bdf",
        "../third_party/bdf",
        "../../third_party/bdf",
        "../../../third_party/bdf",
        "../../../../third_party/bdf",
    };
    char exe_dir[PATH_CAPACITY];
    char candidate[PATH_CAPACITY];

    if (v2_fs_executable_dir(exe_dir, sizeof exe_dir)) {
        for (size_t i = 0; i < V2_ARRAY_COUNT(relative); ++i) {
            if (v2_path_join(candidate, sizeof candidate, exe_dir, relative[i]) &&
                v2_fs_is_dir(candidate)) {
                return v2_fs_absolute(candidate, out, capacity);
            }
        }
    }
    if (v2_fs_is_dir("third_party/bdf")) {
        return v2_fs_absolute("third_party/bdf", out, capacity);
    }
    return false;
}

/*
 * Character ROM image: a ROM dump when one is given or found, otherwise the
 * 16-dot fonts built from BDF files. Without either, texts stay invisible.
 */
static void load_character_rom(session *s, const options *opt)
{
    v2_cgrom_report report;
    char path[PATH_CAPACITY];
    bool loaded = false;

    if (opt->cgrom_path != NULL) {
        loaded = v2_cgrom_load_dump(s->machine.cgrom, opt->cgrom_path, &report);
        if (!loaded) {
            V2_LOGW(LOG_TAG, "character ROM dump %s not usable", opt->cgrom_path);
        }
    } else {
        if (v2_path_join(path, sizeof path, s->rom_dir, CGROM_FILE_NAME) && v2_fs_is_file(path)) {
            loaded = v2_cgrom_load_dump(s->machine.cgrom, path, &report);
        }
        if (!loaded) {
            beside_executable(CGROM_FILE_NAME, path, sizeof path);
            if (v2_fs_is_file(path)) {
                loaded = v2_cgrom_load_dump(s->machine.cgrom, path, &report);
            }
        }
    }
    if (!loaded) {
        bool have_dir = false;

        if (opt->font_dir != NULL) {
            SDL_strlcpy(path, opt->font_dir, sizeof path);
            have_dir = true;
        } else {
            have_dir = find_font_dir(path, sizeof path);
        }
        if (have_dir) {
            loaded = v2_cgrom_build_from_bdf_dir(s->machine.cgrom, path, &report);
            if (!loaded) {
                V2_LOGW(LOG_TAG, "no usable 16-dot BDF font in %s", path);
            }
        }
    }
    s->machine.cgrom_loaded = loaded;
    if (!loaded) {
        V2_LOGW(LOG_TAG, "no character ROM: the texts of the game stay invisible (put BDF fonts "
                         "in third_party/bdf, or a ROM dump " CGROM_FILE_NAME " next to the disk "
                         "images)");
    } else if (report.dump) {
        V2_LOGI(LOG_TAG, "character ROM: dump %s", report.source);
    } else {
        V2_LOGI(LOG_TAG, "character ROM built from %s (%s): %u full-width and %u half-width glyphs",
                path, report.source, report.full16, report.half16);
    }
}

static void native_program_loaded(void *context, const char *name, uint32_t text, uint32_t size,
                                  uint32_t file_crc)
{
    v2_native_program_loaded(context, name, text, size, file_crc);
}

/* What the comparisons of rewritten routines may do outside main memory (context: the session). */
static bool shadow_is_memory(void *context, uint32_t address, bool write)
{
    const session *s = context;

    return v2_machine_is_memory(&s->machine, address, write);
}

static uint16_t shadow_read_register(void *context, uint32_t address, unsigned size)
{
    session *s = context;

    return v2_machine_peek_register(&s->machine, address, size);
}

static unsigned shadow_register_kind(void *context, uint32_t address)
{
    const session *s = context;

    switch (v2_machine_register_kind(&s->machine, address)) {
    case V2_REGISTER_STORED:
        return V2_NATIVE_REGISTER_STORED;
    case V2_REGISTER_MAPPING:
        return V2_NATIVE_REGISTER_MAPPING;
    case V2_REGISTER_SEPARATE:
        return V2_NATIVE_REGISTER_SEPARATE;
    default:
        return V2_NATIVE_REGISTER;
    }
}

static bool shadow_system_call(void *context, v2_m68k_cpu *cpu, uint32_t pc, v2_native_call *call)
{
    session *s = context;

    return v2_hle_shadow_call(s->hle, cpu, pc, &call->service, &call->inputs);
}

static uint32_t shadow_frame_handler(void *context)
{
    const session *s = context;

    return v2_hle_frame_handler(s->hle);
}

static void shadow_run_begins(void *context)
{
    session *s = context;

    v2_hle_shadow_begin(s->hle);
}

static uint32_t native_return_site(void *context, uint32_t address)
{
    return v2_native_return_site(context, address);
}

/* ---------------------------------------------------------------------------------------------
 * States of the game
 *
 * A state is taken at each safe point of the action (native/rewrite.h: the
 * start of each frame of the act), when every routine under way can be taken
 * up again: the whole emulation as it is then (the machine, the system
 * software, the native code and the routines under way, what the rewrites
 * keep beside the machine, the sound) and the inputs the machine was given,
 * kept in memory with the picture and the scene, and written to a file when
 * the game is left. A session taken up from it goes on as the game would have
 * from there.
 *
 * The file: "V2STATE" and $1A, its format (32 bits), the program's version,
 * then chunks (base/blob.h): INFO (frame, scene, language), MACH, HLE, NATV,
 * GAME, SOUN, HOST; then the CRC-32 of all that (32 bits).
 */
#define STATE_MAGIC "V2STATE\x1A"
enum { STATE_FORMAT = 1, STATE_FILE_MAX = 32 * 1024 * 1024 };

/* The language of the texts the session was started with. */
static const char *session_language(const session *s)
{
    return s->opt->lang != NULL ? s->opt->lang : V2_LANGUAGE_DEFAULT;
}

static void state_refused(session *s, const char *why)
{
    if (why != s->state_refused) {
        s->state_refused = why;
        V2_LOGW(LOG_TAG, "frame %llu: no state of the game taken: %s",
                (unsigned long long)s->machine.raster.frame, why);
    }
}

/* At each safe point of the action: the state of the game as it is, kept in memory. */
static void on_safe_point(void *context)
{
    session *s = context;
    v2_blob *b = &s->state_next;
    const char *why = NULL;
    const unsigned stage = v2_phase_stage(s->machine.ram, s->machine.ram_size);
    size_t at;
    bool ok;

    v2_blob_clear(b);
    v2_blob_bytes(b, STATE_MAGIC, 8);
    v2_blob_u32(b, STATE_FORMAT);
    v2_blob_string(b, V2_VERSION_STRING);
    at = v2_blob_begin(b, "INFO");
    v2_blob_u64(b, s->machine.raster.frame);
    v2_blob_u32(b, stage);
    v2_blob_string(b, session_language(s));
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "MACH");
    ok = v2_machine_save_state(&s->machine, b);
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "HLE ");
    ok = ok && v2_hle_save_state(s->hle, b, &why);
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "NATV");
    ok = ok && v2_native_save_state(s->native, b, &why);
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "GAME");
    ok = ok && v2_valis2_save_state(b);
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "SOUN");
    v2_blob_bool(b, s->sound != NULL);
    ok = ok && (s->sound == NULL || v2_sound_save_state(s->sound, b));
    v2_blob_end(b, at);
    at = v2_blob_begin(b, "HOST");
    for (unsigned code = 0; code < 128; ++code) {
        v2_blob_bool(b, s->applied_keys[code]);
    }
    v2_blob_bytes(b, s->applied_port, sizeof s->applied_port);
    v2_blob_end(b, at);
    if (!ok || b->failed) {
        state_refused(s, why != NULL ? why : "out of memory");
        return;
    }
    {
        const v2_blob kept = s->state;

        s->state = s->state_next;
        s->state_next = kept;
    }
    s->state_valid = true;
    s->state_frame = s->machine.raster.frame;
    s->state_stage = stage;
    s->state_refused = NULL;
    if (s->states_taken++ == 0) {
        V2_LOGI(LOG_TAG, "frame %llu: the first state of the game taken (%zu bytes), then one "
                         "at the start of each frame of the action",
                (unsigned long long)s->state_frame, s->state.size);
    }
    if (s->state_thumbnail != NULL && s->video != NULL) {
        int width;
        int height;
        int pitch;
        const uint32_t *picture = v2_video_picture(s->video, &width, &height, &pitch);

        if (picture != NULL && width > 0 && height > 0) {
            v2_thumbnail_from_picture(picture, width, height, pitch, s->state_thumbnail);
        }
    }
}

/* The last state taken written to a file (through a file of its own, renamed). */
static bool write_state_file(const session *s, const char *path)
{
    char temporary[PATH_CAPACITY];
    uint8_t crc[4];
    FILE *file;
    bool ok;

    if (!s->state_valid ||
        (size_t)SDL_snprintf(temporary, sizeof temporary, "%s.tmp", path) >= sizeof temporary) {
        return false;
    }
    v2_write_le32(crc, v2_crc32(s->state.data, s->state.size));
    file = v2_fs_open(temporary, "wb");
    ok = file != NULL && fwrite(s->state.data, 1, s->state.size, file) == s->state.size &&
         fwrite(crc, 1, sizeof crc, file) == sizeof crc;
    if (file != NULL && fclose(file) != 0) {
        ok = false;
    }
    if (ok && !v2_fs_rename(temporary, path)) {
        ok = false;
    }
    if (!ok) {
        v2_fs_remove_file(temporary);
    }
    return ok;
}

/* A chunk of the state file read, or why not. */
static bool state_chunk(v2_blob_reader *r, const char tag[4], v2_blob_reader *chunk,
                        const char **why)
{
    if (!v2_blob_get_chunk(r, tag, chunk)) {
        *why = "the file is not a state of the game of this program";
        return false;
    }
    return true;
}

/*
 * The game taken up again from a state file, over a session just started
 * with the same settings: the whole emulation as it was, the language's
 * memory kept as this session installed it (the files of the language may
 * have changed since). False (message) when the file cannot be used: the
 * session is then to be ended.
 */
static bool load_state_file(session *s, const char *path, char *message, size_t capacity)
{
    uint8_t *data = NULL;
    size_t size = 0;
    const char *why = "the file is not a state of the game of this program";
    v2_blob_reader r;
    v2_blob_reader chunk;
    char text[64];
    char version[32];
    uint64_t frame;
    unsigned stage;
    uint8_t *language = NULL;
    const uint32_t language_size = V2_SCRIPT_WORK - V2_TEXT_AREA;
    bool ok = false;

    if (!v2_fs_read_file(path, STATE_FILE_MAX, &data, &size)) {
        SDL_snprintf(message, capacity, "The state %s cannot be read: %s.", path, strerror(errno));
        return false;
    }
    if (size < 16 || memcmp(data, STATE_MAGIC, 8) != 0 ||
        v2_read_le32(data + size - 4) != v2_crc32(data, size - 4)) {
        goto done;
    }
    v2_blob_reader_init(&r, data, size - 4);
    v2_blob_get_bytes(&r, text, 8);
    if (v2_blob_get_u32(&r) != STATE_FORMAT) {
        why = "the state is of another format";
        goto done;
    }
    v2_blob_get_string(&r, version, sizeof version);
    if (!state_chunk(&r, "INFO", &chunk, &why)) {
        goto done;
    }
    frame = v2_blob_get_u64(&chunk);
    stage = v2_blob_get_u32(&chunk);
    v2_blob_get_string(&chunk, text, sizeof text);
    if (chunk.failed || strcmp(text, session_language(s)) != 0) {
        why = "the state is of another language";
        goto done;
    }
    if (s->native == NULL || !s->opt->run_rewrites) {
        why = "taking a state up again needs the native code and the rewritten routines running";
        goto done;
    }
    if (s->machine.ram_size >= V2_SCRIPT_WORK) {
        language = malloc(language_size);
        if (language == NULL) {
            why = "out of memory";
            goto done;
        }
        memcpy(language, s->machine.ram + V2_TEXT_AREA, language_size);
    }
    why = "the state of the machine cannot be read";
    if (!state_chunk(&r, "MACH", &chunk, &why) || !v2_machine_load_state(&s->machine, &chunk)) {
        goto done;
    }
    if (language != NULL) {
        memcpy(s->machine.ram + V2_TEXT_AREA, language, language_size);
    }
    why = "the state of the system software cannot be read";
    if (!state_chunk(&r, "HLE ", &chunk, &why) || !v2_hle_load_state(s->hle, &chunk)) {
        goto done;
    }
    if (!state_chunk(&r, "NATV", &chunk, &why) || !v2_native_load_state(s->native, &chunk, &why)) {
        goto done;
    }
    why = "the state of the rewritten routines cannot be read";
    if (!state_chunk(&r, "GAME", &chunk, &why) || !v2_valis2_load_state(&chunk)) {
        goto done;
    }
    if (!state_chunk(&r, "SOUN", &chunk, &why)) {
        goto done;
    }
    if (s->sound != NULL) {
        if (!v2_blob_get_bool(&chunk)) {
            /* No sound in the state: the synthesizer from the machine's time on. */
            v2_sound_attach(s->sound, &s->machine);
            V2_LOGI(LOG_TAG, "sound: the state has none, the synthesizer starts again");
        } else if (!v2_sound_load_state(s->sound, &chunk)) {
            v2_sound_attach(s->sound, &s->machine);
            V2_LOGW(LOG_TAG, "sound: the synthesizer's state cannot be read, it starts again");
        }
    }
    if (!state_chunk(&r, "HOST", &chunk, &why)) {
        goto done;
    }
    for (unsigned code = 0; code < 128; ++code) {
        s->applied_keys[code] = v2_blob_get_bool(&chunk);
    }
    v2_blob_get_bytes(&chunk, s->applied_port, sizeof s->applied_port);
    if (!v2_blob_done(&chunk) || !v2_blob_done(&r)) {
        why = "the file is not a state of the game of this program";
        goto done;
    }
    /* A replay goes on with the inputs recorded after the state's frame. */
    while (s->replaying && s->replay.next < s->replay.count &&
           s->replay.events[s->replay.next].frame <= frame &&
           s->replay.events[s->replay.next].kind != V2_INPUT_END) {
        ++s->replay.next;
    }
    s->resumed = true;
    s->state_frame = frame;
    s->state_stage = stage;
    v2_video_draw_frame(s->video, &s->machine);
    /* The state the game is taken up from is its last one until the next is taken. */
    v2_blob_clear(&s->state);
    v2_blob_bytes(&s->state, data, size - 4);
    s->state_valid = !s->state.failed;
    if (s->state_thumbnail != NULL) {
        int width;
        int height;
        int pitch;
        const uint32_t *picture = v2_video_picture(s->video, &width, &height, &pitch);

        if (picture != NULL && width > 0 && height > 0) {
            v2_thumbnail_from_picture(picture, width, height, pitch, s->state_thumbnail);
        }
    }
    V2_LOGI(LOG_TAG, "game taken up again from %s: frame %llu, scene %u (a state made by %s)",
            path, (unsigned long long)frame, stage, version);
    ok = true;
done:
    if (!ok) {
        SDL_snprintf(message, capacity, "The game cannot be taken up again from %s: %s.", path, why);
    }
    free(language);
    free(data);
    return ok;
}

/*
 * The native code of the game's programs, unless the game is to be
 * interpreted: on request, without native code in this build, or for a
 * patched game (the translated version stays interpreted).
 */
static bool start_native(session *s, char *message, size_t capacity)
{
    const options *opt = s->opt;

    if (opt->interpreter) {
        V2_LOGI(LOG_TAG, "programs: interpreted (--interpreter)");
        return true;
    }
    if (v2_native_registry_count == 0) {
        V2_LOGI(LOG_TAG, "programs: interpreted (this build has no native code: the disk images "
                         "were absent when it was made)");
        return true;
    }
    if (s->patch_crc != 0) {
        V2_LOGI(LOG_TAG, "programs: interpreted (the native code is that of the original "
                         "programs, the patched game runs on the interpreter)");
        return true;
    }
    s->native = v2_native_create(&s->machine.cpu, v2_native_registry, v2_native_registry_count);
    if (s->native == NULL) {
        SDL_snprintf(message, capacity, "Not enough memory for the native code.");
        return false;
    }
    v2_hle_set_program_observer(s->hle, native_program_loaded, s->native);
    v2_native_set_check(s->native, opt->native_check);
    V2_LOGI(LOG_TAG, "programs: native code of %zu programs%s", (size_t)v2_native_registry_count,
            opt->native_check ? ", compared with the interpreter (--native-check)" : "");
    if (opt->rewrites && !opt->native_check) {
        size_t count = 0;
        const v2r_routine *routines = v2_valis2_routines(&count);
        v2_native_shadow shadow;

        shadow.context = s;
        shadow.is_memory = shadow_is_memory;
        shadow.read_register = shadow_read_register;
        shadow.register_kind = shadow_register_kind;
        shadow.system_call = shadow_system_call;
        /* The game waits for the frame on the MFP's input port, vertical display bit. */
        shadow.frame_register = 0xE88001u + 2u * V2_MFP_GPIP;
        shadow.frame_bits = V2_GPIP_VDISP;
        /* The frame interrupt of IOCS _VDISPST (service $100 + its number, see the HLE). */
        shadow.frame_handler = shadow_frame_handler;
        shadow.frame_service = 0x100u + 0x6Cu;
        /* Text VRAM: simultaneous planes and bit mask by CRTC R21 and R23. */
        shadow.text_memory = s->machine.tvram;
        shadow.text_base = 0xE00000u;
        shadow.text_size = V2_TVRAM_SIZE;
        shadow.text_control = 0xE8002Au;
        shadow.text_mask = 0xE8002Eu;
        shadow.text_targets = v2_machine_text_targets;
        /* The console's cursor and colour, kept for each run by the system software. */
        shadow.run_begins = shadow_run_begins;
        v2_native_set_shadow(s->native, &shadow);
        v2_native_attach_rewrites(s->native, routines, count);
        if (opt->run_rewrites) {
            size_t resume_count = 0;
            const v2r_resume *resumes = v2_valis2_resumes(&resume_count);

            v2_native_run_rewrites(s->native, opt->run_compared);
            v2_hle_set_return_site(s->hle, native_return_site, s->native);
            v2_native_set_instant_loading(s->native, opt->instant_loading);
            /* States of the game at the safe points; where a state takes the routines up again. */
            v2_native_set_safe_point(s->native, opt->states ? on_safe_point : NULL, s, resumes,
                                     resume_count);
        }
        if (opt->probes) {
            size_t probe_count = 0;
            const v2r_routine *probes = v2_valis2_probe_routines(&probe_count);

            v2_native_probe_rewrites(s->native, probes, probe_count);
        }
    } else {
        V2_LOGI(LOG_TAG, "rewritten routines: neither run nor compared (%s)",
                opt->native_check ? "--native-check" : "--rewrites off");
    }
    return true;
}

/* A problem of a language file (context: unused). */
static void language_file_report(void *context, const char *path, unsigned line, const char *what)
{
    (void)context;
    V2_LOGW("lang", "%s, line %u: %s", path, line, what);
}

/* A problem of a text of the language (context: the file's path). */
static void language_text_report(void *context, const char *id, unsigned line, const char *what)
{
    V2_LOGW("lang", "%s, line %u (%s): %s", (const char *)context, line, id, what);
}

/* The memory image of the main program of disk 1 (its texts as the original has them). */
static uint8_t *main_program_image(session *s, size_t *size)
{
    uint8_t *file = NULL;
    size_t file_size = 0;
    const char *why = NULL;
    v2_exe_info info;
    uint8_t *image;

    if (!v2_disk_set_read(&s->disks, 1, "VAL1.Z", &file, &file_size, &why)) {
        return NULL;
    }
    if (v2_exe_parse(file, file_size, &info) != V2_EXE_OK || info.format != V2_EXE_Z ||
        info.base != V2_TEXTS_PROGRAM_BASE) {
        free(file);
        return NULL;
    }
    *size = info.text_size + info.data_size;
    image = malloc(*size);
    if (image != NULL) {
        memcpy(image, file + info.image_offset, *size);
    }
    free(file);
    return image;
}

/*
 * The language of the texts (--lang, see lang/lang.h): the texts of the main
 * program it replaces put in memory for the rewritten routines, which alone
 * take them (the translated code keeps the original's).
 */
/* A problem of a script of the language (context: unused). */
static void language_script_report(void *context, const char *file, unsigned line,
                                   const char *what)
{
    (void)context;
    if (line != 0) {
        V2_LOGW("lang", "%s, line %u: %s", file, line, what);
    } else {
        V2_LOGW("lang", "%s: %s", file, what);
    }
}

/*
 * The characters of the language with no code in the game's set
 * (lang/glyphs.h): their glyphs put in the character ROM, from the fonts, in
 * the cells of the codes they were given (dialogue, console, full-width).
 */
static void start_glyphs(session *s)
{
    uint32_t code_points[V2_GLYPH_CODES];
    uint8_t codes[V2_GLYPH_CODES];
    uint32_t console_points[V2_GLYPH_CONSOLE_CODES];
    uint8_t console_codes[V2_GLYPH_CONSOLE_CODES];
    uint32_t full_points[V2_GLYPH_FULL_CODES];
    uint16_t full_codes[V2_GLYPH_FULL_CODES];
    const size_t dialogue = v2_glyphs_used(code_points, codes, V2_GLYPH_CODES);
    const size_t console =
        v2_glyphs_console_used(console_points, console_codes, V2_GLYPH_CONSOLE_CODES);
    const size_t full = v2_glyphs_full_used(full_points, full_codes, V2_GLYPH_FULL_CODES);
    const size_t count = dialogue + console + full;
    char dir[PATH_CAPACITY];
    unsigned placed;

    if (count == 0) {
        return;
    }
    if (s->opt->font_dir != NULL) {
        SDL_strlcpy(dir, s->opt->font_dir, sizeof dir);
    } else if (!find_font_dir(dir, sizeof dir)) {
        V2_LOGW(LOG_TAG, "glyphs: %zu characters of the language have no code in the game's set, "
                         "and no fonts to draw them from (--font-dir)",
                count);
        return;
    }
    placed = v2_cgrom_add_extra_half(s->machine.cgrom, dir, code_points, codes, dialogue) +
             v2_cgrom_add_extra_half(s->machine.cgrom, dir, console_points, console_codes,
                                     console) +
             v2_cgrom_add_extra_full(s->machine.cgrom, dir, full_points, full_codes, full);
    V2_LOGI(LOG_TAG, "glyphs: %zu characters of the language with no code in the game's set "
                     "(%zu in the dialogue, %zu printed, %zu full-width), %u of them drawn from "
                     "the fonts of %s",
            count, dialogue, console, full, placed, dir);
}

/*
 * The scripts of the scenes (lang/scripts.h): those of the language of the
 * texts (dir, NULL for none) and the subtitled ones of the language of the
 * subtitles, those that differ from the original put in memory; then the
 * pictures, from the directory `pictures` (the language's own, or that of the
 * language it takes them from; NULL for none).
 */
static void start_scripts(session *s, const char *root, const char *dir, const char *pictures,
                          const char *code)
{
    const options *opt = s->opt;
    const char *subtitles = opt->subtitles != NULL ? opt->subtitles : code;
    char subtitles_dir[PATH_CAPACITY];
    bool have_subtitles = false;
    v2_scripts_report done;

    if (strcmp(subtitles, "off") != 0) {
        have_subtitles = v2_language_exists(root, subtitles) &&
                         v2_path_join(subtitles_dir, sizeof subtitles_dir, root, subtitles);
        if (!have_subtitles && opt->subtitles != NULL) {
            V2_LOGW(LOG_TAG, "subtitles: none (no language %s in %s)", subtitles, root);
        }
    }
    if (!v2_scripts_install(dir, have_subtitles ? subtitles_dir : NULL, &s->disks, s->machine.ram,
                            s->machine.ram_size, language_script_report, NULL, &done)) {
        V2_LOGW(LOG_TAG, "scripts: the game's own (they need 2 MiB of memory or more)");
        return;
    }
    if (done.replaced != 0) {
        V2_LOGI(LOG_TAG, "scripts of the scenes: %u replaced (%s), %zu bytes from $%06X",
                done.replaced, done.names, done.bytes, (unsigned)V2_SCRIPT_AREA);
    } else {
        V2_LOGI(LOG_TAG, "scripts of the scenes: the game's own");
    }
    if (v2_script_at(V2_SCRIPT_OPENING) != 0) {
        SDL_strlcpy(s->subtitles_language, subtitles, sizeof s->subtitles_language);
    }
    for (unsigned i = 0; i < V2_SCRIPT_COUNT; ++i) {
        if (!v2_scripts[i].subtitles && v2_script_at((v2_script_id)i) != 0) {
            SDL_strlcpy(s->text_language, code, sizeof s->text_language);
        }
    }
    {
        v2_ending_report_out ending;

        if (!v2_ending_install(dir, have_subtitles ? subtitles_dir : NULL, &s->disks,
                               s->machine.ram, s->machine.ram_size, language_script_report, NULL,
                               &ending)) {
            V2_LOGW(LOG_TAG, "ending: the game's own (it needs 2 MiB of memory or more)");
            return;
        }
        if (ending.subtitles != 0 || ending.credits || ending.contest) {
            V2_LOGI(LOG_TAG, "ending: %u subtitles%s%s, %zu bytes from $%06X", ending.subtitles,
                    ending.credits ? ", the cast" : "",
                    ending.contest ? ", the contest screen's ticker" : "", ending.bytes,
                    (unsigned)V2_ENDING_AREA);
        }
        if (ending.subtitles != 0) {
            SDL_strlcpy(s->subtitles_language, subtitles, sizeof s->subtitles_language);
        }
        if (ending.credits || ending.contest) {
            SDL_strlcpy(s->text_language, code, sizeof s->text_language);
        }
    }
    {
        v2_images_report images;

        if (v2_images_install(pictures, &s->disks, s->machine.ram, s->machine.ram_size,
                              language_script_report, NULL, &images) &&
            images.replaced != 0) {
            V2_LOGI(LOG_TAG, "pictures: %u replaced, %zu bytes from $%06X", images.replaced,
                    images.bytes, (unsigned)V2_IMAGE_AREA);
            SDL_strlcpy(s->text_language, code, sizeof s->text_language);
        }
    }
    start_glyphs(s);
}

static void start_language(session *s)
{
    const options *opt = s->opt;
    const char *code = opt->lang != NULL ? opt->lang : V2_LANGUAGE_DEFAULT;
    char root[PATH_CAPACITY];
    v2_language language;
    v2_texts_report done;
    uint8_t *image;
    size_t image_size = 0;
    bool installed;
    bool opened;

    SDL_strlcpy(s->text_language, V2_LANGUAGE_ORIGINAL, sizeof s->text_language);
    SDL_strlcpy(s->subtitles_language, V2_LANGUAGE_ORIGINAL, sizeof s->subtitles_language);
    v2_texts_reset();
    v2_scripts_reset();
    v2_ending_reset();
    v2_images_reset();
    v2_glyphs_reset();
    if (opt->lang_dir != NULL) {
        SDL_strlcpy(root, opt->lang_dir, sizeof root);
    } else if (!v2_language_find_root(root, sizeof root)) {
        V2_LOGI(LOG_TAG, "texts: the game's own (no lang directory with the languages)");
        return;
    }
    if (s->patch_crc != 0) {
        V2_LOGI(LOG_TAG, "texts: those of the patched game (--patch), not of the language %s",
                code);
        return;
    }
    if (s->native == NULL || !opt->run_rewrites) {
        V2_LOGI(LOG_TAG, "texts: the game's own (the language %s needs the rewritten routines "
                         "running: --rewrites run, with native code)",
                code);
        return;
    }
    opened = v2_language_open(&language, root, code, language_file_report, NULL);
    if (!opened) {
        if (opt->lang != NULL) {
            V2_LOGW(LOG_TAG, "texts: the game's own (no language %s in %s)", code, root);
        } else {
            V2_LOGI(LOG_TAG, "texts: the game's own (no language %s in %s)", code, root);
        }
        start_scripts(s, root, NULL, NULL, code);
        return;
    }
    if (strcmp(language.pictures_code, code) != 0) {
        V2_LOGI(LOG_TAG, "language: %s (%s) takes its pictures from the language %s",
                language.name, code, language.pictures_code);
    }
    if (!language.has_val1) {
        V2_LOGI(LOG_TAG, "language: %s (%s): no texts of the main program (val1.txt)",
                language.name, code);
    } else if ((image = main_program_image(s, &image_size)) == NULL) {
        V2_LOGW(LOG_TAG, "texts: the game's own (VAL1.Z of disk 1 is not the original program)");
    } else {
        installed = v2_texts_install(&language.val1, image, image_size, s->machine.ram,
                                     s->machine.ram_size, language_text_report,
                                     language.val1.path, &done);
        free(image);
        if (!installed) {
            V2_LOGW(LOG_TAG, "texts: the game's own (the language %s needs 2 MiB of memory or "
                             "more, and its texts %u KiB at most)",
                    code, (unsigned)(V2_TEXT_AREA_SIZE / 1024));
        } else {
            V2_LOGI(LOG_TAG, "language: %s (%s)%s%s: %u texts and %u layouts of the main program "
                             "replaced, %zu bytes at $%06X",
                    language.name, code, language.credits[0] != '\0' ? ", " : "",
                    language.credits, done.replaced, done.layouts, done.bytes,
                    (unsigned)V2_TEXT_AREA);
            if (done.replaced != 0 || done.layouts != 0) {
                SDL_strlcpy(s->text_language, code, sizeof s->text_language);
            }
        }
    }
    start_scripts(s, root, language.dir, language.pictures, code);
    v2_language_close(&language);
}

/*
 * The session of the title screen's music (valis2/title_music.h): no
 * language; the opening's script is the one that plays the music once, which
 * the rewritten routines alone take from memory.
 */
static bool start_title_music(session *s, char *message, size_t capacity)
{
    v2_texts_reset();
    v2_scripts_reset();
    v2_ending_reset();
    v2_images_reset();
    v2_glyphs_reset();
    if (s->native == NULL || !s->opt->rewrites || !s->opt->run_rewrites) {
        SDL_snprintf(message, capacity,
                     "it needs the rewritten routines running, with native code");
        return false;
    }
    if (!v2_scripts_install_text(V2_SCRIPT_OPENING, v2_title_music_script, s->machine.ram,
                                 s->machine.ram_size)) {
        SDL_snprintf(message, capacity, "its script cannot be put in memory");
        return false;
    }
    V2_LOGI(LOG_TAG, "the title screen's music: the opening's script replaced by one that plays the "
                     "song %d.0B once and waits",
            V2_TITLE_MUSIC_SONG);
    return true;
}

/*
 * Yuko's play (valis2/gameplay.h): enhanced only when the rewritten routines
 * run (they make it); HOW tells the log where the choice comes from.
 */
static void set_gameplay(session *s, bool enhanced, const char *how)
{
    const options *opt = s->opt;
    const bool running =
        s->native != NULL && opt->rewrites && opt->run_rewrites && !opt->native_check;

    s->enhanced = enhanced && running;
    v2_gameplay_set_enhanced(s->enhanced);
    V2_LOGI(LOG_TAG, "gameplay%s: %s", how,
            s->enhanced ? "enhanced (Yuko's jumps under a gravity, steered in the air, cut short "
                          "by letting up go; enemies carry her only from above; the camera looks "
                          "ahead and down; flying enemies glide and turn round, slowing down as "
                          "they come into sight; enemies made out of sight, kept a little past "
                          "the screen, faded in when they show up in it; the bosses fought at "
                          "full pace; no stop as a hit draws the health gauge again; enemies' "
                          "shots end at the walls, the blocks of act 3 are walls; the laser "
                          "flyers of act 5 fall at the third stroke and carry her unhurt)"
            : enhanced  ? "classic (the enhanced gameplay needs the rewritten routines running)"
                        : "classic (the game's own play)");
}

/* What a press in the opening passes (valis2/opening_parts.h): a part, when the rewrites run. */
static void set_opening_skip(session *s)
{
    const options *opt = s->opt;
    const bool running =
        s->native != NULL && opt->rewrites && opt->run_rewrites && !opt->native_check;

    s->opening_parted = opt->opening_parted && running;
    v2_opening_set_parted(s->opening_parted);
    V2_LOGI(LOG_TAG, "a press in the opening passes %s",
            s->opening_parted
                ? "the part under way (the logo, the story, the title screen)"
            : opt->opening_parted ? "the whole of it (passing it a part at a time needs the "
                                    "rewritten routines running)"
                                  : "the whole of it, as in the game");
}

static bool start_session(session *s, const options *opt, char *message, size_t capacity)
{
    char save_dir[PATH_CAPACITY];

    memset(s, 0, sizeof *s);
    s->opt = opt;
    v2_phase_note(V2_PHASE_NONE); /* that of a game before: forgotten */
    if (!mount_disks(s, opt, message, capacity)) {
        return false;
    }
    if (opt->patch_path != NULL && !apply_patch(s, opt->patch_path, message, capacity)) {
        return false;
    }
    if (opt->no_image_save) {
        unsigned stage = 0;

        if (game_save_clear(&s->disks, &stage)) {
            V2_LOGI(LOG_TAG,
                    "the save carried by the image of disk %u (at scene %u) is left out: the "
                    "game finds only its own",
                    GAME_SAVE_DISK, stage);
        }
    }
    if (!v2_machine_create(&s->machine, opt->ram_mb * 1024u * 1024u)) {
        SDL_snprintf(message, capacity, "Not enough memory for the emulated machine.");
        return false;
    }
    s->machine_ready = true;
    load_character_rom(s, opt);
    s->video = v2_video_create();
    if (s->video == NULL) {
        SDL_snprintf(message, capacity, "Not enough memory for the video renderer.");
        return false;
    }
    v2_video_attach(s->video, &s->machine);
    v2_video_set_sprite_alpha(s->video, v2_gameplay_sprite_alpha()); /* enemies fading in */
    v2_video_set_layers(s->video, opt->layers);
    if (opt->layers != V2_VIDEO_LAYER_ALL) {
        V2_LOGI(LOG_TAG, "only some layers are shown (mask $%X)", opt->layers);
    }
    /* A patched game keeps its own saves and its own code map. */
    if (opt->save_dir != NULL) {
        SDL_strlcpy(save_dir, opt->save_dir, sizeof save_dir);
    } else if (s->patch_crc != 0) {
        char name[64];

        SDL_snprintf(name, sizeof name, SAVE_DIR_NAME "/patch-%08X", (unsigned)s->patch_crc);
        beside_executable(name, save_dir, sizeof save_dir);
    } else {
        beside_executable(SAVE_DIR_NAME, save_dir, sizeof save_dir);
    }
    if (opt->trace) {
        if (opt->trace_path != NULL) {
            SDL_strlcpy(s->trace_path, opt->trace_path, sizeof s->trace_path);
        } else if (s->patch_crc != 0) {
            char name[64];

            SDL_snprintf(name, sizeof name, "valis2_trace_patch-%08X.tsv", (unsigned)s->patch_crc);
            beside_executable(name, s->trace_path, sizeof s->trace_path);
        } else {
            beside_executable(TRACE_FILE_NAME, s->trace_path, sizeof s->trace_path);
        }
    }
    s->hle = v2_hle_create(&s->machine, &s->disks, save_dir);
    if (s->hle == NULL) {
        SDL_snprintf(message, capacity, "Not enough memory for the system software.");
        return false;
    }
    V2_LOGI(LOG_TAG, "sectors written by the game are kept in %s", save_dir);
    v2_hle_set_fast_disk(s->hle, opt->fast_disk || opt->instant_loading);
    V2_LOGI(LOG_TAG, "floppy access times: %s",
            opt->instant_loading ? "none (instant loading)"
            : opt->fast_disk     ? "none (--fast-disk)"
                                 : "1 ms per command and 37 ms per sector");
    if (opt->stage != 0 || opt->developer_menu || opt->skip_opening || opt->music_mode) {
        const v2_hle_start start = {opt->stage, opt->developer_menu, opt->skip_opening,
                                    opt->music_mode};

        v2_hle_set_start(s->hle, &start);
    }
    if (!start_native(s, message, capacity)) {
        return false;
    }
    set_gameplay(s, opt->enhanced_gameplay, "");
    set_opening_skip(s);
    if (!v2_hle_boot(s->hle)) {
        SDL_snprintf(message, capacity, "The game could not be started: %s. See the log file.",
                     v2_hle_stop_reason(s->hle));
        return false;
    }
    if (opt->title_music) {
        if (!start_title_music(s, message, capacity)) {
            return false;
        }
    } else {
        start_language(s);
    }
    if ((opt->window && opt->sound) || opt->wav_path != NULL) {
        s->sound = v2_sound_create();
        if (s->sound == NULL) {
            SDL_snprintf(message, capacity, "Not enough memory for the sound synthesizer.");
            return false;
        }
        v2_sound_attach(s->sound, &s->machine);
        V2_LOGI(LOG_TAG, "sound: YM2151 (ymfm) and MSM6258 ADPCM, %d Hz stereo", V2_SOUND_RATE);
    }
    if (opt->wav_path != NULL) {
        if (!v2_wav_open(&s->wav, opt->wav_path, V2_SOUND_RATE, V2_SOUND_CHANNELS)) {
            SDL_snprintf(message, capacity, "The sound file %s cannot be created: %s.",
                         opt->wav_path, strerror(errno));
            return false;
        }
        s->wav_open = true;
        V2_LOGI(LOG_TAG, "sound recorded to %s", opt->wav_path);
    }
    if (opt->states) {
        s->state_thumbnail =
            calloc((size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT, sizeof *s->state_thumbnail);
    }
    if (!start_inputs(s, message, capacity)) {
        return false;
    }
    if (opt->state_in != NULL && !load_state_file(s, opt->state_in, message, capacity)) {
        s->state_failed = true;
        return false;
    }
    return true;
}

/* Hands the sound of the frame just run to the audio device and to the WAV file. */
static void deliver_sound(session *s)
{
    const int16_t *samples;
    size_t frames;

    s->frame_silent = true;
    if (s->sound == NULL) {
        return;
    }
    frames = v2_sound_render(s->sound, &samples);
    if (frames == 0) {
        return;
    }
    s->frame_silent = v2_sound_silent(samples, frames * V2_SOUND_CHANNELS);
    if (s->wav_open && !v2_wav_write(&s->wav, samples, frames) && !s->wav.full) {
        V2_LOGW(LOG_TAG, "cannot write to %s: the sound recording stops", s->opt->wav_path);
        v2_wav_close(&s->wav);
        s->wav_open = false;
    }
    v2_audio_queue(s->audio, samples, frames, s->fast || (s->blank && s->frame_silent));
}

static void close_wav(session *s)
{
    if (s->wav_open) {
        const double seconds = (double)s->wav.frames / V2_SOUND_RATE;

        s->wav_open = false;
        if (s->wav.full) {
            V2_LOGW(LOG_TAG, "%s reached the 4 GiB limit of the WAV format", s->opt->wav_path);
        }
        if (v2_wav_close(&s->wav)) {
            V2_LOGI(LOG_TAG, "%.1f s of sound written to %s", seconds, s->opt->wav_path);
        } else {
            V2_LOGW(LOG_TAG, "the sound file %s could not be completed", s->opt->wav_path);
        }
    }
}

/* --dump-memory: a memory range read without side effects (unreadable bytes as $FF). */
static void dump_memory(session *s)
{
    const options *opt = s->opt;
    uint8_t *data = malloc(opt->dump_memory_length);
    unsigned unreadable = 0;

    if (data == NULL) {
        return;
    }
    for (uint32_t i = 0; i < opt->dump_memory_length; ++i) {
        if (!v2_machine_peek(&s->machine, opt->dump_memory_start + i, &data[i])) {
            data[i] = 0xFF;
            ++unreadable;
        }
    }
    if (v2_fs_write_file(opt->dump_memory_path, data, opt->dump_memory_length)) {
        V2_LOGI(LOG_TAG, "memory $%06X-$%06X at frame %llu written to %s%s",
                (unsigned)opt->dump_memory_start,
                (unsigned)(opt->dump_memory_start + opt->dump_memory_length - 1),
                (unsigned long long)s->machine.raster.frame, opt->dump_memory_path,
                unreadable != 0 ? " (some addresses cannot be read: $FF)" : "");
    } else {
        V2_LOGW(LOG_TAG, "cannot write %s", opt->dump_memory_path);
    }
    free(data);
}

static void end_session(session *s, double seconds)
{
    end_inputs(s);
    if (s->opt != NULL && s->opt->state_out != NULL && s->hle != NULL) {
        if (write_state_file(s, s->opt->state_out)) {
            V2_LOGI(LOG_TAG, "the state of the game at frame %llu (scene %u) written to %s",
                    (unsigned long long)s->state_frame, s->state_stage, s->opt->state_out);
        } else {
            V2_LOGW(LOG_TAG, "no state of the game written to %s: %s", s->opt->state_out,
                    s->state_valid ? strerror(errno) : "none was taken (never in the action)");
        }
    }
    if (s->opt != NULL && s->opt->states) {
        V2_LOGI(LOG_TAG, "states of the game: %llu taken", (unsigned long long)s->states_taken);
    }
    if (s->hle != NULL && s->opt->title_music) {
        /* The title screen's music: the state of its machine says nothing of a game. */
        V2_LOGI(LOG_TAG, "the title screen's music: %llu frames emulated",
                (unsigned long long)s->machine.raster.frame);
        v2_hle_shutdown(s->hle, NULL);
        v2_hle_destroy(s->hle);
        s->hle = NULL;
    }
    if (s->hle != NULL) {
        const v2_m68k_cpu *cpu = &s->machine.cpu;
        uint64_t hits;
        uint64_t misses;

        if (s->opt->screenshot_path != NULL) {
            save_picture(s, s->opt->screenshot_path);
        }
        if (s->opt->raw_screenshot_path != NULL) {
            save_raw_view(s, s->opt->raw_screenshot_path);
        }
        if (s->opt->dump_ram_path != NULL) {
            if (v2_fs_write_file(s->opt->dump_ram_path, s->machine.ram, s->machine.ram_size)) {
                V2_LOGI(LOG_TAG, "main memory at frame %llu written to %s",
                        (unsigned long long)s->machine.raster.frame, s->opt->dump_ram_path);
            } else {
                V2_LOGW(LOG_TAG, "cannot write %s", s->opt->dump_ram_path);
            }
        }
        if (s->opt->dump_memory_path != NULL) {
            dump_memory(s);
        }
        V2_LOGI(LOG_TAG, "state at the end of the session:");
        v2_hle_log_state(s->hle);
        v2_machine_log_sound_summary(&s->machine);
        if (s->sound != NULL) {
            v2_sound_log_summary(s->sound);
        }
        v2_m68k_cache_stats(cpu, &hits, &misses);
        {
            const uint64_t instructions = cpu->instructions + cpu->native_instructions;

            V2_LOGI(LOG_TAG,
                    "emulated %llu frames, %.2f s of machine time, %llu instructions, %llu "
                    "cycles; %.1f million instructions per second of real time",
                    (unsigned long long)s->machine.raster.frame,
                    (double)cpu->cycles / (double)V2_CPU_CLOCK_HZ,
                    (unsigned long long)instructions, (unsigned long long)cpu->cycles,
                    seconds > 0 ? (double)instructions / seconds / 1e6 : 0.0);
        }
        if (s->native != NULL) {
            v2_native_log_summary(s->native);
        }
        V2_LOGI(LOG_TAG, "decoding cache: %llu hits, %llu misses", (unsigned long long)hits,
                (unsigned long long)misses);
        if (s->video != NULL) {
            int width;
            int height;
            int pitch;

            v2_video_picture(s->video, &width, &height, &pitch);
            V2_LOGI(LOG_TAG, "video: %llu pictures completed, last one %dx%d",
                    (unsigned long long)v2_video_frame_count(s->video), width, height);
            if (v2_video_split_page_frames(s->video) != 0) {
                V2_LOGW(LOG_TAG, "video: planes of a page set apart in %llu frames",
                        (unsigned long long)v2_video_split_page_frames(s->video));
            }
        }
        v2_hle_shutdown(s->hle, s->trace_path[0] != '\0' ? s->trace_path : NULL);
        v2_hle_destroy(s->hle);
        s->hle = NULL;
    }
    close_wav(s);
    v2_sound_destroy(s->sound);
    s->sound = NULL;
    v2_native_destroy(s->native);
    s->native = NULL;
    if (s->machine_ready) {
        v2_machine_set_line_hook(&s->machine, NULL, NULL);
        v2_machine_destroy(&s->machine);
        s->machine_ready = false;
    }
    v2_video_destroy(s->video);
    s->video = NULL;
    v2_disk_set_close(&s->disks);
    v2_blob_free(&s->state);
    v2_blob_free(&s->state_next);
    free(s->state_thumbnail);
    s->state_thumbnail = NULL;
    s->state_valid = false;
}

/*
 * The title screen's music heard to its end, looked at after each frame:
 * every track ended (valis2/title_music.h) and the sound silent for
 * TITLE_QUIET_FRAMES, longer than what the audio device keeps queued (the end
 * of its last notes is heard before the sound stops). Logged once.
 */
static bool title_music_heard(session *s)
{
    const uint64_t frame = s->machine.raster.frame;

    if (!s->frame_silent && s->title_sound == 0) {
        s->title_sound = frame;
        V2_LOGI(LOG_TAG, "the title screen's music: first sound at frame %llu",
                (unsigned long long)frame);
    }
    if (!v2_title_music_ended(s->machine.ram, s->machine.ram_size) || !s->frame_silent) {
        s->title_quiet = 0;
        return false;
    }
    if (s->title_quiet == 0) {
        s->title_quiet = frame;
    }
    if (frame - s->title_quiet < TITLE_QUIET_FRAMES) {
        return false;
    }
    V2_LOGI(LOG_TAG, "the title screen's music: heard to its end, frames %llu to %llu (%.1f s)",
            (unsigned long long)s->title_sound, (unsigned long long)s->title_quiet,
            (double)(s->title_quiet - s->title_sound) / v2_machine_frame_rate(&s->machine));
    return true;
}

/* Runs one emulated frame, drawn or not; returns false once the machine has stopped. */
static bool run_frame(session *s, bool draw)
{
    if (v2_hle_stopped(s->hle)) {
        if (!s->stop_logged) {
            s->stop_logged = true;
            V2_LOGW(LOG_TAG, "emulation stopped at frame %llu: %s",
                    (unsigned long long)s->machine.raster.frame, v2_hle_stop_reason(s->hle));
        }
        return false;
    }
    if (s->resumed) {
        /* Taken up from a state, in a frame whose inputs were given before it was taken. */
        s->resumed = false;
    } else {
        sync_inputs(s);
        v2_hle_begin_frame(s->hle);
    }
    v2_video_set_drawing(s->video, draw || capture_wanted(s, s->machine.raster.frame + 1));
    v2_machine_run_frame(&s->machine);
    deliver_sound(s);
    save_captures(s);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Window mode
 */

/*
 * A host key pressed or released; the game gets it before the next frame (by
 * the phase of the game). Each host key keeps the control of its press until
 * its release (the keys of the actions may change in between).
 */
static void set_host_key(session *s, SDL_Scancode scancode, bool down)
{
    if (down && s->bindings != NULL) {
        const v2_host_controls control = v2_keymap_control(s->bindings, scancode);

        if (control != 0) {
            V2_LOGD("input", "host scancode %d gives control $%06llX", (int)scancode,
                    (unsigned long long)control);
        }
        s->key_controls[scancode] = control;
        return;
    }
    s->key_controls[scancode] = 0;
}

/* Every host key let go (their key-up events go elsewhere: another window, the menu). */
static void release_host_keys(session *s)
{
    SDL_memset(s->key_controls, 0, sizeof s->key_controls);
    s->fast = false;
}

/* Logs the letters that the host layout puts elsewhere than QWERTY does. */
static void log_keyboard_layout(void)
{
    bool moved[26] = {false};
    char list[2 * 26 + 1];
    size_t length = 0;

    for (int scancode = 0; scancode < SDL_SCANCODE_COUNT; ++scancode) {
        const SDL_Keycode key = SDL_GetKeyFromScancode((SDL_Scancode)scancode, SDL_KMOD_NONE, true);

        if (key >= SDLK_A && key <= SDLK_Z && (Uint32)(scancode - SDL_SCANCODE_A) != key - SDLK_A) {
            moved[key - SDLK_A] = true;
        }
    }
    for (unsigned letter = 0; letter < 26; ++letter) {
        if (moved[letter]) {
            list[length++] = (char)('A' + letter);
            list[length++] = ' ';
        }
    }
    list[length > 0 ? length - 1 : 0] = '\0';
    if (length == 0) {
        V2_LOGI("input", "keyboard: letters where QWERTY has them");
    } else {
        V2_LOGI("input", "keyboard: letters follow the host layout, which moves %s", list);
    }
}

/*
 * The program with its window: the menu, the games started from it, the
 * settings, the window, the sound device and the gamepads, which outlive
 * the games.
 *
 * A game made in the menu is kept (frontend/games.h): its directory holds its
 * settings and the sectors the game writes; as it is left (the main menu,
 * Quit, the window closed), the picture on the screen and what the menu
 * shows of it are written there. valis2_dev keeps none.
 *
 * While the start menu shows and no game is under way, the session plays the
 * music of the game's title screen, once (valis2/title_music.h).
 *
 * A game made with its savestates (frontend/savestates.h) has five slots in
 * its directory. A slot is saved from the last state of the game taken (the
 * start of the frame of the action under way), so during the action only; it
 * is loaded as the game is continued, by a new session started from it, the
 * state of the game as it was written first (it is taken up again from there
 * when the slot cannot be read).
 */
typedef struct app {
    options base;      /* every game's options: the command line's, or the defaults */
    options run;       /* those of the game under way */
    options title_run; /* those of the title screen's music */
    bool title_music;  /* s plays the title screen's music behind the start menu */
    char game_language[V2_SETTINGS_CODE];
    bool first_game; /* the next game is the first: it takes the command line's automation */
    v2_settings settings;
    char settings_path[PATH_CAPACITY]; /* where they are kept (empty: not kept) */
    char games_root[PATH_CAPACITY];    /* where the games are kept (empty: not kept) */
    v2_game game;                      /* the game under way (number 0: not kept) */
    bool music_mode;                   /* the game under way is the music mode */
    char game_dir[PATH_CAPACITY];      /* its directory, where its sectors go */
    char state_path[PATH_CAPACITY];    /* the state it is taken up again from */
    Uint64 play_ns;                    /* how long it was played in this run */
    v2_menu_game *games;               /* the games to continue, for the menu */
    uint32_t *thumbnails;              /* theirs, V2_THUMBNAIL_WIDTH x HEIGHT each */
    size_t game_count;
    v2_menu_slot slots[V2_SAVESTATE_SLOTS]; /* the savestates of the game under way, for the menu */
    uint32_t *slot_thumbnails;              /* theirs, V2_THUMBNAIL_WIDTH x HEIGHT each */
    v2_menu menu;
    bool menu_open;
    uint8_t *font;   /* character ROM image the menu is drawn with, NULL without fonts */
    uint32_t *layer; /* the menu's picture */
    v2_tutorial tutorial; /* the tutorial of the game under way's language */
    v2_facts *facts;      /* what it shows of the game under way (NULL: nothing) */
    v2_display *display;
    v2_audio *audio;
    v2_gamepads gamepads;
    session *s;
    bool playing;        /* a game is under way in s */
    bool inactive;       /* the window in the background: the game paused */
    bool pause_inactive; /* the game paused in the background (not for automated runs) */
    bool skip_blank;     /* the game's black silent frames run at full speed (blank.h) */
    Uint64 game_start_ns;
    int stick_x, stick_y; /* the left stick's direction in the menu (-1, 0, 1) */
    bool trigger[2];      /* the gamepads' left and right triggers pressed */
    uint64_t checks_failed; /* replay checkpoints that differed, in all the games */
} app;

static void settings_keep(app *a)
{
    if (a->settings_path[0] == '\0') {
        return;
    }
    if (!v2_settings_save(&a->settings, a->settings_path)) {
        V2_LOGW(LOG_TAG, "cannot write the settings to %s", a->settings_path);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The keys and buttons of Yuko's actions
 */

/* A key's name, as the host layout prints it. */
static void key_name_of(unsigned scancode, char *out, size_t capacity)
{
    const char *name = NULL;

    if (scancode == SDL_SCANCODE_RETURN) {
        name = "Enter";
    } else if (scancode == SDL_SCANCODE_KP_ENTER) {
        name = "Keypad Enter";
    } else {
        const SDL_Keycode key = SDL_GetKeyFromScancode((SDL_Scancode)scancode, SDL_KMOD_NONE, false);

        name = key != SDLK_UNKNOWN ? SDL_GetKeyName(key) : NULL;
    }
    if (name == NULL || name[0] == '\0') {
        name = SDL_GetScancodeName((SDL_Scancode)scancode);
    }
    SDL_strlcpy(out, name != NULL ? name : "", capacity);
}

/* What the program does with a key an action may take away from it (NULL: nothing). */
static const char *key_use_of(unsigned scancode)
{
    SDL_Keycode key;

    switch (scancode) {
    case SDL_SCANCODE_BACKSPACE:
        return "no longer opens the menu (Esc does)";
    case SDL_SCANCODE_TAB:
        return "no longer runs the game fast";
    default:
        break;
    }
    key = SDL_GetKeyFromScancode((SDL_Scancode)scancode, SDL_KMOD_NONE, true);
    if (key == SDLK_F11) {
        return "no longer switches to fullscreen";
    }
    if (key == SDLK_L || key == SDLK_S) {
        return "no longer opens the savestates";
    }
    return NULL;
}

/* A key an action takes (it is not the program's any more). */
static bool key_bound(const app *a, SDL_Scancode scancode)
{
    v2_action action;
    unsigned slot;

    return v2_bindings_find_key(&a->settings.controls, (unsigned)scancode, &action, &slot);
}

static bool button_bound(const app *a, v2_pad_button button)
{
    v2_action action;
    unsigned slot;

    return v2_bindings_find_button(&a->settings.controls, button, &action, &slot);
}

/* The keys and the button that open the savestates' grid, those no action takes ("L / LB"). */
static void shortcut_names(const app *a, SDL_Keycode key, v2_pad_button button, char *out,
                           size_t capacity)
{
    const SDL_Scancode scancode = SDL_GetScancodeFromKey(key, NULL);
    const bool key_free = scancode == SDL_SCANCODE_UNKNOWN || !key_bound(a, scancode);
    const bool button_free = !button_bound(a, button);
    const char *letter = key == SDLK_L ? "L" : "S";

    SDL_snprintf(out, capacity, "%s%s%s", key_free ? letter : "",
                 key_free && button_free ? " / " : "",
                 button_free ? v2_pad_button_name(button) : "");
}

/* The menu told which keys open the savestates' grid. */
static void shortcuts_refresh(app *a)
{
    char load[16];
    char save[16];

    shortcut_names(a, SDLK_L, V2_PAD_LB, load, sizeof load);
    shortcut_names(a, SDLK_S, V2_PAD_RB, save, sizeof save);
    v2_menu_set_shortcuts(&a->menu, load, save);
}

/*
 * The keys printed X and Z found again on the host layout (the defaults of
 * the attack and magic); true when they moved.
 */
static bool controls_layout(app *a)
{
    v2_bindings *b = &a->settings.controls;
    const unsigned x = b->layout_x;
    const unsigned z = b->layout_z;

    v2_bindings_set_layout(b, (unsigned)SDL_GetScancodeFromKey(SDLK_X, NULL),
                           (unsigned)SDL_GetScancodeFromKey(SDLK_Z, NULL));
    shortcuts_refresh(a);
    return b->layout_x != x || b->layout_z != z;
}

/* Yuko's keys and buttons in the log. */
static void log_controls(const app *a, const char *why)
{
    const v2_bindings *b = &a->settings.controls;
    char line[768];
    size_t length = 0;

    line[0] = '\0';
    for (unsigned action = 0; action < V2_ACTIONS && length + 1 < sizeof line; ++action) {
        char names[2][48];

        for (unsigned slot = 0; slot < V2_BINDING_SLOTS; ++slot) {
            if (b->keys[action][slot] != 0) {
                key_name_of(b->keys[action][slot], names[slot], sizeof names[slot]);
            } else {
                SDL_strlcpy(names[slot], "-", sizeof names[slot]);
            }
        }
        length += (size_t)SDL_snprintf(line + length, sizeof line - length, "%s%s %s, %s | %s, %s%s",
                                       action == 0 ? "" : "; ", v2_action_name((v2_action)action),
                                       names[0], names[1], v2_pad_button_name(b->buttons[action][0]),
                                       v2_pad_button_name(b->buttons[action][1]),
                                       b->keys_chosen[action] || b->buttons_chosen[action]
                                           ? " (chosen)"
                                           : "");
    }
    V2_LOGI("input", "controls %s: %s", why, line);
}

/* The settings that apply at once: the volume, fullscreen. */
static void settings_apply(app *a)
{
    v2_audio_set_volume(a->audio, (float)a->settings.volume / 100.0f);
    v2_display_set_fullscreen(a->display, a->settings.fullscreen);
}

typedef struct language_list {
    char codes[V2_MENU_LANGUAGES][V2_SETTINGS_CODE];
    unsigned count;
} language_list;

static bool collect_language(void *context, const char *name, bool is_dir)
{
    language_list *list = context;

    if (is_dir && list->count < V2_MENU_LANGUAGES && strlen(name) < V2_SETTINGS_CODE &&
        v2_language_code_valid(name)) {
        SDL_strlcpy(list->codes[list->count++], name, V2_SETTINGS_CODE);
    }
    return true;
}

/* The languages of the lang directory, for the menu. */
static void menu_languages(app *a)
{
    char root[PATH_CAPACITY];
    language_list list;

    if (a->base.lang_dir != NULL) {
        SDL_strlcpy(root, a->base.lang_dir, sizeof root);
    } else if (!v2_language_find_root(root, sizeof root)) {
        V2_LOGI(LOG_TAG, "menu: no lang directory, the texts of the game only");
        return;
    }
    SDL_zero(list);
    v2_fs_list_dir(root, collect_language, &list);
    for (unsigned i = 0; i < list.count; ++i) {
        v2_language language;

        if (v2_language_open(&language, root, list.codes[i], NULL, NULL)) {
            v2_menu_add_language(&a->menu, language.code, language.name);
            v2_language_close(&language);
        }
    }
    V2_LOGI(LOG_TAG, "menu: %u languages in %s", a->menu.language_count, root);
}

/* The character ROM image the menu is drawn with: a dump, or the BDF fonts. */
static void load_menu_font(app *a)
{
    char path[PATH_CAPACITY];
    char rom_dir[PATH_CAPACITY];
    v2_cgrom_report report;
    bool loaded = false;

    a->font = calloc(1, V2_CGROM_IMAGE_SIZE);
    if (a->font == NULL) {
        return;
    }
    if (a->base.cgrom_path != NULL) {
        loaded = v2_cgrom_load_dump(a->font, a->base.cgrom_path, &report);
    } else {
        if ((a->base.rom_dir != NULL || v2_disk_set_find_rom_dir(rom_dir, sizeof rom_dir)) &&
            v2_path_join(path, sizeof path, a->base.rom_dir != NULL ? a->base.rom_dir : rom_dir,
                         CGROM_FILE_NAME) &&
            v2_fs_is_file(path)) {
            loaded = v2_cgrom_load_dump(a->font, path, &report);
        }
        if (!loaded) {
            beside_executable(CGROM_FILE_NAME, path, sizeof path);
            loaded = v2_fs_is_file(path) && v2_cgrom_load_dump(a->font, path, &report);
        }
    }
    if (!loaded) {
        if (a->base.font_dir != NULL) {
            SDL_strlcpy(path, a->base.font_dir, sizeof path);
            loaded = v2_cgrom_build_from_bdf_dir(a->font, path, &report);
        } else if (find_font_dir(path, sizeof path)) {
            loaded = v2_cgrom_build_from_bdf_dir(a->font, path, &report);
        }
    }
    if (!loaded) {
        V2_LOGW(LOG_TAG, "menu: no fonts, drawn as plain text");
        free(a->font);
        a->font = NULL;
        return;
    }
    /*
     * The Latin-1 letters (the tutorial's accents) in the half-width cells of
     * their codes, which the menu draws nothing else with.
     */
    if (a->base.font_dir != NULL) {
        SDL_strlcpy(path, a->base.font_dir, sizeof path);
    } else if (!find_font_dir(path, sizeof path)) {
        return;
    }
    {
        enum { FIRST = 0xA1, COUNT = 0x100 - FIRST };
        uint32_t points[COUNT];
        uint8_t codes[COUNT];
        unsigned placed;

        for (unsigned i = 0; i < COUNT; ++i) {
            points[i] = FIRST + i;
            codes[i] = (uint8_t)(FIRST + i);
        }
        memset(a->font + V2_CGROM_HALF16 + FIRST * 16u, 0, COUNT * 16u);
        placed = v2_cgrom_add_extra_half(a->font, path, points, codes, COUNT);
        a->menu.latin1 = placed != 0;
        V2_LOGI(LOG_TAG, "menu: %u Latin-1 letters from the fonts of %s", placed, path);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The tutorial
 */

/* A byte of the machine's memory, read without an access (valis2/facts.h). */
static uint8_t facts_peek(void *context, uint32_t address)
{
    const session *s = context;
    uint8_t value = 0;

    return v2_machine_peek(&s->machine, address, &value) ? value : 0;
}

/* The tutorial of the game's language (else the English one): none in the music mode. */
static void tutorial_load(app *a)
{
    char root[PATH_CAPACITY];
    char path[PATH_CAPACITY];
    const char *codes[2];

    v2_tutorial_free(&a->tutorial);
    if (a->facts != NULL) {
        v2_facts_clear(a->facts);
    }
    v2_menu_set_tutorial(&a->menu, NULL, NULL);
    if (a->music_mode) {
        return;
    }
    if (a->base.lang_dir != NULL) {
        SDL_strlcpy(root, a->base.lang_dir, sizeof root);
    } else if (!v2_language_find_root(root, sizeof root)) {
        V2_LOGI(LOG_TAG, "tutorial: no lang directory, no tutorial");
        return;
    }
    codes[0] = a->game.language[0] != '\0' ? a->game.language : V2_LANGUAGE_DEFAULT;
    codes[1] = "en";
    for (unsigned i = 0; i < 2; ++i) {
        char dir[PATH_CAPACITY];

        if (v2_path_join(dir, sizeof dir, root, codes[i]) &&
            v2_path_join(path, sizeof path, dir, V2_TUTORIAL_FILE_NAME) && v2_fs_is_file(path) &&
            v2_tutorial_load(&a->tutorial, path, language_file_report, NULL)) {
            V2_LOGI(LOG_TAG, "tutorial: %s", path);
            v2_menu_set_tutorial(&a->menu, &a->tutorial, a->facts);
            return;
        }
    }
    V2_LOGI(LOG_TAG, "tutorial: none for the language %s, nor in English", codes[0]);
}

/*
 * During the action: Yuko's state known from then on, the gems and the icons
 * read once, the status bar taken from each picture shown (unless faded).
 */
static void facts_note(app *a)
{
    v2_facts *f = a->facts;
    int width;
    int height;
    int pitch;
    const uint32_t *picture;

    if (f == NULL || !a->playing || a->music_mode || v2_phase_now() != V2_PHASE_ACT) {
        return;
    }
    if (!f->known) {
        v2_facts_read_state(f, facts_peek, a->s);
    }
    if (!f->pictures) {
        v2_facts_read_pictures(f, facts_peek, a->s);
    }
    picture = v2_video_picture(a->s->video, &width, &height, &pitch);
    v2_facts_take_bar(f, picture, width, height, pitch);
}

/* As the menu opens over a game: what the tutorial shows of it, as it is now. */
static void facts_refresh(app *a)
{
    v2_facts *f = a->facts;

    if (f == NULL || !a->playing || a->music_mode) {
        return;
    }
    facts_note(a);
    if (f->known) {
        v2_facts_read_state(f, facts_peek, a->s);
    }
    if (v2_phase_now() == V2_PHASE_ACT) {
        v2_facts_read_pictures(f, facts_peek, a->s);
    }
}

/* The picture at the top of the start menu, beside the program; without it, the game's name. */
static void load_artwork(app *a)
{
    char path[PATH_CAPACITY];
    int width;
    int height;

    beside_executable(ARTWORK_FILE_NAME, path, sizeof path);
    if (!v2_fs_is_file(path)) {
        V2_LOGI(LOG_TAG, "menu: no picture (%s), the game's name instead", path);
        return;
    }
    if (v2_display_load_artwork(a->display, path, &width, &height)) {
        v2_menu_set_artwork(&a->menu, width, height);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The games kept
 */

static void games_free(app *a)
{
    free(a->games);
    free(a->thumbnails);
    a->games = NULL;
    a->thumbnails = NULL;
    a->game_count = 0;
    v2_menu_set_games(&a->menu, NULL, 0);
}

/* The games to continue read again, with their thumbnails, for the menu. */
static void games_refresh(app *a)
{
    v2_game *games;
    size_t count = 0;
    const size_t thumbnail_size = (size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT;

    games_free(a);
    if (a->games_root[0] == '\0') {
        return;
    }
    games = v2_games_list(a->games_root, &count);
    if (games == NULL) {
        return;
    }
    a->games = calloc(count, sizeof *a->games);
    a->thumbnails = malloc(count * thumbnail_size * sizeof *a->thumbnails);
    if (a->games == NULL || a->thumbnails == NULL) {
        free(games);
        games_free(a);
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        uint32_t *thumbnail = a->thumbnails + i * thumbnail_size;
        char dir[PATH_CAPACITY];

        a->games[i].game = games[i];
        a->games[i].thumbnail =
            v2_thumbnail_read(a->games_root, games[i].number, thumbnail) ? thumbnail : NULL;
        if (games[i].savestates && v2_game_dir(a->games_root, games[i].number, dir, sizeof dir)) {
            a->games[i].savestates = v2_savestates_count(dir);
        }
    }
    free(games);
    a->game_count = count;
    v2_menu_set_games(&a->menu, a->games, (unsigned)count);
}

/* The settings and cheats of a game, for the log. */
static void describe_game(const v2_game *g, char *out, size_t capacity)
{
    char cheats[48];

    if (g->cheats) {
        SDL_snprintf(cheats, sizeof cheats, "cheats: act %u%s", g->start_act,
                     g->full_equipment ? ", full equipment" : "");
    } else {
        SDL_strlcpy(cheats, "no cheats", sizeof cheats);
    }
    SDL_snprintf(out, capacity, "gameplay %s, language %s, opening %s, %s, %s",
                 g->enhanced_gameplay ? "enhanced" : "classic", g->language,
                 g->skip_opening ? "skipped" : "played",
                 g->savestates ? "savestates" : "no savestates", cheats);
}

/* The scene of the action the game is in (what the menu shows of it). */
static void note_stage(app *a)
{
    if (a->playing && !a->music_mode && v2_phase_now() == V2_PHASE_ACT) {
        const unsigned stage = v2_phase_stage(a->s->machine.ram, a->s->machine.ram_size);

        if (stage != 0) {
            a->game.stage = stage;
        }
    }
}

/* The path of a file of the game under way's directory. */
static bool game_file(const app *a, const char *name, char *out, size_t capacity)
{
    return a->game_dir[0] != '\0' && v2_path_join(out, capacity, a->game_dir, name);
}

/* The picture on the screen as the game's thumbnail. */
static void keep_picture(app *a)
{
    int width;
    int height;
    int pitch;
    const uint32_t *picture = v2_video_picture(a->s->video, &width, &height, &pitch);
    uint32_t *thumbnail;

    if (picture == NULL || width <= 0 || height <= 0) {
        return;
    }
    thumbnail = malloc((size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT * sizeof *thumbnail);
    if (thumbnail != NULL) {
        v2_thumbnail_from_picture(picture, width, height, pitch, thumbnail);
        if (!v2_thumbnail_write(a->games_root, a->game.number, thumbnail)) {
            V2_LOGW(LOG_TAG, "game %04u: cannot write its thumbnail", a->game.number);
        }
        free(thumbnail);
    }
}

/*
 * The game under way left: the state of the game it is taken up again from
 * (the last one taken, at the start of a frame of the action), its picture
 * and scene then, and what the menu shows of it, written. A game never in the
 * action keeps the picture on the screen; a game taken up from a state and
 * left before another was taken keeps that state, its picture and scene.
 */
static void game_keep(app *a)
{
    session *s = a->s;
    char path[PATH_CAPACITY] = "";
    bool had_state;

    if (!a->playing || a->music_mode || a->game.number == 0) {
        return;
    }
    had_state = game_file(a, V2_STATE_FILE_NAME, path, sizeof path) && v2_fs_is_file(path);
    if (s->state_valid && path[0] != '\0') {
        if (write_state_file(s, path)) {
            a->game.stage = s->state_stage;
            if (s->state_thumbnail != NULL &&
                !v2_thumbnail_write(a->games_root, a->game.number, s->state_thumbnail)) {
                V2_LOGW(LOG_TAG, "game %04u: cannot write its thumbnail", a->game.number);
            }
            V2_LOGI(LOG_TAG,
                    "game %04u left at frame %llu: to be taken up again from frame %llu (scene "
                    "%u), %zu bytes",
                    a->game.number, (unsigned long long)s->machine.raster.frame,
                    (unsigned long long)s->state_frame, s->state_stage, s->state.size + 4u);
        } else {
            V2_LOGW(LOG_TAG, "game %04u: cannot write its state in %s: %s", a->game.number,
                    a->game_dir, strerror(errno));
        }
    } else if (had_state) {
        V2_LOGI(LOG_TAG, "game %04u left at frame %llu, before a state was taken: it keeps the "
                         "one it was taken up from",
                a->game.number, (unsigned long long)s->machine.raster.frame);
    } else {
        note_stage(a);
        keep_picture(a);
        V2_LOGI(LOG_TAG, "game %04u left at frame %llu, never in the action: it starts again",
                a->game.number, (unsigned long long)s->machine.raster.frame);
    }
    a->game.left = (int64_t)time(NULL);
    a->game.play_seconds += a->play_ns / SDL_NS_PER_SECOND;
    a->play_ns %= SDL_NS_PER_SECOND;
    if (!v2_game_write(a->games_root, &a->game)) {
        V2_LOGW(LOG_TAG, "game %04u: cannot write its file in %s: %s", a->game.number,
                a->game_dir, strerror(errno));
    }
}

/* A new game made of the choices of the menu: kept (its directory made), unless it cannot be. */
static void game_make(app *a, const v2_game *choices)
{
    char described[160];

    a->game = *choices;
    a->game.number = 0;
    a->game.created = (int64_t)time(NULL);
    describe_game(&a->game, described, sizeof described);
    if (a->games_root[0] == '\0') {
        V2_LOGI(LOG_TAG, "menu: a new game (%s), not kept", described);
        return;
    }
    if (!v2_game_create(a->games_root, &a->game)) {
        V2_LOGW(LOG_TAG, "menu: a new game (%s) that cannot be kept in %s: %s", described,
                a->games_root, strerror(errno));
        a->game.number = 0;
        return;
    }
    V2_LOGI(LOG_TAG, "menu: new game %04u (%s)", a->game.number, described);
}

/* ---------------------------------------------------------------------------------------------
 * The title screen's music
 */

/*
 * The music of the game's title screen, played once as the start menu shows:
 * a session of its own in s, the game booted with the opening's script that
 * plays it (valis2/title_music.h); its picture is never shown and it reads no
 * key. Nothing of a game's automation or saves, and always the rewritten
 * routines running (they take the script). Without an audio device, nothing.
 */
static void title_music_start(app *a)
{
    options *t = &a->title_run;
    char message[512];

    if (a->title_music || a->playing || a->audio == NULL) {
        return;
    }
    *t = a->base;
    t->title_music = true;
    t->record_path = NULL;
    t->replay_path = NULL;
    t->wav_path = NULL;
    t->press_count = 0;
    t->capture_count = 0;
    t->capture_every = 0;
    t->max_frames = 0;
    t->screenshot_path = NULL;
    t->raw_screenshot_path = NULL;
    t->dump_ram_path = NULL;
    t->dump_memory_path = NULL;
    t->state_in = NULL;
    t->state_out = NULL;
    t->states = false;
    t->trace = false;
    t->patch_path = NULL;
    t->no_image_save = false;
    t->lang = NULL;
    t->subtitles = NULL;
    t->stage = 0;
    t->developer_menu = false;
    t->full_equipment = false;
    t->skip_opening = false;
    t->music_mode = false;
    t->interpreter = false;
    t->native_check = false;
    t->rewrites = true;
    t->probes = false;
    t->run_rewrites = true;
    t->run_compared = false;
    V2_LOGI(LOG_TAG, "menu: the music of the title screen (%d.0B), played once",
            V2_TITLE_MUSIC_SONG);
    if (!start_session(a->s, t, message, sizeof message)) {
        V2_LOGW(LOG_TAG, "menu: no music of the title screen: %s", message);
        end_session(a->s, 0);
        return;
    }
    a->s->audio = a->audio;
    a->title_music = true;
    a->skip_blank = false; /* its rests are heard as long as they last */
}

/* The title screen's music ended (why: for the log), its session closed. */
static void title_music_end(app *a, const char *why)
{
    if (!a->title_music) {
        return;
    }
    V2_LOGI(LOG_TAG, "menu: the music of the title screen %s at frame %llu", why,
            (unsigned long long)a->s->machine.raster.frame);
    end_session(a->s, 0);
    a->title_music = false;
    v2_audio_pause(a->audio);
}

/* ---------------------------------------------------------------------------------------------
 * The games under way
 */

typedef enum game_kind {
    GAME_COMMAND_LINE, /* valis2_dev: the game of the command line */
    GAME_PLAY,         /* a game of the menu: a->game */
    GAME_MUSIC_MODE
} game_kind;

static void slots_refresh(app *a);

/*
 * Starts a game: the first one of the command line, a game of the menu, or
 * the music mode. A game of the menu is taken up again from one of its
 * savestates when slot_path is given; when that cannot be read (slot_failed
 * then true), from its state, where it was left.
 */
static bool game_start(app *a, game_kind kind, const char *slot_path, bool *slot_failed)
{
    options *g = &a->run;
    char message[512];
    bool started;

    title_music_end(a, "stopped as a game starts");
    *g = a->base;
    a->music_mode = kind == GAME_MUSIC_MODE;
    a->game_dir[0] = '\0';
    a->state_path[0] = '\0';
    if (kind != GAME_COMMAND_LINE) {
        g->state_in = NULL;       /* a game of the menu: its own state, if any (below) */
        g->no_image_save = true;  /* and its own saves only */
        /* The game's settings (the subtitles in the language of the texts). */
        if (kind == GAME_MUSIC_MODE) {
            v2_game_default(&a->game);
            SDL_strlcpy(a->game.language, a->settings.language, sizeof a->game.language);
        }
        SDL_strlcpy(a->game_language, a->game.language, sizeof a->game_language);
        g->lang = a->game_language;
        g->enhanced_gameplay = a->game.enhanced_gameplay;
        g->skip_opening = a->game.skip_opening && kind != GAME_MUSIC_MODE;
        g->music_mode = kind == GAME_MUSIC_MODE;
        g->developer_menu = false;
        /* Another act than the first: the main program's command line (its own feature). */
        g->stage = a->game.cheats && a->game.start_act > 1 ? v2_game_act_stage(a->game.start_act)
                                                           : 0;
        g->full_equipment = a->game.cheats && a->game.full_equipment;
        if (a->game.number != 0 && v2_game_dir(a->games_root, a->game.number, a->game_dir,
                                               sizeof a->game_dir)) {
            g->save_dir = a->game_dir; /* its own saves */
            g->states = true;          /* its states, the last one kept as it is left */
            if (game_file(a, V2_STATE_FILE_NAME, a->state_path, sizeof a->state_path) &&
                v2_fs_is_file(a->state_path)) {
                g->state_in = a->state_path; /* taken up again where it was left */
            }
            if (slot_path != NULL && kind == GAME_PLAY) {
                g->state_in = slot_path; /* or from one of its savestates */
            }
        }
        if (kind == GAME_MUSIC_MODE) {
            V2_LOGI(LOG_TAG, "menu: the music mode");
        } else {
            char described[160];

            describe_game(&a->game, described, sizeof described);
            if (a->game.number != 0) {
                V2_LOGI(LOG_TAG, "menu: game %04u (%s), its saves in %s", a->game.number,
                        described, a->game_dir);
            } else {
                V2_LOGI(LOG_TAG, "menu: a game not kept (%s)", described);
            }
        }
    } else {
        /* valis2_dev: the command line's game, its cheats in the menu. */
        v2_game_default(&a->game);
        a->game.enhanced_gameplay = g->enhanced_gameplay;
        if (g->lang != NULL) {
            SDL_strlcpy(a->game.language, g->lang, sizeof a->game.language);
        }
        a->game.skip_opening = g->skip_opening;
        a->game.cheats = true;
        a->game.full_equipment = g->full_equipment;
    }
    if (!a->first_game) {
        /* What automates a run belongs to the first game only. */
        g->record_path = NULL;
        g->replay_path = NULL;
        g->wav_path = NULL;
        g->press_count = 0;
        g->capture_count = 0;
        g->capture_every = 0;
        g->max_frames = 0;
        g->screenshot_path = NULL;
        g->raw_screenshot_path = NULL;
        g->dump_ram_path = NULL;
        g->dump_memory_path = NULL;
        g->state_out = NULL;
    }
    a->first_game = false;
    a->skip_blank = g->instant_loading;
    started = start_session(a->s, g, message, sizeof message);
    if (!started && a->s->state_failed && slot_path != NULL && g->state_in == slot_path) {
        /* A savestate that cannot be used: the game where it was left. */
        V2_LOGW(LOG_TAG, "%s", message);
        if (slot_failed != NULL) {
            *slot_failed = true;
        }
        end_session(a->s, 0);
        g->state_in = a->state_path[0] != '\0' && v2_fs_is_file(a->state_path) ? a->state_path
                                                                                : NULL;
        if (g->state_in != NULL) {
            V2_LOGI(LOG_TAG, "game %04u taken up again where it was left", a->game.number);
        }
        started = start_session(a->s, g, message, sizeof message);
    }
    if (!started && a->s->state_failed) {
        /* A state that cannot be used: the game starts again, with its settings and saves. */
        V2_LOGW(LOG_TAG, "%s It starts again from its beginning.", message);
        end_session(a->s, 0);
        g->state_in = NULL;
        started = start_session(a->s, g, message, sizeof message);
    }
    if (!started) {
        report_fatal(message, true);
        end_session(a->s, 0);
        return false;
    }
    a->s->gamepads = &a->gamepads;
    a->s->bindings = &a->settings.controls;
    a->s->audio = a->audio;
    if (a->audio == NULL && !a->s->wav_open && a->s->sound != NULL) {
        /* Nothing would hear or record it. */
        v2_sound_destroy(a->s->sound);
        a->s->sound = NULL;
    }
    a->playing = true;
    a->game_start_ns = SDL_GetTicksNS();
    a->play_ns = 0;
    tutorial_load(a);
    slots_refresh(a);
    return true;
}

/* The game under way ended (left, or another one starting): kept first. */
static void game_end(app *a)
{
    if (!a->playing) {
        return;
    }
    game_keep(a);
    end_session(a->s, (double)(SDL_GetTicksNS() - a->game_start_ns) / (double)SDL_NS_PER_SECOND);
    a->checks_failed += a->s->checks_failed;
    a->playing = false;
    a->music_mode = false;
    v2_menu_set_slots(&a->menu, NULL);
    v2_audio_pause(a->audio);
}

static void menu_show(app *a, bool in_game)
{
    if (!in_game) {
        games_refresh(a);
        title_music_start(a);
    } else {
        facts_refresh(a);
    }
    v2_menu_open(&a->menu, in_game, in_game && !a->music_mode ? &a->game : NULL);
    a->menu_open = true;
    a->stick_x = a->stick_y = 0;
    if (a->playing) {
        release_host_keys(a->s);
        v2_audio_pause(a->audio);
    }
}

static void menu_close(app *a)
{
    a->menu_open = false;
    if (a->playing) {
        /* The gamepads' buttons held go to the game once let go (the keys were let go). */
        v2_controls_hold_back(&a->s->controls,
                              v2_gamepads_controls(&a->gamepads, &a->settings.controls));
    }
}

/* A cheat over a game (a developer function of the game): its keys, during the action only. */
static void developer_function(app *a, v2_menu_event event)
{
    if (!a->playing || v2_phase_now() != V2_PHASE_ACT) {
        v2_menu_set_message(&a->menu, "Only while Yuko is playing");
        return;
    }
    if (event == V2_MENU_EVENT_REFILL_HEALTH) {
        hold_developer_keys(a->s, X68_H, X68_Y, "the health refilled from the menu");
    } else {
        hold_developer_keys(a->s, X68_M, X68_C, "the scene ended from the menu");
    }
    menu_close(a);
}

/* A game of the menu (or the music mode) started, the menu closed. */
static void menu_start(app *a, game_kind kind)
{
    game_end(a);
    if (game_start(a, kind, NULL, NULL)) {
        a->menu_open = false;
        /* The button that chose it, still held, goes to the game once let go. */
        v2_controls_hold_back(&a->s->controls,
                              v2_gamepads_controls(&a->gamepads, &a->settings.controls));
    } else {
        v2_menu_set_message(&a->menu, "The game could not start: see valis2.log");
    }
}

/* ---------------------------------------------------------------------------------------------
 * The savestates of the game under way
 */

/*
 * A slot is saved from the last state of the game taken, at most this many
 * frames old (the action goes on: one is taken at the start of each of its
 * frames, every one to four frames).
 */
enum { SLOT_STATE_AGE = 32 };

/* The game under way has its savestates: a game of the menu, kept, made with them. */
static bool game_has_slots(const app *a)
{
    return a->playing && !a->music_mode && a->game.savestates && a->game.number != 0 &&
           a->game_dir[0] != '\0';
}

/* The slots of the game under way read again, for the menu (none: the game has no savestates). */
static void slots_refresh(app *a)
{
    const size_t thumbnail_size = (size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT;
    v2_savestate saved[V2_SAVESTATE_SLOTS];
    bool pictured[V2_SAVESTATE_SLOTS];

    if (!game_has_slots(a)) {
        v2_menu_set_slots(&a->menu, NULL);
        return;
    }
    v2_savestates_read(a->game_dir, saved, a->slot_thumbnails, pictured);
    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS; ++i) {
        v2_menu_slot *slot = &a->slots[i];

        slot->savestate = saved[i];
        /* A slot without its words (format 0) is tried: it is refused if it cannot be read. */
        slot->usable = saved[i].used && (saved[i].format == 0 || saved[i].format == STATE_FORMAT);
        slot->thumbnail = pictured[i] ? a->slot_thumbnails + i * thumbnail_size : NULL;
    }
    v2_menu_set_slots(&a->menu, a->slots);
}

/* A slot can be saved to now: during the action, from a state just taken. */
static bool slot_saving_possible(const app *a)
{
    const session *s = a->s;

    return game_has_slots(a) && v2_phase_now() == V2_PHASE_ACT && s->state_valid &&
           s->state_refused == NULL && s->machine.raster.frame - s->state_frame <= SLOT_STATE_AGE;
}

/* The game under way saved in a slot (from 0): its last state, picture and words; back to it. */
static void slot_save(app *a, unsigned slot)
{
    session *s = a->s;
    const unsigned number = slot + 1;
    char path[PATH_CAPACITY];
    v2_savestate info;

    if (!slot_saving_possible(a)) {
        V2_LOGI(LOG_TAG, "game %04u: savestate %u not saved at frame %llu: not in the action",
                a->game.number, number, (unsigned long long)s->machine.raster.frame);
        v2_menu_set_message(&a->menu, "Savestates are made during the action only");
        return;
    }
    if (!v2_savestate_path(a->game_dir, number, V2_SAVESTATE_STATE, path, sizeof path) ||
        !write_state_file(s, path)) {
        V2_LOGW(LOG_TAG, "game %04u: cannot write savestate %u in %s: %s", a->game.number, number,
                a->game_dir, strerror(errno));
        v2_menu_set_message(&a->menu, "The savestate could not be written: see valis2.log");
        return;
    }
    if (v2_savestate_path(a->game_dir, number, V2_SAVESTATE_PICTURE, path, sizeof path)) {
        if (s->state_thumbnail == NULL) {
            v2_fs_remove_file(path); /* not that of the savestate replaced */
        } else if (!v2_thumbnail_write_file(path, s->state_thumbnail)) {
            V2_LOGW(LOG_TAG, "game %04u: cannot write the picture of savestate %u",
                    a->game.number, number);
        }
    }
    SDL_zero(info);
    info.used = true;
    info.made = (int64_t)time(NULL);
    info.stage = s->state_stage;
    info.play_seconds = a->game.play_seconds + a->play_ns / SDL_NS_PER_SECOND;
    SDL_strlcpy(info.version, V2_VERSION_STRING, sizeof info.version);
    info.format = STATE_FORMAT;
    if (!v2_savestate_write_info(a->game_dir, number, &info)) {
        V2_LOGW(LOG_TAG, "game %04u: cannot write the words of savestate %u", a->game.number,
                number);
    }
    V2_LOGI(LOG_TAG,
            "game %04u: savestate %u saved at frame %llu, the state of frame %llu (scene %u), "
            "%zu bytes",
            a->game.number, number, (unsigned long long)s->machine.raster.frame,
            (unsigned long long)s->state_frame, s->state_stage, s->state.size + 4u);
    slots_refresh(a);
    menu_close(a);
}

/*
 * The game under way taken up again from a slot (from 0): its state written
 * first (as it is left), then a new session started from the slot; when the
 * slot cannot be read, from that state, the menu telling it.
 */
static void slot_load(app *a, unsigned slot)
{
    const unsigned number = slot + 1;
    const Uint64 start_ns = SDL_GetTicksNS();
    char path[PATH_CAPACITY];
    bool slot_failed = false;

    if (!game_has_slots(a) ||
        !v2_savestate_path(a->game_dir, number, V2_SAVESTATE_STATE, path, sizeof path) ||
        !v2_fs_is_file(path)) {
        v2_menu_set_message(&a->menu, "This slot is empty");
        return;
    }
    V2_LOGI(LOG_TAG, "game %04u: savestate %u loaded at frame %llu", a->game.number, number,
            (unsigned long long)a->s->machine.raster.frame);
    game_keep(a);
    end_session(a->s, (double)(start_ns - a->game_start_ns) / (double)SDL_NS_PER_SECOND);
    a->checks_failed += a->s->checks_failed;
    a->playing = false;
    if (!game_start(a, GAME_PLAY, path, &slot_failed)) {
        menu_show(a, false);
        v2_menu_set_message(&a->menu, "The game could not start: see valis2.log");
        return;
    }
    V2_LOGI(LOG_TAG, "game %04u: %s in %.0f ms", a->game.number,
            slot_failed ? "savestate refused, taken up again where it was" : "savestate loaded",
            (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_MS);
    if (slot_failed) {
        /* The menu stays on the slots, over the game as it was. */
        v2_menu_set_message(&a->menu, "This savestate cannot be loaded: see valis2.log");
        return;
    }
    menu_close(a);
}

/* A slot (from 0) of the game under way emptied. */
static void slot_delete(app *a, unsigned slot)
{
    const unsigned number = slot + 1;

    if (!game_has_slots(a)) {
        return;
    }
    if (v2_savestate_delete(a->game_dir, number)) {
        V2_LOGI(LOG_TAG, "game %04u: savestate %u deleted", a->game.number, number);
    } else {
        V2_LOGW(LOG_TAG, "game %04u: savestate %u cannot be deleted: %s", a->game.number, number,
                strerror(errno));
        v2_menu_set_message(&a->menu, "The savestate could not be deleted");
    }
    slots_refresh(a);
}

static bool menu_event(app *a, v2_menu_event event);

/*
 * LB or L, RB or S, over a game with savestates: the grid of its slots, to
 * load one or to save in one, from the game or anywhere in its menu.
 */
static bool slots_key(app *a, bool save)
{
    if (!game_has_slots(a) || (a->menu_open && !a->menu.in_game)) {
        return true;
    }
    if (a->menu_open) {
        if (!menu_event(a, v2_menu_press(&a->menu, save ? V2_MENU_SAVE_MODE : V2_MENU_LOAD_MODE))) {
            return false;
        }
    } else {
        menu_show(a, true);
        v2_menu_show_slots(&a->menu, save, true);
    }
    if (save && !slot_saving_possible(a)) {
        v2_menu_set_message(&a->menu, "Savestates are made during the action only");
    }
    return true;
}

/* What the menu chose; false: quit. */
static bool menu_event(app *a, v2_menu_event event)
{
    switch (event) {
    case V2_MENU_EVENT_NEW_GAME:
        /* The choices of this game are those the next one starts from. */
        a->settings.enhanced_gameplay = a->menu.new_game.enhanced_gameplay;
        SDL_strlcpy(a->settings.language, a->menu.new_game.language, sizeof a->settings.language);
        a->settings.skip_opening = a->menu.new_game.skip_opening;
        a->settings.savestates = a->menu.new_game.savestates;
        settings_keep(a);
        game_end(a);
        game_make(a, &a->menu.new_game);
        menu_start(a, GAME_PLAY);
        return true;
    case V2_MENU_EVENT_CONTINUE:
        if (a->menu.chosen < a->menu.game_count) {
            game_end(a);
            a->game = a->menu.games[a->menu.chosen].game;
            menu_start(a, GAME_PLAY);
        }
        return true;
    case V2_MENU_EVENT_DELETE_GAME:
        if (a->menu.chosen < a->menu.game_count) {
            const unsigned number = a->menu.games[a->menu.chosen].game.number;

            if (v2_game_delete(a->games_root, number)) {
                V2_LOGI(LOG_TAG, "menu: game %04u deleted", number);
            } else {
                V2_LOGW(LOG_TAG, "menu: game %04u cannot be deleted: %s", number,
                        strerror(errno));
                v2_menu_set_message(&a->menu, "The game could not be deleted");
            }
            games_refresh(a);
        }
        return true;
    case V2_MENU_EVENT_MUSIC_MODE:
        menu_start(a, GAME_MUSIC_MODE);
        return true;
    case V2_MENU_EVENT_RESUME:
        menu_close(a);
        return true;
    case V2_MENU_EVENT_REFILL_HEALTH:
    case V2_MENU_EVENT_END_SCENE:
        developer_function(a, event);
        return true;
    case V2_MENU_EVENT_SAVE_STATE:
        slot_save(a, a->menu.slot);
        return true;
    case V2_MENU_EVENT_LOAD_STATE:
        slot_load(a, a->menu.slot);
        return true;
    case V2_MENU_EVENT_DELETE_STATE:
        slot_delete(a, a->menu.slot);
        return true;
    case V2_MENU_EVENT_END_GAME:
        game_end(a);
        menu_show(a, false);
        return true;
    case V2_MENU_EVENT_QUIT:
        V2_LOGI(LOG_TAG, "quit chosen in the menu");
        return false;
    case V2_MENU_EVENT_SETTINGS:
        settings_apply(a);
        settings_keep(a);
        return true;
    case V2_MENU_EVENT_CONTROLS:
        /* At once: the keys held keep what they gave until let go (the menu let them go). */
        settings_keep(a);
        shortcuts_refresh(a);
        log_controls(a, "changed");
        return true;
    case V2_MENU_EVENT_GAMEPLAY:
        if (a->playing && a->run.enhanced_gameplay != a->game.enhanced_gameplay) {
            char how[64];

            /* At once, from the next frame; kept with the game. */
            a->run.enhanced_gameplay = a->game.enhanced_gameplay;
            SDL_snprintf(how, sizeof how, " (the menu, frame %llu)",
                         (unsigned long long)a->s->machine.raster.frame);
            set_gameplay(a->s, a->run.enhanced_gameplay, how);
            if (a->game.number != 0 && !v2_game_write(a->games_root, &a->game)) {
                V2_LOGW(LOG_TAG, "game %04u: cannot write its file: %s", a->game.number,
                        strerror(errno));
            }
            if (a->s->recording) {
                V2_LOGW("input", "the recording keeps the gameplay it started with: its replay "
                                 "will not follow this game");
            }
        }
        return true;
    default:
        return true;
    }
}

static bool menu_key_of(SDL_Scancode scancode, v2_menu_key *key)
{
    switch (scancode) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_KP_8:
        *key = V2_MENU_UP;
        return true;
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_KP_2:
        *key = V2_MENU_DOWN;
        return true;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_KP_4:
        *key = V2_MENU_LEFT;
        return true;
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_KP_6:
        *key = V2_MENU_RIGHT;
        return true;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
        *key = V2_MENU_CONFIRM;
        return true;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE:
        *key = V2_MENU_BACK;
        return true;
    case SDL_SCANCODE_DELETE:
        *key = V2_MENU_DELETE;
        return true;
    default:
        return false;
    }
}

static bool pad_menu_key_of(Uint8 button, v2_menu_key *key)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        *key = V2_MENU_UP;
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        *key = V2_MENU_DOWN;
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        *key = V2_MENU_LEFT;
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        *key = V2_MENU_RIGHT;
        return true;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        *key = V2_MENU_CONFIRM;
        return true;
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_START:
    case SDL_GAMEPAD_BUTTON_BACK:
        *key = V2_MENU_BACK;
        return true;
    case SDL_GAMEPAD_BUTTON_NORTH:
        *key = V2_MENU_DELETE;
        return true;
    default:
        return false;
    }
}

/* The left stick in the menu: a key each time it leaves the middle in a direction. */
static bool stick_menu_key(app *a, Uint8 axis, Sint16 value, v2_menu_key *key)
{
    const int direction = value > STICK_THRESHOLD ? 1 : (value < -STICK_THRESHOLD ? -1 : 0);
    int *last;

    if (axis == SDL_GAMEPAD_AXIS_LEFTX) {
        last = &a->stick_x;
        *key = direction < 0 ? V2_MENU_LEFT : V2_MENU_RIGHT;
    } else if (axis == SDL_GAMEPAD_AXIS_LEFTY) {
        last = &a->stick_y;
        *key = direction < 0 ? V2_MENU_UP : V2_MENU_DOWN;
    } else {
        return false;
    }
    if (direction == *last) {
        return false;
    }
    *last = direction;
    return direction != 0;
}

/* A key of the keyboard; false: quit. */
static bool app_key(app *a, const SDL_KeyboardEvent *k)
{
    const bool down = k->type == SDL_EVENT_KEY_DOWN;
    session *s = a->s;
    /* A key an action takes is no longer the program's (but Esc and Alt+Enter). */
    const bool bound = k->scancode < SDL_SCANCODE_COUNT && key_bound(a, k->scancode);

    if (a->menu_open && v2_menu_waiting(&a->menu) != V2_MENU_WAIT_NONE) {
        /* The page of the controls waits: the key for its cell, or Esc to give up. */
        if (down && !k->repeat) {
            if (v2_menu_waiting(&a->menu) == V2_MENU_WAIT_KEY &&
                k->scancode != SDL_SCANCODE_ESCAPE && k->scancode < SDL_SCANCODE_COUNT) {
                return menu_event(a, v2_menu_take_key(&a->menu, (unsigned)k->scancode));
            }
            v2_menu_stop_waiting(&a->menu);
        }
        return true;
    }
    if (down && !k->repeat) {
        V2_LOGD("input", "key down: %s (scancode %d, modifiers 0x%04x)", SDL_GetKeyName(k->key),
                (int)k->scancode, (unsigned)k->mod);
        if ((k->key == SDLK_F11 && !bound) ||
            (k->key == SDLK_RETURN && (k->mod & SDL_KMOD_ALT) != 0)) {
            v2_display_toggle_fullscreen(a->display);
            return true;
        }
        /* L and S: the savestates, to load or to save (never given to the game). */
        if ((k->key == SDLK_L || k->key == SDLK_S) && !bound &&
            (k->mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0 && game_has_slots(a)) {
            return slots_key(a, k->key == SDLK_S);
        }
    }
    if (a->menu_open) {
        v2_menu_key key;

        /* The arrows repeat while held; the other keys do not. */
        if (down && menu_key_of(k->scancode, &key) && (!k->repeat || key <= V2_MENU_RIGHT)) {
            return menu_event(a, v2_menu_press(&a->menu, key));
        }
        return true;
    }
    if (!a->playing) {
        return true;
    }
    if (k->scancode == SDL_SCANCODE_ESCAPE || (k->scancode == SDL_SCANCODE_BACKSPACE && !bound)) {
        if (down && !k->repeat) {
            menu_show(a, true);
        }
        return true;
    }
    if (k->scancode == SDL_SCANCODE_TAB && !bound) {
        s->fast = down;
        return true;
    }
    if (!k->repeat && k->scancode < SDL_SCANCODE_COUNT) {
        set_host_key(s, k->scancode, down);
    }
    return true;
}

/* An event of the window, keyboard or gamepads; false: quit. */
static bool app_event(app *a, const SDL_Event *event)
{
    v2_menu_key key;

    if (v2_gamepads_event(&a->gamepads, event)) {
        return true;
    }
    switch (event->type) {
    case SDL_EVENT_QUIT:
        V2_LOGI(LOG_TAG, "quit requested");
        return false;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        return app_key(a, &event->key);
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        const Uint8 button = event->gbutton.button;
        const v2_pad_button pad = v2_gamepad_button((SDL_GamepadButton)button);

        if (a->menu_open && v2_menu_waiting(&a->menu) != V2_MENU_WAIT_NONE) {
            /* The page of the controls waits: the button for its cell, or Back to give up. */
            if (v2_menu_waiting(&a->menu) == V2_MENU_WAIT_BUTTON &&
                button != SDL_GAMEPAD_BUTTON_BACK) {
                if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ||
                    button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ||
                    button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
                    return menu_event(a, v2_menu_take_button(&a->menu, V2_PAD_NONE));
                }
                if (pad != V2_PAD_NONE) {
                    return menu_event(a, v2_menu_take_button(&a->menu, pad));
                }
                return true; /* (the guide button, the paddles: not for an action) */
            }
            v2_menu_stop_waiting(&a->menu);
            return true;
        }
        /* LB and RB: the savestates, to load or to save (never given to the game), unless taken. */
        if ((button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ||
             button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) &&
            !button_bound(a, pad)) {
            return slots_key(a, button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        }
        if (a->menu_open) {
            if (pad_menu_key_of(event->gbutton.button, &key)) {
                return menu_event(a, v2_menu_press(&a->menu, key));
            }
        } else if (a->playing && event->gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
            menu_show(a, true);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
            event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            /* A trigger pressed: the button awaited by the page of the controls. */
            const bool right = event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            const bool pressed = v2_gamepads_trigger(&a->gamepads, right);
            const bool now = pressed && !a->trigger[right];

            a->trigger[right] = pressed;
            if (now && a->menu_open && v2_menu_waiting(&a->menu) == V2_MENU_WAIT_BUTTON) {
                return menu_event(a, v2_menu_take_button(&a->menu, right ? V2_PAD_RT : V2_PAD_LT));
            }
            if (now && a->menu_open && v2_menu_waiting(&a->menu) == V2_MENU_WAIT_KEY) {
                v2_menu_stop_waiting(&a->menu);
            }
            return true;
        }
        if (a->menu_open && stick_menu_key(a, event->gaxis.axis, event->gaxis.value, &key)) {
            if (v2_menu_waiting(&a->menu) != V2_MENU_WAIT_NONE) {
                return true; /* the stick moves nothing while a key or a button is awaited */
            }
            return menu_event(a, v2_menu_press(&a->menu, key));
        }
        return true;
    case SDL_EVENT_KEYMAP_CHANGED:
        if (controls_layout(a)) {
            log_keyboard_layout();
            log_controls(a, "on the new layout");
        }
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (a->playing) {
            release_host_keys(a->s);
        }
        if (a->pause_inactive && !a->inactive) {
            a->inactive = true;
            v2_audio_pause(a->audio);
            V2_LOGI(LOG_TAG, "window in the background: paused");
        }
        return true;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (a->inactive) {
            a->inactive = false;
            V2_LOGI(LOG_TAG, "window in front again: going on");
        }
        return true;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: {
        const bool fullscreen = event->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;

        if (a->settings.fullscreen != fullscreen) {
            a->settings.fullscreen = fullscreen;
            settings_keep(a);
        }
        return true;
    }
    default:
        return true;
    }
}

/* The title bar of valis2_dev: the program under way, the frame, the speed. */
static void update_title(app *a, double rate, double speed)
{
    char where[64];
    char title[192];
    session *s = a->s;

    v2_hle_describe(s->hle, where, sizeof where);
    SDL_snprintf(title, sizeof title, "%s %s - %s - frame %llu - %.2f Hz - x%.2f", V2_PROJECT_TITLE,
                 V2_VERSION_STRING, where, (unsigned long long)s->machine.raster.frame, rate, speed);
    v2_display_set_title(a->display, title);
}

static void present(app *a)
{
    static char menu_lines[16][V2_MENU_COLUMNS + 1];
    const char *overlay[18];
    char stop_line[320];
    int lines = 0;
    const uint32_t *picture = NULL;
    const uint32_t *layer = NULL;
    v2_display_place artwork_place;
    const v2_display_place *artwork = NULL;
    int width = 0;
    int height = 0;
    int pitch = 0;

    if (a->playing) {
        picture = v2_video_picture(a->s->video, &width, &height, &pitch);
        if (v2_hle_stopped(a->s->hle)) {
            SDL_snprintf(stop_line, sizeof stop_line, "STOPPED: %s", v2_hle_stop_reason(a->s->hle));
            overlay[lines++] = stop_line;
        }
    }
    if (a->menu_open) {
        if (a->font != NULL) {
            v2_menu_place place;

            v2_menu_draw(&a->menu, a->font, a->layer);
            layer = a->layer;
            if (v2_menu_artwork_place(&a->menu, &place)) {
                artwork_place.x = place.x;
                artwork_place.y = place.y;
                artwork_place.width = place.width;
                artwork_place.height = place.height;
                artwork = &artwork_place;
            }
        } else {
            const size_t count = v2_menu_text(&a->menu, menu_lines, 16);

            for (size_t i = 0; i < count; ++i) {
                overlay[lines++] = menu_lines[i];
            }
        }
    } else if (a->inactive && a->playing) {
        overlay[lines++] = "Paused: the window is in the background";
    }
    v2_display_present(a->display, picture, width, height, pitch, layer, artwork, overlay, lines);
}

/* The picture of the frame last drawn is all black. */
static bool picture_black(const session *s)
{
    int width;
    int height;
    int pitch;
    const uint32_t *picture = v2_video_picture(s->video, &width, &height, &pitch);

    return v2_picture_black(picture, width, height, pitch);
}

static void blank_begin(session *s)
{
    s->blank = true;
    s->blank_start = s->machine.raster.frame;
    s->blank_start_ns = SDL_GetTicksNS();
}

static void blank_end(session *s)
{
    const uint64_t frames = s->machine.raster.frame - s->blank_start;

    s->blank = false;
    v2_log_write(frames >= BLANK_LOGGED_FRAMES ? V2_LOG_INFO : V2_LOG_DEBUG, LOG_TAG,
                 "frames %llu-%llu: nothing to see or hear, run at full speed in %.0f ms",
                 (unsigned long long)s->blank_start, (unsigned long long)s->machine.raster.frame,
                 (double)(SDL_GetTicksNS() - s->blank_start_ns) / 1e6);
}

/*
 * After a frame (drawn or not): a black picture with no sound begins a run of
 * blank frames (blank.h); a sound, or a picture that is not black, ends it.
 */
static void blank_track(session *s, bool drawn)
{
    if (!s->blank) {
        if (drawn && s->frame_silent && picture_black(s)) {
            blank_begin(s);
        }
    } else if (!s->frame_silent || (drawn && !picture_black(s))) {
        blank_end(s);
    }
}

/*
 * Black and silent frames run one after the other for a slice of host time,
 * every BLANK_CHECK_FRAMES-th drawn to see whether something shows; the run
 * ends with the first frame that sounds or the first picture that is not
 * black. False once the frame limit is reached.
 */
static bool run_blank_frames(app *a)
{
    session *s = a->s;
    const Uint64 start = SDL_GetTicksNS();

    for (unsigned i = 0; i < BLANK_MAX_FRAMES; ++i) {
        const bool draw = i % BLANK_CHECK_FRAMES == BLANK_CHECK_FRAMES - 1;

        if (!run_frame(s, draw)) {
            blank_end(s);
            return true;
        }
        if (a->run.max_frames > 0 && s->machine.raster.frame >= (uint64_t)a->run.max_frames) {
            V2_LOGI(LOG_TAG, "frame limit reached");
            blank_end(s);
            return false;
        }
        blank_track(s, draw);
        if (!s->blank ||
            SDL_GetTicksNS() - start >= (Uint64)BLANK_SLICE_MS * SDL_NS_PER_MS) {
            break;
        }
    }
    return true;
}

static void run_app(app *a)
{
    Uint64 pace_start_ns = SDL_GetTicksNS();
    uint64_t pace_frames = 0;
    uint64_t rate_frame = 0;
    Uint64 rate_start_ns = pace_start_ns;
    Uint64 loop_ns = pace_start_ns;
    bool running = true;
    bool paced_title = false;

    while (running) {
        SDL_Event event;
        bool game;
        bool title;
        bool advance;

        while (SDL_PollEvent(&event)) {
            if (!app_event(a, &event)) {
                running = false;
            }
        }
        if (!running) {
            break;
        }
        game = a->playing && !a->menu_open && !a->inactive;
        /* The title screen's music goes on behind the start menu, not in the background. */
        title = a->title_music && !a->inactive;
        advance = game || title;
        {
            /* The time played: the game going on (not paused, not behind the menu). */
            const Uint64 now = SDL_GetTicksNS();

            if (game) {
                a->play_ns += now - loop_ns;
            }
            loop_ns = now;
        }
        if (!advance || title != paced_title) {
            /* Paused, no game, or another session: the pacing starts again when it goes on. */
            pace_start_ns = SDL_GetTicksNS();
            pace_frames = 0;
            rate_start_ns = pace_start_ns;
            rate_frame = a->playing || a->title_music ? a->s->machine.raster.frame : 0;
            paced_title = title;
        } else {
            session *s = a->s;
            const double rate = v2_machine_frame_rate(&s->machine);
            Uint64 now = SDL_GetTicksNS();
            /* Frames due at the emulated frame rate since pacing started; only the last is drawn. */
            const uint64_t due =
                (uint64_t)((double)(now - pace_start_ns) * rate / (double)SDL_NS_PER_SECOND);
            unsigned count = 0;
            bool title_over = false;

            if (s->blank && !s->fast) {
                /* Nothing to see or hear: no waiting (blank.h). */
                running = run_blank_frames(a);
                pace_start_ns = SDL_GetTicksNS();
                pace_frames = 0;
            } else {
                if (s->fast) {
                    count = FAST_FRAMES_PER_UPDATE;
                } else if (due > pace_frames) {
                    count = (unsigned)SDL_min(due - pace_frames, (uint64_t)MAX_FRAMES_PER_UPDATE);
                }
                for (unsigned i = 0; i < count; ++i) {
                    /* The title screen's music: its picture is never shown. */
                    if (!run_frame(s, game && i + 1 == count)) {
                        title_over = title;
                        count = 0;
                        break;
                    }
                    ++pace_frames;
                    if (title && title_music_heard(s)) {
                        title_over = true;
                        count = 0;
                        break;
                    }
                    if (s->opt->max_frames > 0 &&
                        s->machine.raster.frame >= (uint64_t)s->opt->max_frames) {
                        V2_LOGI(LOG_TAG, "frame limit reached");
                        running = false;
                        count = 0;
                        break;
                    }
                }
                if (count != 0 && a->skip_blank && !s->fast) {
                    blank_track(s, true); /* the last frame, drawn */
                }
                if (s->fast || pace_frames + MAX_FRAMES_PER_UPDATE < due) {
                    /* Fell behind or ran ahead: restart the pacing from now. */
                    pace_start_ns = SDL_GetTicksNS();
                    pace_frames = 0;
                }
            }
            if (game) {
                note_stage(a);
                facts_note(a);
            }
            now = SDL_GetTicksNS();
            if (now - rate_start_ns >= SDL_NS_PER_SECOND) {
                const double seconds = (double)(now - rate_start_ns) / (double)SDL_NS_PER_SECOND;

                if (V2_DEVELOPER) {
                    update_title(a, rate,
                                 (double)(s->machine.raster.frame - rate_frame) / (rate * seconds));
                }
                rate_frame = s->machine.raster.frame;
                rate_start_ns = now;
            }
            if (title_over) {
                title_music_end(a, v2_hle_stopped(s->hle) ? "stopped with the machine"
                                                          : "played to its end");
            }
        }
        if (!v2_display_is_minimized(a->display)) {
            present(a);
        } else {
            SDL_Delay(10);
        }
        if (!v2_display_has_vsync(a->display) && !(advance && a->s->fast)) {
            SDL_Delay(advance ? 1 : 10);
        }
    }
}

/*
 * The settings at the start: those kept (valis2), or those of the command
 * line (valis2_dev, which keeps no game either).
 */
static void start_settings(app *a, options *opt)
{
    v2_settings_default(&a->settings);
    a->pause_inactive = true;
    if (V2_DEVELOPER) {
        if (opt->lang != NULL) {
            SDL_strlcpy(a->settings.language, opt->lang, sizeof a->settings.language);
        }
        a->settings.skip_opening = opt->skip_opening;
        a->settings.volume = (opt->volume + V2_SETTINGS_VOLUME_STEP / 2) /
                             V2_SETTINGS_VOLUME_STEP * V2_SETTINGS_VOLUME_STEP;
        a->settings.fullscreen = opt->fullscreen;
        a->settings.enhanced_gameplay = opt->enhanced_gameplay;
        /* Windowed automated runs go on in the background. */
        a->pause_inactive = opt->max_frames == 0 && opt->replay_path == NULL && opt->press_count == 0;
        return;
    }
    beside_executable(SAVE_DIR_NAME "/" V2_SETTINGS_FILE_NAME, a->settings_path,
                      sizeof a->settings_path);
    beside_executable(SAVE_DIR_NAME "/" V2_GAMES_DIR_NAME, a->games_root, sizeof a->games_root);
    if (v2_settings_load(&a->settings, a->settings_path)) {
        V2_LOGI(LOG_TAG, "settings read from %s", a->settings_path);
    } else {
        V2_LOGI(LOG_TAG, "settings: the defaults (no %s yet)", a->settings_path);
    }
    V2_LOGI(LOG_TAG,
            "settings: volume %u %%, %s; the last new game: gameplay %s, language %s (texts and "
            "subtitles), opening %s, savestates %s; the games kept in %s",
            a->settings.volume, a->settings.fullscreen ? "fullscreen" : "window",
            a->settings.enhanced_gameplay ? "enhanced" : "classic", a->settings.language,
            a->settings.skip_opening ? "skipped" : "played", a->settings.savestates ? "yes" : "no",
            a->games_root);
    opt->volume = a->settings.volume;
    opt->fullscreen = a->settings.fullscreen;
}

/* The program with its window, up to the end; returns the exit code. */
static int run_with_window(const options *opt, session *s)
{
    static app a;
    v2_display_config config;
    char title[96];
    int exit_code = 0;

    SDL_zero(a);
    a.base = *opt;
    a.s = s;
    a.first_game = true;
    start_settings(&a, &a.base);
    v2_menu_init(&a.menu, &a.settings, V2_VERSION_STRING);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        char message[512];

        SDL_snprintf(message, sizeof message, "SDL_Init failed: %s", SDL_GetError());
        report_fatal(message, true);
        return 1;
    }
    V2_LOGI(LOG_TAG, "video driver: %s", SDL_GetCurrentVideoDriver());
    if (V2_DEVELOPER) {
        SDL_snprintf(title, sizeof title, "%s %s", V2_PROJECT_TITLE, V2_VERSION_STRING);
    } else {
        SDL_strlcpy(title, V2_PROJECT_TITLE, sizeof title);
    }
    config.title = title;
    config.max_width = V2_VIDEO_MAX_WIDTH;
    config.max_height = V2_VIDEO_MAX_HEIGHT;
    config.aspect_num = 4;
    config.aspect_den = 3;
    config.window_height = WINDOW_HEIGHT;
    config.layer_width = V2_MENU_WIDTH;
    config.layer_height = V2_MENU_HEIGHT;
    config.fullscreen = a.base.fullscreen;
    config.vsync = a.base.vsync;
    a.display = v2_display_create(&config);
    a.layer = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *a.layer);
    a.facts = calloc(1, sizeof *a.facts); /* without it, the tutorial shows nothing of the game */
    /* Without them, the savestates are shown without their pictures. */
    a.slot_thumbnails = malloc((size_t)V2_SAVESTATE_SLOTS * V2_THUMBNAIL_WIDTH *
                               V2_THUMBNAIL_HEIGHT * sizeof *a.slot_thumbnails);
    if (a.display == NULL || a.layer == NULL) {
        report_fatal("Cannot create the game window. See the log file for details.", true);
        v2_display_destroy(a.display);
        free(a.layer);
        free(a.facts);
        free(a.slot_thumbnails);
        SDL_Quit();
        return 1;
    }
    log_keyboard_layout();
    v2_menu_set_key_names(&a.menu, key_name_of, key_use_of);
    controls_layout(&a);
    log_controls(&a, "read");
    v2_gamepads_open(&a.gamepads);
    if (a.base.sound) {
        a.audio = v2_audio_open(V2_SOUND_RATE, V2_SOUND_CHANNELS, (float)a.base.volume / 100.0f);
    }
    load_menu_font(&a);
    load_artwork(&a);
    menu_languages(&a);
    if (a.base.menu) {
        menu_show(&a, false);
    } else if (!game_start(&a, GAME_COMMAND_LINE, NULL, NULL)) {
        exit_code = 1;
    }
    if (exit_code == 0) {
        run_app(&a);
    }
    title_music_end(&a, "stopped: the program ends");
    game_end(&a);
    games_free(&a);
    v2_audio_close(a.audio);
    v2_gamepads_close(&a.gamepads);
    v2_display_destroy(a.display);
    free(a.layer);
    free(a.font);
    v2_menu_set_tutorial(&a.menu, NULL, NULL);
    v2_tutorial_free(&a.tutorial);
    free(a.facts);
    v2_menu_set_slots(&a.menu, NULL);
    free(a.slot_thumbnails);
    SDL_Quit();
    if (exit_code == 0 && a.checks_failed != 0) {
        exit_code = EXIT_REPLAY_DIVERGED;
    }
    return exit_code;
}

/*
 * --save-slot and --load-slot, after a frame: the last state written to a
 * file, as a slot is saved; the session ended and another started from a
 * file, as a slot is loaded (the replay going on). False: the new session
 * could not start (message).
 */
static bool windowless_slots(session *s, options *again, bool *saved, bool *loaded,
                             uint64_t *checks_failed, char *message, size_t capacity)
{
    const options *opt = s->opt;
    const uint64_t frame = s->machine.raster.frame;

    if (opt->save_slot_path != NULL && !*saved && frame >= opt->save_slot_frame) {
        *saved = true;
        if (write_state_file(s, opt->save_slot_path)) {
            V2_LOGI(LOG_TAG, "frame %llu: the state of frame %llu (scene %u) saved to %s",
                    (unsigned long long)frame, (unsigned long long)s->state_frame, s->state_stage,
                    opt->save_slot_path);
        } else {
            V2_LOGW(LOG_TAG, "frame %llu: nothing saved to %s: %s", (unsigned long long)frame,
                    opt->save_slot_path,
                    s->state_valid ? strerror(errno) : "no state taken (never in the action)");
        }
    }
    if (opt->load_slot_path != NULL && !*loaded && frame >= opt->load_slot_frame) {
        const Uint64 start_ns = SDL_GetTicksNS();

        *loaded = true;
        V2_LOGI(LOG_TAG, "frame %llu: the session ends, another starts from %s",
                (unsigned long long)frame, opt->load_slot_path);
        end_session(s, 0);
        *checks_failed += s->checks_failed;
        *again = *opt;
        again->state_in = opt->load_slot_path;
        if (!start_session(s, again, message, capacity)) {
            return false;
        }
        V2_LOGI(LOG_TAG, "the game taken up again from %s in %.0f ms: frame %llu",
                opt->load_slot_path,
                (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_MS,
                (unsigned long long)s->machine.raster.frame);
    }
    return true;
}

/* valis2_dev without a window: one game, its frames up to the limit or the end of the replay. */
static int run_windowless(const options *opt, session *s)
{
    char message[512];
    const Uint64 start_ns = SDL_GetTicksNS();
    options again; /* the options of a session started again (--load-slot) */
    bool slot_saved = false;
    bool slot_loaded = false;
    uint64_t checks_failed = 0;
    uint64_t limit;
    int exit_code = 0;

    if (!start_session(s, opt, message, sizeof message)) {
        report_fatal(message, false);
        end_session(s, 0);
        return 1;
    }
    /*
     * Only the frames whose picture is wanted are drawn; a replay alone runs to its end. With
     * instant loading, a picture every few frames tells the runs of blank frames, logged as the
     * window would run them (the sound counts only when it is made: --wav).
     */
    limit = opt->max_frames > 0 ? (uint64_t)opt->max_frames
            : opt->title_music  ? TITLE_MUSIC_MAX_FRAMES
                                : recording_end(&s->replay);
    if (limit == 0) {
        V2_LOGW(LOG_TAG, "the recording has no end: give --frames N");
    }
    while (s->machine.raster.frame < limit) {
        const uint64_t next = s->machine.raster.frame + 1;
        /* The title screen's music: its rests are not skipped, as behind the start menu. */
        const bool skip_blank = opt->instant_loading && !opt->title_music;
        const bool look = skip_blank && next % BLANK_CHECK_FRAMES == 0;

        if (!run_frame(s, next >= limit || look)) {
            break;
        }
        if (skip_blank) {
            blank_track(s, look || next >= limit);
        }
        if (opt->title_music && title_music_heard(s)) {
            break;
        }
        if (!windowless_slots(s, &again, &slot_saved, &slot_loaded, &checks_failed, message,
                              sizeof message)) {
            report_fatal(message, false);
            end_session(s, 0);
            return 1;
        }
    }
    if (s->blank) {
        blank_end(s);
    }
    V2_LOGI(LOG_TAG, "%s after %llu frames",
            v2_hle_stopped(s->hle)               ? "stopped"
            : s->machine.raster.frame < limit    ? "the title screen's music over"
                                                 : "frame limit reached",
            (unsigned long long)s->machine.raster.frame);
    end_session(s, (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_SECOND);
    if (s->checks_failed + checks_failed != 0) {
        exit_code = EXIT_REPLAY_DIVERGED;
    }
    return exit_code;
}

/* ---------------------------------------------------------------------------------------------
 * Entry point
 */

int main(int argc, char *argv[])
{
    static options opt;
    session *s;
    int exit_code;

    opt.log_level = V2_LOG_INFO;
    opt.vsync = true;
    opt.window = true;
    opt.instant_loading = true;
    opt.enhanced_gameplay = true;
    opt.opening_parted = true;
    opt.trace = V2_DEVELOPER; /* the interpreter's trace: a development tool */
    opt.layers = V2_VIDEO_LAYER_ALL;
    opt.ram_mb = 2;
    opt.sound = true;
    opt.volume = 100;
    opt.rewrites = true;
    opt.run_rewrites = true; /* --rewrites run */
    opt.run_compared = false;
    opt.menu = !V2_DEVELOPER;
#if V2_DEVELOPER
    switch (parse_options(argc, argv, &opt)) {
    case PARSE_EXIT:
        return 0;
    case PARSE_ERROR:
        return 2;
    case PARSE_OK:
        break;
    }
#endif

    open_log(&opt);
    SDL_SetLogOutputFunction(sdl_log_bridge, NULL);
    if (opt.log_level <= V2_LOG_DEBUG) {
        SDL_SetLogPriorities(opt.log_level == V2_LOG_TRACE ? SDL_LOG_PRIORITY_VERBOSE
                                                           : SDL_LOG_PRIORITY_DEBUG);
    }
    log_startup(argc, argv);
    if (!V2_DEVELOPER && argc > 1) {
        V2_LOGW(LOG_TAG, "the command line is ignored: valis2 has its menu (valis2_dev takes "
                         "options)");
    }
    SDL_SetAppMetadata(V2_PROJECT_TITLE, V2_VERSION_STRING, NULL);

    s = calloc(1, sizeof *s);
    if (s == NULL) {
        report_fatal("Not enough memory.", opt.window);
        v2_log_close();
        return 1;
    }
    exit_code = opt.window ? run_with_window(&opt, s) : run_windowless(&opt, s);
    free(s);
    V2_LOGI(LOG_TAG, "shutdown complete");
    v2_log_close();
    return exit_code;
}
