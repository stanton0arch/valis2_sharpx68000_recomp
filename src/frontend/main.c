/*
 * Program entry point.
 *
 * Mounts the disk images, builds the emulated machine, its character ROM
 * image and its system software, boots the game and runs it in real time (one
 * emulated frame at the frame rate the CRTC is programmed for). The window
 * shows the picture drawn line by line by the video renderer; the sound of
 * each frame goes to the audio device (and to a WAV file on request).
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"
#include "base/fs.h"
#include "base/log.h"
#include "base/png.h"
#include "base/wav.h"
#include "disk/disk_set.h"
#include "formats/human_exe.h"
#include "font/cgrom.h"
#include "frontend/audio.h"
#include "frontend/display.h"
#include "frontend/gamepad.h"
#include "frontend/keymap.h"
#include "frontend/preview.h"
#include "game/patch.h"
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
#include "valis2/valis2.h"
#include "video/video.h"

#define LOG_TAG "main"
#define LOG_FILE_NAME "valis2.log"
#define TRACE_FILE_NAME "valis2_trace.tsv"
#define SAVE_DIR_NAME "save"
#define CGROM_FILE_NAME "CGROM.DAT"

enum {
    WINDOW_HEIGHT = 768,
    PATH_CAPACITY = 1024,
    MAX_FRAMES_PER_UPDATE = 4,
    FAST_FRAMES_PER_UPDATE = 16,
    MAX_PRESSES = 64,
    MAX_CAPTURES = 64,
    PRESS_FRAMES = 6,      /* how long a scripted key stays down */
    CHECKPOINT_PERIOD = 64 /* frames between two state hashes of a recording */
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
    bool sound;
    unsigned volume; /* percent */
    const char *wav_path;
    const char *rom_dir;
    const char *trace_path;
    const char *save_dir;
    const char *font_dir;
    const char *cgrom_path;
    const char *patch_path;
    const char *lang;      /* --lang: NULL for the default */
    const char *lang_dir;  /* --lang-dir */
    const char *subtitles; /* --subtitles: NULL for the language of the texts, "off" for none */
    const char *record_path;
    const char *replay_path;
    unsigned layers;
    unsigned ram_mb;
    unsigned stage;      /* --stage: 0 for the normal start */
    bool developer_menu; /* --dev-menu */
    bool skip_opening;   /* --skip-opening */
    bool music_mode;     /* --music-mode */
    bool interpreter;    /* --interpreter: no native code */
    bool native_check;   /* --native-check: native code compared with the interpreter */
    bool rewrites;       /* --rewrites check (default): rewritten routines compared */
    bool probes;         /* --rewrites probe: and those not called, from states of the game */
    bool run_rewrites;   /* --rewrites run: they run in place of the translated code */
    bool run_compared;   /* --rewrites run-check: and each one is compared with it first */
} options;

typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

static void print_usage(void)
{
    printf(
        "%s %s\n"
        "\n"
        "Usage: valis2 [options]\n"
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
        "                     (default: that of --lang; off: none, the original scenes)\n"
        "  --fast-disk        disk accesses take no time (the game uses its loading times\n"
        "                     as delays, the opening most of all)\n"
        "  --stage N          the main program starts at stage N, 1 to 9 or 13 to 16 (its\n"
        "                     own development feature; acts 1 to 6 begin at stages 1, 4,\n"
        "                     7, 9, 13 and 16)\n"
        "  --dev-menu         open the developer menu of the main program as it starts\n"
        "                     (stage, gameplay and cutscene skipping, invincibility:\n"
        "                     trigger A changes a line, trigger B moves on)\n"
        "  --skip-opening     skip the opening (as RETURN held when the game starts)\n"
        "  --music-mode       the game's music mode instead of the game (as F5 held when\n"
        "                     the game starts)\n"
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
        V2_PROJECT_TITLE, V2_VERSION_STRING, CHECKPOINT_PERIOD, EXIT_REPLAY_DIVERGED);
    printf(
        "  --save-dir DIR     where the sectors the game writes are kept (default: " SAVE_DIR_NAME
        "/ next to the executable)\n"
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
        "  --help             show this help\n"
        "\n"
        "Keys: the keyboard is the X68000 keyboard (Esc is the game's pause), except the\n"
        "arrow keys which give the numeric keypad 8, 2, 4 and 6 (where the game reads\n"
        "its directions). Tab (held) runs as fast as possible, F12 saves a screenshot\n"
        "(Shift+F12: raw video memory view), F11 or Alt+Enter toggles fullscreen.\n"
        "Close the window (or Alt+F4) to quit.\n"
        "Gamepads: the first two are joysticks 1 and 2 (D-pad or left stick, bottom and\n"
        "left buttons = trigger A, right and top buttons = trigger B); Start is Esc,\n"
        "Back is F1. During a game, SHIFT+H+Y refills the health and SHIFT+M+C ends the\n"
        "act (developer keys of the game).\n",
        PRESS_FRAMES);
}

