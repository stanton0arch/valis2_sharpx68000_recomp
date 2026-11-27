/*
 * Names of the Sharp X68000 system services, exception vectors and I/O
 * registers, for listings, reports and logs.
 *
 * Sources: docs/x68000-dev-guide (memory map, DOS call equates, IOCS calls,
 * CRTC, video controller, sprite, MFP, OPM, ADPCM and FDC registers). IOCS
 * names that the guide does not list follow the standard IOCS equate list
 * (iocscall.mac); v2_iocs_documented() tells the two apart. Human68k 1.x
 * numbers its DOS calls $FF50-$FF7F the version 2 way.
 */
#ifndef V2_X68K_X68K_NAMES_H
#define V2_X68K_X68K_NAMES_H

#include <stdbool.h>
#include <stdint.h>

/* Name of IOCS call n (TRAP #15, function number in D0.B), or NULL when unknown. */
const char *v2_iocs_name(unsigned number);
/* True when the call number and name appear in docs/x68000-dev-guide. */
bool v2_iocs_documented(unsigned number);

/* Name of DOS call $FFnn, given nn, or NULL when reserved or unknown. */
const char *v2_dos_name(unsigned number);
/* DOS calls that do not return to the caller (_EXIT, _EXIT2, _KEEPPR). */
bool v2_dos_no_return(unsigned number);

/* Name of an exception vector (0-255), e.g. "MFP V-DISP"; NULL for user vectors. */
const char *v2_vector_name(unsigned vector);

typedef struct v2_io_area {
    uint32_t start;
    uint32_t end;            /* inclusive */
    const char *device;      /* short device name: "CRTC", "MFP", "GVRAM"... */
    const char *description; /* one line */
} v2_io_area;

typedef struct v2_io_register {
    uint32_t address;
    unsigned width;          /* bytes */
    const char *name;        /* "CRTC R20", "MFP GPIP"... */
    const char *description; /* one line */
} v2_io_register;

/* Area of the 24-bit address space that holds address (always found: main RAM included). */
const v2_io_area *v2_io_area_of(uint32_t address);
/* True for addresses outside the main RAM ($000000-$BFFFFF). */
bool v2_io_is_hardware(uint32_t address);
/*
 * Named register that covers address, or NULL. Large uniform blocks (palettes,
 * sprite attributes, VRAM) have no per-address entry; v2_io_describe() covers
 * them.
 */
const v2_io_register *v2_io_register_at(uint32_t address);
/*
 * Short description of an address for comments: register name, or area name
 * with an offset or element number ("graphic palette #12", "sprite 5 Y").
 * Writes an empty string for plain main RAM.
 */
void v2_io_describe(uint32_t address, char *out, unsigned capacity);

#endif
