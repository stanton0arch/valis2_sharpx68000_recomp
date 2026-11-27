/*
 * Program entry point.
 *
 * Mounts the disk images, builds the emulated machine and its system software,
 * boots the game and runs it in real time (one emulated frame at the frame
 * rate the CRTC is programmed for). The window shows a raw view of the video
 * memories until the video hardware is emulated.
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"
#include "base/fs.h"
#include "base/log.h"
#include "base/png.h"
#include "disk/disk_set.h"
#include "frontend/display.h"
#include "frontend/keymap.h"
#include "frontend/preview.h"
#include "hle/hle.h"
#include "machine/machine.h"
#include "v2_version.h"

#define LOG_TAG "main"
#define LOG_FILE_NAME "valis2.log"
#define TRACE_FILE_NAME "valis2_trace.tsv"
#define SAVE_DIR_NAME "save"

enum {
    WINDOW_HEIGHT = 768,
    PATH_CAPACITY = 1024,
    MAX_FRAMES_PER_UPDATE = 4,
    FAST_FRAMES_PER_UPDATE = 16,
    MAX_PRESSES = 64,
    PRESS_FRAMES = 6 /* how long a scripted key stays down */
};

typedef struct key_press {
    uint64_t frame;
    unsigned code;
} key_press;

typedef struct options {
    const char *screenshot_path;
    key_press press[MAX_PRESSES];
    unsigned press_count;
    const char *log_path;
    v2_log_level log_level;
    long long max_frames; /* 0: run until the window is closed */
    bool fullscreen;
    bool vsync;
    bool window;
    bool trace;
    const char *rom_dir;
    const char *trace_path;
    const char *save_dir;
    unsigned ram_mb;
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
        "  --ram MB           main memory size, 1 to 12 MiB (default: 2)\n"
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
        "  --no-window        run without a window (needs --frames)\n"
        "  --press F:CODE     press the X68000 key CODE (hex scan code) at frame F, for\n"
        "                     %d frames (repeatable; automated runs)\n"
        "  --screenshot FILE  save the video memory view as PNG when quitting\n"
        "  --help             show this help\n"
        "\n"
        "Keys: the keyboard is the X68000 keyboard; Tab (held) runs as fast as possible,\n"
        "F12 saves a screenshot, F11 or Alt+Enter toggles fullscreen, Esc quits.\n",
        V2_PROJECT_TITLE, V2_VERSION_STRING, PRESS_FRAMES);
}

static bool needs_value(const char *arg)
{
    static const char *const with_value[] = {"--log",      "--log-level", "--frames",
                                             "--rom",      "--ram",       "--trace",
                                             "--save-dir", "--press",     "--screenshot"};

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
            } else if (strcmp(arg, "--press") == 0) {
                char *end = NULL;
                const unsigned long long frame = strtoull(value, &end, 10);
                unsigned long code;

                if (end == value || *end != ':' || opt->press_count == MAX_PRESSES) {
                    fprintf(stderr, "error: --press takes FRAME:CODE, e.g. 3000:35\n");
                    return PARSE_ERROR;
                }
                code = strtoul(end + 1, &end, 16);
                if (*end != '\0' || code == 0 || code > 0x7F) {
                    fprintf(stderr, "error: invalid scan code in '%s'\n", value);
                    return PARSE_ERROR;
                }
                opt->press[opt->press_count].frame = frame;
                opt->press[opt->press_count].code = (unsigned)code;
                ++opt->press_count;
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
                } else {
                    opt->max_frames = number;
                }
            }
        } else {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", arg);
            return PARSE_ERROR;
        }
    }
    if (!opt->window && opt->max_frames == 0) {
        fprintf(stderr, "error: --no-window needs --frames N\n");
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
    v2_machine machine;
    bool machine_ready;
    v2_hle *hle;
    char trace_path[PATH_CAPACITY];
    bool fast;
    bool stop_logged;
    unsigned screenshots;
} session;

static void save_screenshot(session *s, const char *path)
{
    uint32_t *pixels = calloc((size_t)V2_PREVIEW_WIDTH * V2_PREVIEW_HEIGHT, sizeof *pixels);

    if (pixels == NULL) {
        return;
    }
    v2_preview_draw(&s->machine, pixels, V2_PREVIEW_WIDTH, V2_PREVIEW_HEIGHT);
    if (v2_png_write(path, pixels, V2_PREVIEW_WIDTH, V2_PREVIEW_HEIGHT)) {
        V2_LOGI(LOG_TAG, "screenshot of frame %llu saved to %s",
                (unsigned long long)s->machine.raster.frame, path);
    } else {
        V2_LOGW(LOG_TAG, "cannot write the screenshot %s", path);
    }
    free(pixels);
}

