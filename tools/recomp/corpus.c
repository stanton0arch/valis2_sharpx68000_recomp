/*
 * The instruction corpus of the translation's unit test.
 *
 * Two NOPs ($1000, and $1002 compiled as a watched address), then valid
 * 68000 instructions picked from every operation word, with pseudo-random
 * extension words: every combination of mnemonic, size and addressing modes
 * the decoder produces appears at least once, then random instructions fill
 * the corpus up to the requested count. They are laid out
 * one after the other from $1000 and each one is a function of its own, so
 * that the test can run any of them alone, natively and interpreted, and
 * compare the results. Nothing of the game is involved.
 */
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/fs.h"
#include "recomp/recomp.h"

enum { CORPUS_BASE = 0x1000, SIGNATURES = V2_OP_COUNT * 5 * 18 * 18 };

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static size_t signature(const v2_m68k_insn *in)
{
    const unsigned m0 = in->operand_count > 0 ? in->op[0].mode : 0;
    const unsigned m1 = in->operand_count > 1 ? in->op[1].mode : 0;

    return (((size_t)in->mnemonic * 5u + in->size) * 18u + m0) * 18u + m1;
}

bool rc_write_corpus(const char *path, unsigned count, uint32_t seed)
{
    uint8_t *image = calloc((size_t)count * V2_M68K_MAX_LENGTH + 16, 1);
    uint8_t *seen = calloc(SIGNATURES, 1);
    uint32_t *addresses = calloc(count + 1u, sizeof *addresses);
    uint32_t state = seed != 0 ? seed : 0x2545F491u;
    rc_module m;
    rc_output out;
    FILE *file;
    size_t chunk_size = 0;
    uint32_t size = 0;
    unsigned taken = 0;
    bool ok = image != NULL && seen != NULL && addresses != NULL;

    memset(&m, 0, sizeof m);
    snprintf(m.name, sizeof m.name, "CORPUS");
    m.link_base = CORPUS_BASE;
    /* Two NOPs first, the second one at a watched address (for the tests of the watchers). */
    for (unsigned i = 0; ok && i < 2; ++i) {
        static const uint8_t nop[2] = {0x4E, 0x71};
        v2_m68k_insn insn;

        v2_m68k_decode(nop, sizeof nop, CORPUS_BASE + size, &insn);
        memcpy(image + size, nop, sizeof nop);
        addresses[taken++] = CORPUS_BASE + size;
        seen[signature(&insn)] = 1;
        ok = rc_add_insn(&m, CORPUS_BASE + size, &insn);
        size += 2;
    }
    /* Two passes over the operation words: first the new combinations, then the rest at random. */
    for (unsigned pass = 0; ok && pass < 2 && taken < count; ++pass) {
        for (unsigned i = 0; i < 0x10000u && taken < count; ++i) {
            const uint16_t opcode = (uint16_t)(i * 40503u + seed);
            uint8_t bytes[V2_M68K_MAX_LENGTH];
            v2_m68k_insn insn;
            size_t key;

            bytes[0] = (uint8_t)(opcode >> 8);
            bytes[1] = (uint8_t)opcode;
            for (unsigned k = 2; k < sizeof bytes; ++k) {
                bytes[k] = (uint8_t)next_random(&state);
            }
            if (!v2_m68k_decode(bytes, sizeof bytes, CORPUS_BASE + size, &insn)) {
                continue;
            }
            key = signature(&insn);
            if (pass == 0 ? seen[key] != 0 : (next_random(&state) % 6u) != 0) {
                continue;
            }
            seen[key] = 1;
            memcpy(image + size, bytes, insn.length);
            addresses[taken++] = CORPUS_BASE + size;
            ok = rc_add_insn(&m, CORPUS_BASE + size, &insn);
            size += insn.length;
        }
    }
    m.text_size = size;
    m.span = size;
    m.image = image;
    m.file_crc = ok ? v2_crc32(image, size) : 0;
    m.file_size = size;
    {
        const uint32_t watched[1] = {CORPUS_BASE + 2};

        ok = ok && rc_finish(&m, addresses, taken, watched, 1);
    }
    file = ok ? v2_fs_open(path, "wb") : NULL;
    if (file == NULL) {
        rc_free(&m);
        free(image);
        free(seen);
        free(addresses);
        return false;
    }
    fprintf(file, "/* Instruction corpus of the native code test, written by valis2_recomp. */\n"
                  "#include \"native/native_rt.h\"\n");
    out.chunks = &file;
    out.chunk_count = 1;
    out.chunk_size = &chunk_size;
    out.header = file;
    out.tables = file;
    rc_write_module(&m, &out);
    fprintf(file, "\nconst uint32_t v2n_corpus_size = %uu;\nconst uint8_t v2n_corpus_image[%u] = {",
            (unsigned)size, (unsigned)size);
    for (uint32_t i = 0; i < size; ++i) {
        fprintf(file, "%s0x%02X,", i % 16 == 0 ? "\n    " : " ", image[i]);
    }
    fprintf(file, "\n};\n\nconst uint32_t v2n_corpus_count = %uu;\nconst uint32_t "
                  "v2n_corpus_addresses[%u] = {",
            taken, taken);
    for (unsigned i = 0; i < taken; ++i) {
        fprintf(file, "%s0x%04X,", i % 10 == 0 ? "\n    " : " ", (unsigned)addresses[i]);
    }
    fprintf(file, "\n};\n");
    ok = fclose(file) == 0;
    rc_free(&m);
    free(image);
    free(seen);
    free(addresses);
    return ok;
}
