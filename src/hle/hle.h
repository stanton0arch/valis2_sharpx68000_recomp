/*
 * High-level emulation of the X68000 system software.
 *
 * Neither the IPL ROM nor Human68k runs: their services are written in C.
 *
 *  - IOCS calls (TRAP #15, number in D0.B) and DOS calls (line-F words $FFnn,
 *    arguments on the stack) are served by C functions. The exception vectors
 *    and the IOCS call table in low memory point into the IPL ROM area
 *    ($FE0000), where the CPU calls back into this module instead of running
 *    code; a program that installs its own vector or IOCS routine replaces
 *    ours as it would on the real machine.
 *  - The boot is done natively: the program named in TITLE.SYS on the boot
 *    disk (VBOOT.X) is loaded and started the way Human68k starts a program;
 *    later programs are loaded by DOS _EXEC from the virtual floppy drives.
 *  - Every call the game makes is counted; the first call of each kind not
 *    implemented, every exception without a handler and every program fault
 *    are logged with the state of the CPU.
 */
#ifndef V2_HLE_HLE_H
#define V2_HLE_HLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"
#include "machine/machine.h"

typedef struct v2_hle v2_hle;

/* save_dir receives the sectors the game writes to its disks. */
v2_hle *v2_hle_create(v2_machine *machine, v2_disk_set *disks, const char *save_dir);
void v2_hle_destroy(v2_hle *h);

/* Prepares memory (vectors, IOCS table, system area) and starts the boot program. */
bool v2_hle_boot(v2_hle *h);

/*
 * Disk accesses take the time of the drive mechanics (the default), which the
 * game relies on for some of its timing, or no time at all when fast is true.
 */
void v2_hle_set_fast_disk(v2_hle *h, bool fast);

/*
 * How the main program (VAL1) starts, through its own development features:
 *  - the stage it starts at, which it reads from its command line ("1"-"9",
 *    then "A"-"L" for stages 10 to 21; acts 1 to 6 begin at stages 1, 4, 7,
 *    9, 13 and 16, the others are their later parts). Stages 10 to 12 and 17
 *    to 21 cannot be started that way: the game calls there a program that
 *    only the previous stage loads, and runs into empty memory;
 *  - its developer menu, opened when SHIFT and W are held as it starts: stage
 *    of each act with a matching equipment, gameplay skipping, cutscene
 *    skipping, invincibility (trigger A changes a line, trigger B moves on).
 * And through the opening program (GLANG), which reads the keys once as it
 * starts:
 *  - trigger B (RETURN) held: the opening is skipped;
 *  - F5 held: the opening is skipped and VAL1 opens its music mode (MMODE).
 * The programs' code is checked first; an option is ignored (with a warning)
 * when it differs.
 */
enum { V2_HLE_STAGE_MAX = 21 };

typedef struct v2_hle_start {
    unsigned stage;      /* 1 to V2_HLE_STAGE_MAX, or 0 for the normal start */
    bool developer_menu; /* ignored when a stage is given */
    bool skip_opening;
    bool music_mode; /* skips the opening as well */
} v2_hle_start;

/* True for the stages the game can start at (see above). */
bool v2_hle_stage_startable(unsigned stage);

/* To be set before v2_hle_boot(); a stage that cannot be started is ignored. */
void v2_hle_set_start(v2_hle *h, const v2_hle_start *start);

/* Keyboard: X68000 scan code (0x01-0x7F) pressed or released. */
void v2_hle_set_key(v2_hle *h, unsigned scancode, bool pressed);
/* Joystick port 0 or 1, active-low bits as the PPI reads them. */
void v2_hle_set_joystick(v2_hle *h, unsigned port, uint8_t bits);

/* Once per frame, before running it: publishes the keyboard state to the IOCS work area. */
void v2_hle_begin_frame(v2_hle *h);

/* True once the boot program has ended or the machine stopped on a fault. */
bool v2_hle_stopped(const v2_hle *h);
/* Why the machine stopped ("" while it runs). */
const char *v2_hle_stop_reason(const v2_hle *h);

/*
 * The system software's state (memory blocks, processes, console, keys, start
 * options, drives and the disks in them), written into a blob and read back
 * over a system software made for the same disks. It cannot be taken while a
 * file is open or a call waits for the drives (false, why says so). The
 * sectors written are not part of it: they are kept in the save directory.
 */
bool v2_hle_save_state(const v2_hle *h, v2_blob *b, const char **why);
bool v2_hle_load_state(v2_hle *h, v2_blob_reader *r);

/* One-line state for display: current program and PC. */
void v2_hle_describe(const v2_hle *h, char *out, size_t capacity);
/* Logs the CPU registers and the last executed addresses. */
void v2_hle_log_state(v2_hle *h);

/* Logs the call statistics and writes the execution trace (trace_path may be NULL). */
void v2_hle_shutdown(v2_hle *h, const char *trace_path);

/*
 * Told whenever a program is loaded (DOS) or recognised in memory once the
 * game has unpacked it: its name, where its text starts, the bytes of its text
 * and data, and the CRC-32 of its file as stored on the disk (unpacked), 0 for
 * a program that is not one of the game's.
 */
typedef void (*v2_hle_program_observer)(void *context, const char *name, uint32_t text,
                                        uint32_t size, uint32_t file_crc);
/* To be set before v2_hle_boot(). */
void v2_hle_set_program_observer(v2_hle *h, v2_hle_program_observer observer, void *context);

/*
 * The return address a call to the system stacked, as the game's code would
 * have it (the game's routines rewritten in C stack addresses of their own,
 * see v2_native_return_site): the system recognises some of the game's calls
 * by where they are made. Optional; without it, the address as stacked.
 */
typedef uint32_t (*v2_hle_return_site)(void *context, uint32_t address);
void v2_hle_set_return_site(v2_hle *h, v2_hle_return_site site, void *context);

/*
 * For runs of the game's code that are undone afterwards (comparisons of
 * rewritten routines): the CPU reached pc in the system's entry points.
 * When the call there needs nothing but the CPU's registers to complete
 * (switching between user and supervisor mode, reading the keys, the font
 * address, IOCS routines installed by the program...), or only has effects
 * on the devices (the scroll registers, the cursor...), the call is
 * completed on cpu as it would be (registers and results, stack, PC), its
 * effects not made, and true is returned with service = $100 + the IOCS
 * call number ($200 + the number when the call goes to a routine of the
 * program, 0 for the return from such a routine) and inputs = the registers
 * the call takes (bit n for Dn, 8 + n for An). Nothing else changes: no
 * statistics, no log. False for any other call, which must not run in such
 * a run. The console's output (_B_PRINT, _B_PUTC) is drawn through the CPU's
 * bus, the cursor and colour being those of the run (v2_hle_shadow_begin).
 */
bool v2_hle_shadow_call(v2_hle *h, v2_m68k_cpu *cpu, uint32_t pc, uint32_t *service,
                        uint16_t *inputs);
/* A run alone begins: its console starts as the system's is now. */
void v2_hle_shadow_begin(v2_hle *h);

/*
 * The handler of the frame interrupt (IOCS _VDISPST: MFP timer A counting the
 * frames) as the system has it installed now, 0 for none.
 */
uint32_t v2_hle_frame_handler(const v2_hle *h);

#endif