static bool needs_value(const char *arg)
{
    static const char *const with_value[] = {
        "--log",      "--log-level", "--frames",     "--rom",     "--ram",
        "--trace",    "--save-dir",  "--press",      "--capture", "--screenshot",
        "--font-dir", "--cgrom",     "--raw-screenshot", "--layers",  "--patch",
        "--capture-every", "--dump-ram", "--record", "--replay", "--wav", "--volume", "--stage",
        "--dump-memory", "--rewrites", "--lang", "--lang-dir", "--subtitles"};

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
        } else if (strcmp(arg, "--no-sound") == 0) {
            opt->sound = false;
        } else if (strcmp(arg, "--dev-menu") == 0) {
            opt->developer_menu = true;
        } else if (strcmp(arg, "--skip-opening") == 0) {
            opt->skip_opening = true;
        } else if (strcmp(arg, "--music-mode") == 0) {
            opt->music_mode = true;
        } else if (strcmp(arg, "--interpreter") == 0) {
            opt->interpreter = true;
        } else if (strcmp(arg, "--native-check") == 0) {
            opt->native_check = true;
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
    if (!opt->window && opt->max_frames == 0 && opt->replay_path == NULL) {
        fprintf(stderr, "error: --no-window needs --frames N (or --replay FILE)\n");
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
    return PARSE_OK;
}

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
    unsigned screenshots;

    /* Inputs: the sources of each X68000 key, and what the machine was last given. */
    bool host_keys[128];                   /* host keyboard */
    uint8_t held_keys[SDL_SCANCODE_COUNT]; /* X68000 key of each host key held, or 0 */
    unsigned press_keys[128];              /* scripted presses (--press) in progress */
    bool pad_start, pad_back;              /* gamepad buttons standing for ESC and F1 */
    uint8_t pad_port[2];                   /* gamepad joystick port bytes */
    bool applied_keys[128];
    uint8_t applied_port[2];
    v2_gamepads gamepads;
    bool gamepads_open;
    v2_input_log record; /* --record */
    v2_input_log replay; /* --replay */
    bool recording;
    bool replaying;
    uint64_t checks_passed; /* replay checkpoints met */
    uint64_t checks_failed;
    uint64_t divergence_frame; /* first checkpoint that differed */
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

enum { KEY_ESC = 0x01, KEY_F1 = 0x63 };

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
}

