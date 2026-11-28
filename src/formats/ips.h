/*
 * IPS patches.
 *
 * Layout: the five bytes "PATCH", then records, then the three bytes "EOF",
 * optionally followed by a 24-bit size the patched file is truncated to.
 * A record is a 24-bit big-endian offset and a 16-bit size followed by that
 * many bytes; a size of zero introduces a run instead: a 16-bit count and the
 * byte repeated count times.
 *
 * Patches are applied to a buffer of fixed size: a record that would write
 * past its end makes the whole patch fail and leaves the buffer untouched, as
 * does a truncation size other than the buffer size.
 */
#ifndef V2_FORMATS_IPS_H
#define V2_FORMATS_IPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum v2_ips_status {
    V2_IPS_OK = 0,
    V2_IPS_NOT_IPS,     /* no "PATCH" signature */
    V2_IPS_TRUNCATED,   /* a record or the end marker is cut short */
    V2_IPS_OUT_OF_RANGE /* a record writes past the end of the target, or resizes it */
} v2_ips_status;

typedef struct v2_ips_report {
    size_t records;
    size_t runs;          /* records of the run form */
    size_t bytes_written; /* bytes the records write (runs included) */
    size_t bytes_changed; /* bytes whose value differs after the patch */
    size_t lowest;        /* first offset written */
    size_t highest;       /* one past the last offset written */
    bool has_truncation;
    size_t truncation;
} v2_ips_report;

/* Checks a patch against a target size without applying it. */
v2_ips_status v2_ips_check(const uint8_t *patch, size_t patch_size, size_t target_size,
                           v2_ips_report *report);

/* Applies a patch to target[0, target_size). On failure the target is not modified. */
v2_ips_status v2_ips_apply(const uint8_t *patch, size_t patch_size, uint8_t *target,
                           size_t target_size, v2_ips_report *report);

const char *v2_ips_status_text(v2_ips_status status);

#endif