/* Scripted key presses (--press). */
static void apply_presses(session *s)
{
    const uint64_t frame = s->machine.raster.frame;

    for (unsigned i = 0; i < s->opt->press_count; ++i) {
        const key_press *p = &s->opt->press[i];

        if (frame == p->frame) {
            V2_LOGI("input", "frame %llu: key $%02X pressed (script)", (unsigned long long)frame,
                    p->code);
            v2_hle_set_key(s->hle, p->code, true);
        } else if (frame == p->frame + PRESS_FRAMES) {
            v2_hle_set_key(s->hle, p->code, false);
        }
    }
}

static bool mount_disks(session *s, const options *opt, char *message, size_t capacity)
{
    char rom_dir[PATH_CAPACITY];
    size_t mounted;

    if (opt->rom_dir != NULL) {
        SDL_strlcpy(rom_dir, opt->rom_dir, sizeof rom_dir);
    } else if (!v2_disk_set_find_rom_dir(rom_dir, sizeof rom_dir)) {
        SDL_snprintf(message, capacity,
                     "The disk images were not found: put them in a folder named rom next to "
                     "the executable, or give the folder with --rom.");
        return false;
    }
    mounted = v2_disk_set_open_dir(&s->disks, rom_dir);
    V2_LOGI(LOG_TAG, "disk images in %s: %zu mounted", rom_dir, mounted);
    for (size_t i = 0; i < s->disks.count; ++i) {
        const v2_game_disk *d = &s->disks.disks[i];

        if (d->mounted) {
            V2_LOGI(LOG_TAG, "disk %u: %s%s", d->number, v2_path_file_name(d->path),
                    d->numbered_by_position ? " (numbered by position)" : "");
        }
    }
    if (mounted == 0) {
        SDL_snprintf(message, capacity, "No disk image could be mounted from %s.", rom_dir);
        return false;
    }
    return true;
}