static void give_port(session *s, unsigned port, uint8_t value)
{
    s->applied_port[port] = value;
    v2_hle_set_joystick(s->hle, port, value);
    if (s->recording) {
        v2_input_log_add(&s->record, s->machine.raster.frame, V2_INPUT_JOY, port, value);
    }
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

/*
 * Before each frame: gives the machine the state of the keys and joystick
 * ports, from the replay, or else from the keyboard, the gamepads and the
 * scripted presses. Inputs therefore only change between two frames, which
 * keeps a session reproducible from its recording.
 */
static void sync_inputs(session *s)
{
    record_checkpoint(s);
    update_presses(s);
    if (s->replaying) {
        replay_inputs(s);
        return;
    }
    if (s->gamepads_open) {
        for (unsigned port = 0; port < 2; ++port) {
            s->pad_port[port] = v2_gamepads_port(&s->gamepads, port);
        }
        v2_gamepads_keys(&s->gamepads, &s->pad_start, &s->pad_back);
    }
    for (unsigned code = 1; code < 128; ++code) {
        const bool down = s->host_keys[code] || s->press_keys[code] > 0 ||
                          (code == KEY_ESC && s->pad_start) || (code == KEY_F1 && s->pad_back);

        if (down != s->applied_keys[code]) {
            give_key(s, code, down);
        }
    }
    for (unsigned port = 0; port < 2; ++port) {
        if (s->pad_port[port] != s->applied_port[port]) {
            give_port(s, port, s->pad_port[port]);
        }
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
enum { COURSE_OPTIONS = 9 };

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
    SDL_snprintf(out[1].value, sizeof out[1].value, "%d", opt->fast_disk ? 1 : 0);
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
}

static bool start_inputs(session *s, char *message, size_t capacity)
{
    course_option course[COURSE_OPTIONS];

    s->pad_port[0] = s->pad_port[1] = V2_JOY_IDLE;
    s->applied_port[0] = s->applied_port[1] = V2_JOY_IDLE;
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
                     "The disk images were not found: put them in a folder named rom next to "
                     "the executable, or give the folder with --rom.");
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
            v2_native_run_rewrites(s->native, opt->run_compared);
            v2_hle_set_return_site(s->hle, native_return_site, s->native);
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
 * The characters of the language's dialogue with no code in the game's set
 * (lang/glyphs.h): their glyphs put in the character ROM, from the fonts.
 */
static void start_glyphs(session *s)
{
    uint32_t code_points[V2_GLYPH_CODES];
    uint8_t codes[V2_GLYPH_CODES];
    const size_t count = v2_glyphs_used(code_points, codes, V2_GLYPH_CODES);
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
    placed = v2_cgrom_add_extra_half(s->machine.cgrom, dir, code_points, codes, count);
    V2_LOGI(LOG_TAG, "glyphs: %zu characters of the language with no code in the game's set, %u "
                     "of them drawn from the fonts of %s",
            count, placed, dir);
}

/*
 * The scripts of the scenes (lang/scripts.h): those of the language of the
 * texts (dir, NULL for none) and the subtitled ones of the language of the
 * subtitles, those that differ from the original put in memory.
 */
static void start_scripts(session *s, const char *root, const char *dir, const char *code)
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

        if (v2_images_install(dir, &s->disks, s->machine.ram, s->machine.ram_size,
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
        start_scripts(s, root, NULL, code);
        return;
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
    start_scripts(s, root, language.dir, code);
    v2_language_close(&language);
}

static bool start_session(session *s, const options *opt, char *message, size_t capacity)
{
    char save_dir[PATH_CAPACITY];

    memset(s, 0, sizeof *s);
    s->opt = opt;
    if (!mount_disks(s, opt, message, capacity)) {
        return false;
    }
    if (opt->patch_path != NULL && !apply_patch(s, opt->patch_path, message, capacity)) {
        return false;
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
    v2_hle_set_fast_disk(s->hle, opt->fast_disk);
    V2_LOGI(LOG_TAG, "floppy access times: %s",
            opt->fast_disk ? "none (--fast-disk)" : "1 ms per command and 37 ms per sector");
    if (opt->stage != 0 || opt->developer_menu || opt->skip_opening || opt->music_mode) {
        const v2_hle_start start = {opt->stage, opt->developer_menu, opt->skip_opening,
                                    opt->music_mode};

        v2_hle_set_start(s->hle, &start);
    }
    if (!start_native(s, message, capacity)) {
        return false;
    }
    if (!v2_hle_boot(s->hle)) {
        SDL_snprintf(message, capacity, "The game could not be started: %s. See the log file.",
                     v2_hle_stop_reason(s->hle));
        return false;
    }
    start_language(s);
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
    return start_inputs(s, message, capacity);
}

/* Hands the sound of the frame just run to the audio device and to the WAV file. */
static void deliver_sound(session *s)
{
    const int16_t *samples;
    size_t frames;

    if (s->sound == NULL) {
        return;
    }
    frames = v2_sound_render(s->sound, &samples);
    if (frames == 0) {
        return;
    }
    if (s->wav_open && !v2_wav_write(&s->wav, samples, frames) && !s->wav.full) {
        V2_LOGW(LOG_TAG, "cannot write to %s: the sound recording stops", s->opt->wav_path);
        v2_wav_close(&s->wav);
        s->wav_open = false;
    }
    v2_audio_queue(s->audio, samples, frames, s->fast);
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
    sync_inputs(s);
    v2_hle_begin_frame(s->hle);
    v2_video_set_drawing(s->video, draw || capture_wanted(s, s->machine.raster.frame + 1));
    v2_machine_run_frame(&s->machine);
    deliver_sound(s);
    save_captures(s);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Window mode
 */

static void screenshot_path(session *s, const char *prefix, char *out, size_t capacity)
{
    char name[64];

    SDL_snprintf(name, sizeof name, "%s_%03u.png", prefix, ++s->screenshots);
    beside_executable(name, out, capacity);
}

/*
 * A host key pressed or released; the X68000 key is given to the machine before
 * the next frame. Each host key keeps the X68000 key of its press until its
 * release (the layout may change in between), and an X68000 key stays down
 * while another host key giving it is held (the two Shift keys).
 */
static void set_host_key(session *s, SDL_Scancode scancode, bool down)
{
    unsigned code;

    if (down) {
        code = v2_keymap_key(scancode, SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, true));
        if (code != 0 && code < 128) {
            V2_LOGD("input", "host scancode %d gives X68000 key $%02X", (int)scancode, code);
            s->held_keys[scancode] = (uint8_t)code;
            s->host_keys[code] = true;
        }
        return;
    }
    code = s->held_keys[scancode];
    if (code == 0) {
        return;
    }
    s->held_keys[scancode] = 0;
    for (size_t i = 0; i < SDL_SCANCODE_COUNT; ++i) {
        if (s->held_keys[i] == code) {
            return;
        }
    }
    s->host_keys[code] = false;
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

/* Returns false when the program should quit. */
static bool handle_event(session *s, v2_display *display, const SDL_Event *event)
{
    if (s->gamepads_open && v2_gamepads_event(&s->gamepads, event)) {
        return true;
    }
    switch (event->type) {
    case SDL_EVENT_QUIT:
        V2_LOGI(LOG_TAG, "quit requested");
        return false;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const bool down = event->type == SDL_EVENT_KEY_DOWN;

        if (down && !event->key.repeat) {
            V2_LOGD("input", "key down: %s (scancode %d, modifiers 0x%04x)",
                    SDL_GetKeyName(event->key.key), (int)event->key.scancode,
                    (unsigned)event->key.mod);
            if (event->key.key == SDLK_F11 ||
                (event->key.key == SDLK_RETURN && (event->key.mod & SDL_KMOD_ALT) != 0)) {
                v2_display_toggle_fullscreen(display);
                break;
            }
            if (event->key.key == SDLK_F12) {
                char path[PATH_CAPACITY];

                if (event->key.mod & SDL_KMOD_SHIFT) {
                    screenshot_path(s, "valis2_vram", path, sizeof path);
                    save_raw_view(s, path);
                } else {
                    screenshot_path(s, "valis2_screenshot", path, sizeof path);
                    save_picture(s, path);
                }
                break;
            }
        }
        if (event->key.scancode == SDL_SCANCODE_TAB) {
            s->fast = down;
            break;
        }
        if (!event->key.repeat && event->key.scancode < SDL_SCANCODE_COUNT) {
            set_host_key(s, event->key.scancode, down);
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        /* Release every key: their key-up events go to another window. */
        SDL_memset(s->host_keys, 0, sizeof s->host_keys);
        SDL_memset(s->held_keys, 0, sizeof s->held_keys);
        s->fast = false;
        break;
    default:
        break;
    }
    return true;
}

static void run_window(session *s, v2_display *display, const options *opt)
{
    const Uint64 start_ns = SDL_GetTicksNS();
    Uint64 pace_start_ns = start_ns;
    uint64_t pace_frames = 0;
    uint64_t rate_frame = 0;
    Uint64 rate_start_ns = start_ns;
    char stop_line[320];
    const char *overlay[1];
    bool running = true;

    overlay[0] = stop_line;
    while (running) {
        SDL_Event event;
        Uint64 now;
        double rate;
        uint64_t due;
        unsigned count = 0;

        while (SDL_PollEvent(&event)) {
            if (!handle_event(s, display, &event)) {
                running = false;
            }
        }
        if (!running) {
            break;
        }

        /* Frames due at the emulated frame rate since pacing started; only the last is drawn. */
        now = SDL_GetTicksNS();
        rate = v2_machine_frame_rate(&s->machine);
        due = (uint64_t)((double)(now - pace_start_ns) * rate / (double)SDL_NS_PER_SECOND);
        if (s->fast) {
            count = FAST_FRAMES_PER_UPDATE;
        } else if (due > pace_frames) {
            count = (unsigned)SDL_min(due - pace_frames, (uint64_t)MAX_FRAMES_PER_UPDATE);
        }
        for (unsigned i = 0; i < count; ++i) {
            if (!run_frame(s, i + 1 == count)) {
                break;
            }
            ++pace_frames;
            if (opt->max_frames > 0 && s->machine.raster.frame >= (uint64_t)opt->max_frames) {
                V2_LOGI(LOG_TAG, "frame limit reached");
                running = false;
                break;
            }
        }
        if (s->fast || pace_frames + MAX_FRAMES_PER_UPDATE < due) {
            /* Fell behind or ran ahead: restart the pacing from now. */
            pace_start_ns = SDL_GetTicksNS();
            pace_frames = 0;
        }

        now = SDL_GetTicksNS();
        if (now - rate_start_ns >= SDL_NS_PER_SECOND) {
            const double seconds = (double)(now - rate_start_ns) / (double)SDL_NS_PER_SECOND;
            const double speed = (double)(s->machine.raster.frame - rate_frame) / (rate * seconds);
            char where[64];
            char title[192];

            v2_hle_describe(s->hle, where, sizeof where);
            SDL_snprintf(title, sizeof title, "%s %s - %s - frame %llu - %.2f Hz - x%.2f",
                         V2_PROJECT_TITLE, V2_VERSION_STRING, where,
                         (unsigned long long)s->machine.raster.frame, rate, speed);
            v2_display_set_title(display, title);
            rate_frame = s->machine.raster.frame;
            rate_start_ns = now;
        }
        if (!v2_display_is_minimized(display)) {
            int width;
            int height;
            int pitch;
            const uint32_t *picture = v2_video_picture(s->video, &width, &height, &pitch);
            const bool stopped = v2_hle_stopped(s->hle);

            if (stopped) {
                SDL_snprintf(stop_line, sizeof stop_line, "STOPPED: %s",
                             v2_hle_stop_reason(s->hle));
            }
            v2_display_present(display, picture, width, height, pitch, overlay, stopped ? 1 : 0);
        } else {
            SDL_Delay(10);
        }
        if (!v2_display_has_vsync(display) && !s->fast) {
            SDL_Delay(1);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Entry point
 */

int main(int argc, char *argv[])
{
    static options opt;
    session *s;
    char message[512];
    bool interactive;
    Uint64 start_ns;
    double seconds = 0.0;
    int exit_code = 0;

    opt.log_level = V2_LOG_INFO;
    opt.vsync = true;
    opt.window = true;
    opt.trace = true;
    opt.layers = V2_VIDEO_LAYER_ALL;
    opt.ram_mb = 2;
    opt.sound = true;
    opt.volume = 100;
    opt.rewrites = true;
    opt.run_rewrites = true; /* --rewrites run */
    opt.run_compared = false;
    switch (parse_options(argc, argv, &opt)) {
    case PARSE_EXIT:
        return 0;
    case PARSE_ERROR:
        return 2;
    case PARSE_OK:
        break;
    }
    interactive = opt.window && opt.max_frames == 0;

    open_log(&opt);
    SDL_SetLogOutputFunction(sdl_log_bridge, NULL);
    if (opt.log_level <= V2_LOG_DEBUG) {
        SDL_SetLogPriorities(opt.log_level == V2_LOG_TRACE ? SDL_LOG_PRIORITY_VERBOSE
                                                           : SDL_LOG_PRIORITY_DEBUG);
    }
    log_startup(argc, argv);
    SDL_SetAppMetadata(V2_PROJECT_TITLE, V2_VERSION_STRING, NULL);

    s = calloc(1, sizeof *s);
    if (s == NULL) {
        report_fatal("Not enough memory.", interactive);
        v2_log_close();
        return 1;
    }
    start_ns = SDL_GetTicksNS();
    if (!start_session(s, &opt, message, sizeof message)) {
        report_fatal(message, interactive);
        end_session(s, 0);
        free(s);
        v2_log_close();
        return 1;
    }

    if (opt.window) {
        v2_display_config config;
        v2_display *display;
        char title[96];

        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
            SDL_snprintf(message, sizeof message, "SDL_Init failed: %s", SDL_GetError());
            report_fatal(message, interactive);
            end_session(s, 0);
            free(s);
            v2_log_close();
            return 1;
        }
        V2_LOGI(LOG_TAG, "video driver: %s", SDL_GetCurrentVideoDriver());
        SDL_snprintf(title, sizeof title, "%s %s", V2_PROJECT_TITLE, V2_VERSION_STRING);
        config.title = title;
        config.max_width = V2_VIDEO_MAX_WIDTH;
        config.max_height = V2_VIDEO_MAX_HEIGHT;
        config.aspect_num = 4;
        config.aspect_den = 3;
        config.window_height = WINDOW_HEIGHT;
        config.fullscreen = opt.fullscreen;
        config.vsync = opt.vsync;
        display = v2_display_create(&config);
        if (display == NULL) {
            report_fatal("Cannot create the game window. See the log file for details.",
                         interactive);
            exit_code = 1;
        } else {
            log_keyboard_layout();
            v2_gamepads_open(&s->gamepads);
            s->gamepads_open = true;
            if (opt.sound) {
                s->audio =
                    v2_audio_open(V2_SOUND_RATE, V2_SOUND_CHANNELS, (float)opt.volume / 100.0f);
                if (s->audio == NULL && !s->wav_open && s->sound != NULL) {
                    /* Nothing would hear or record it. */
                    v2_sound_destroy(s->sound);
                    s->sound = NULL;
                }
            }
            run_window(s, display, &opt);
            v2_audio_close(s->audio);
            s->audio = NULL;
            v2_gamepads_close(&s->gamepads);
            s->gamepads_open = false;
            v2_display_destroy(display);
        }
        seconds = (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_SECOND;
        SDL_Quit();
    } else {
        /* Only the frames whose picture is wanted are drawn; a replay alone runs to its end. */
        const uint64_t limit =
            opt.max_frames > 0 ? (uint64_t)opt.max_frames : recording_end(&s->replay);

        if (limit == 0) {
            V2_LOGW(LOG_TAG, "the recording has no end: give --frames N");
        }
        while (s->machine.raster.frame < limit && run_frame(s, s->machine.raster.frame + 1 >= limit)) {
        }
        V2_LOGI(LOG_TAG, "%s after %llu frames",
                v2_hle_stopped(s->hle) ? "stopped" : "frame limit reached",
                (unsigned long long)s->machine.raster.frame);
        seconds = (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_SECOND;
    }

    end_session(s, seconds);
    if (exit_code == 0 && s->checks_failed != 0) {
        exit_code = EXIT_REPLAY_DIVERGED;
    }
    free(s);
    V2_LOGI(LOG_TAG, "shutdown complete");
    v2_log_close();
    return exit_code;
}
