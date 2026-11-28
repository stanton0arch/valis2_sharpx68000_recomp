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

/* One-line state for display: current program and PC. */
void v2_hle_describe(const v2_hle *h, char *out, size_t capacity);
/* Logs the CPU registers and the last executed addresses. */
void v2_hle_log_state(v2_hle *h);

/* Logs the call statistics and writes the execution trace (trace_path may be NULL). */
void v2_hle_shutdown(v2_hle *h, const char *trace_path);

#endif
