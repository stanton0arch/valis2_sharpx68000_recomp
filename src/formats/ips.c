/*
 * IPS patches.
 */
#include "formats/ips.h"

#include <string.h>

enum { SIGNATURE_SIZE = 5, END_SIZE = 3 };

static uint32_t be24(const uint8_t *p)
{
    return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}

static uint32_t be16(const uint8_t *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

/*
 * Walks the records. With target != NULL the records are applied (the caller
 * has validated the patch first); bytes_changed is only counted then.
 */
static v2_ips_status walk(const uint8_t *patch, size_t patch_size, uint8_t *target,
                          size_t target_size, v2_ips_report *report)
{
    size_t at = SIGNATURE_SIZE;

    memset(report, 0, sizeof *report);
    report->lowest = (size_t)-1;
    if (patch_size < SIGNATURE_SIZE || memcmp(patch, "PATCH", SIGNATURE_SIZE) != 0) {
        return V2_IPS_NOT_IPS;
    }
    for (;;) {
        size_t offset;
        size_t size;
        bool run = false;
        uint8_t fill = 0;

        if (patch_size - at < END_SIZE) {
            return V2_IPS_TRUNCATED;
        }
        if (memcmp(patch + at, "EOF", END_SIZE) == 0) {
            at += END_SIZE;
            break;
        }
        if (patch_size - at < 5) {
            return V2_IPS_TRUNCATED;
        }
        offset = be24(patch + at);
        size = be16(patch + at + 3);
        at += 5;
        if (size == 0) {
            if (patch_size - at < 3) {
                return V2_IPS_TRUNCATED;
            }
            size = be16(patch + at);
            fill = patch[at + 2];
            at += 3;
            run = true;
        } else if (patch_size - at < size) {
            return V2_IPS_TRUNCATED;
        }
        if (offset > target_size || size > target_size - offset) {
            return V2_IPS_OUT_OF_RANGE;
        }
        if (target != NULL) {
            for (size_t i = 0; i < size; ++i) {
                const uint8_t value = run ? fill : patch[at + i];

                if (target[offset + i] != value) {
                    ++report->bytes_changed;
                    target[offset + i] = value;
                }
            }
        }
        if (!run) {
            at += size;
        } else {
            ++report->runs;
        }
        ++report->records;
        report->bytes_written += size;
        if (size > 0) {
            if (offset < report->lowest) {
                report->lowest = offset;
            }
            if (offset + size > report->highest) {
                report->highest = offset + size;
            }
        }
    }
    if (patch_size - at >= 3) {
        report->has_truncation = true;
        report->truncation = be24(patch + at);
        if (report->truncation != target_size) {
            return V2_IPS_OUT_OF_RANGE;
        }
    }
    if (report->records == 0 || report->lowest == (size_t)-1) {
        report->lowest = 0;
    }
    return V2_IPS_OK;
}

v2_ips_status v2_ips_check(const uint8_t *patch, size_t patch_size, size_t target_size,
                           v2_ips_report *report)
{
    return walk(patch, patch_size, NULL, target_size, report);
}

v2_ips_status v2_ips_apply(const uint8_t *patch, size_t patch_size, uint8_t *target,
                           size_t target_size, v2_ips_report *report)
{
    const v2_ips_status status = walk(patch, patch_size, NULL, target_size, report);

    if (status != V2_IPS_OK) {
        return status;
    }
    return walk(patch, patch_size, target, target_size, report);
}

const char *v2_ips_status_text(v2_ips_status status)
{
    switch (status) {
    case V2_IPS_OK:
        return "ok";
    case V2_IPS_NOT_IPS:
        return "not an IPS patch";
    case V2_IPS_TRUNCATED:
        return "patch cut short";
    case V2_IPS_OUT_OF_RANGE:
        return "patch does not fit the disk image";
    default:
        return "unknown status";
    }
}