static bool start_session(session *s, const options *opt, char *message, size_t capacity)
{
    char save_dir[PATH_CAPACITY];

    memset(s, 0, sizeof *s);
    s->opt = opt;
    if (!mount_disks(s, opt, message, capacity)) {
        return false;
    }
    if (!v2_machine_create(&s->machine, opt->ram_mb * 1024u * 1024u)) {
        SDL_snprintf(message, capacity, "Not enough memory for the emulated machine.");
        return false;
    }
    s->machine_ready = true;
    if (opt->save_dir != NULL) {
        SDL_strlcpy(save_dir, opt->save_dir, sizeof save_dir);
    } else {
        beside_executable(SAVE_DIR_NAME, save_dir, sizeof save_dir);
    }
    if (opt->trace) {
        if (opt->trace_path != NULL) {
            SDL_strlcpy(s->trace_path, opt->trace_path, sizeof s->trace_path);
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
    if (!v2_hle_boot(s->hle)) {
        SDL_snprintf(message, capacity, "The game could not be started: %s. See the log file.",
                     v2_hle_stop_reason(s->hle));
        return false;
    }
    return true;
}

static void end_session(session *s, double seconds)
{
    if (s->hle != NULL) {
        const v2_m68k_cpu *cpu = &s->machine.cpu;
        uint64_t hits;
        uint64_t misses;

        if (s->opt->screenshot_path != NULL) {
            save_screenshot(s, s->opt->screenshot_path);
        }
        V2_LOGI(LOG_TAG, "state at the end of the session:");
        v2_hle_log_state(s->hle);
        v2_m68k_cache_stats(cpu, &hits, &misses);
        V2_LOGI(LOG_TAG,
                "emulated %llu frames, %.2f s of machine time, %llu instructions, %llu cycles; "
                "%.1f million instructions per second of real time",
                (unsigned long long)s->machine.raster.frame,
                (double)cpu->cycles / (double)V2_CPU_CLOCK_HZ,
                (unsigned long long)cpu->instructions, (unsigned long long)cpu->cycles,
                seconds > 0 ? (double)cpu->instructions / seconds / 1e6 : 0.0);
        V2_LOGI(LOG_TAG, "decoding cache: %llu hits, %llu misses", (unsigned long long)hits,
                (unsigned long long)misses);
        v2_hle_shutdown(s->hle, s->trace_path[0] != '\0' ? s->trace_path : NULL);
        v2_hle_destroy(s->hle);
        s->hle = NULL;
    }
    if (s->machine_ready) {
        v2_machine_destroy(&s->machine);
        s->machine_ready = false;
    }
    v2_disk_set_close(&s->disks);
}

/* Runs one emulated frame; returns false once the machine has stopped. */
static bool run_frame(session *s)
{
    if (v2_hle_stopped(s->hle)) {
        if (!s->stop_logged) {
            s->stop_logged = true;
            V2_LOGW(LOG_TAG, "emulation stopped at frame %llu: %s",
                    (unsigned long long)s->machine.raster.frame, v2_hle_stop_reason(s->hle));
        }
        return false;
    }
    apply_presses(s);
    v2_hle_begin_frame(s->hle);
    v2_machine_run_frame(&s->machine);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Window mode
 */

/* Returns false when the program should quit. */
static bool handle_event(session *s, v2_display *display, const SDL_Event *event)
{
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
            if (event->key.key == SDLK_ESCAPE) {
                V2_LOGI(LOG_TAG, "escape pressed");
                return false;
            }
            if (event->key.key == SDLK_F11 ||
                (event->key.key == SDLK_RETURN && (event->key.mod & SDL_KMOD_ALT) != 0)) {
                v2_display_toggle_fullscreen(display);
                break;
            }
            if (event->key.key == SDLK_F12) {
                char name[64];
                char path[PATH_CAPACITY];

                SDL_snprintf(name, sizeof name, "valis2_screenshot_%03u.png", ++s->screenshots);
                beside_executable(name, path, sizeof path);
                save_screenshot(s, path);
                break;
            }
        }
        if (event->key.scancode == SDL_SCANCODE_TAB) {
            s->fast = down;
            break;
        }
        if (!event->key.repeat) {
            const unsigned code = v2_keymap_scancode(event->key.scancode);

            if (code != 0) {
                v2_hle_set_key(s->hle, code, down);
            }
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        /* Release every key: their key-up events go to another window. */
        for (unsigned code = 1; code < 128; ++code) {
            v2_hle_set_key(s->hle, code, false);
        }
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
    uint64_t rate_instructions = 0;
    Uint64 rate_start_ns = start_ns;
    double speed = 0.0;
    double mips = 0.0;
    char title_line[128];
    char status_line[160];
    char help_line[160];
    const char *overlay[3];
    bool running = true;

    SDL_snprintf(title_line, sizeof title_line, "%s %s - interpreter, raw video memory view",
                 V2_PROJECT_TITLE, V2_VERSION_STRING);
    overlay[0] = title_line;
    overlay[1] = status_line;
    overlay[2] = help_line;

    while (running) {
        SDL_Event event;
        Uint64 now;
        double rate;
        uint64_t due;
        unsigned budget;

        while (SDL_PollEvent(&event)) {
            if (!handle_event(s, display, &event)) {
                running = false;
            }
        }
        if (!running) {
            break;
        }

        /* Frames due at the emulated frame rate since pacing started. */
        now = SDL_GetTicksNS();
        rate = v2_machine_frame_rate(&s->machine);
        due = (uint64_t)((double)(now - pace_start_ns) * rate / (double)SDL_NS_PER_SECOND);
        budget = s->fast ? FAST_FRAMES_PER_UPDATE : MAX_FRAMES_PER_UPDATE;
        while ((s->fast || pace_frames < due) && budget-- > 0) {
            if (!run_frame(s)) {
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

            speed = (double)(s->machine.raster.frame - rate_frame) / (rate * seconds);
            mips = (double)(s->machine.cpu.instructions - rate_instructions) / seconds / 1e6;
            rate_frame = s->machine.raster.frame;
            rate_instructions = s->machine.cpu.instructions;
            rate_start_ns = now;
        }
        if (!v2_display_is_minimized(display)) {
            char where[64];

            v2_hle_describe(s->hle, where, sizeof where);
            v2_preview_draw(&s->machine, v2_display_pixels(display), v2_display_width(display),
                            v2_display_height(display));
            SDL_snprintf(status_line, sizeof status_line,
                         "%s | frame %llu | %.2f Hz | speed x%.2f | %.1f MIPS", where,
                         (unsigned long long)s->machine.raster.frame, rate, speed, mips);
            if (v2_hle_stopped(s->hle)) {
                SDL_snprintf(help_line, sizeof help_line, "STOPPED: %s",
                             v2_hle_stop_reason(s->hle));
            } else {
                SDL_snprintf(help_line, sizeof help_line,
                             "Tab: fast forward   F11 / Alt+Enter: fullscreen   Esc: quit");
            }
            v2_display_present(display, overlay, (int)V2_ARRAY_COUNT(overlay));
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
    opt.ram_mb = 2;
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

        if (!SDL_Init(SDL_INIT_VIDEO)) {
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
        config.fb_width = V2_PREVIEW_WIDTH;
        config.fb_height = V2_PREVIEW_HEIGHT;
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
            run_window(s, display, &opt);
            v2_display_destroy(display);
        }
        seconds = (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_SECOND;
        SDL_Quit();
    } else {
        while (s->machine.raster.frame < (uint64_t)opt.max_frames && run_frame(s)) {
        }
        V2_LOGI(LOG_TAG, "%s after %llu frames",
                v2_hle_stopped(s->hle) ? "stopped" : "frame limit reached",
                (unsigned long long)s->machine.raster.frame);
        seconds = (double)(SDL_GetTicksNS() - start_ns) / (double)SDL_NS_PER_SECOND;
    }

    end_session(s, seconds);
    free(s);
    V2_LOGI(LOG_TAG, "shutdown complete");
    v2_log_close();
    return exit_code;
}
