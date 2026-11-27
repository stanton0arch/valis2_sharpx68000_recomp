/*
 * Tests of src/x68k: names of system calls, vectors and I/O registers.
 */
#include <string.h>

#include "test.h"
#include "x68k/x68k_names.h"

static void test_calls(void)
{
    CHECK_STR(v2_iocs_name(0x10), "_CRTMOD");
    CHECK_STR(v2_iocs_name(0x46), "_B_READ");
    CHECK_STR(v2_iocs_name(0x6C), "_VDISPST");
    CHECK_STR(v2_iocs_name(0x81), "_B_SUPER");
    CHECK_STR(v2_iocs_name(0xC6), "_SP_REGST");
    CHECK(v2_iocs_name(0x36) == NULL && v2_iocs_name(256) == NULL);
    CHECK(v2_iocs_documented(0x10) && v2_iocs_documented(0x6C) && !v2_iocs_documented(0x81));

    CHECK_STR(v2_dos_name(0x00), "_EXIT");
    CHECK_STR(v2_dos_name(0x3D), "_OPEN");
    CHECK_STR(v2_dos_name(0x4B), "_EXEC");
    CHECK_STR(v2_dos_name(0x56), "_RENAME"); /* version 2 numbering */
    CHECK(v2_dos_name(0x14) == NULL);
    CHECK(v2_dos_no_return(0x00) && v2_dos_no_return(0x31) && v2_dos_no_return(0x4C));
    CHECK(!v2_dos_no_return(0x3D));
}

static void test_vectors(void)
{
    CHECK_STR(v2_vector_name(0x0B), "line F ($Fxxx, DOS calls)");
    CHECK_STR(v2_vector_name(0x1F), "level 7 autovector (NMI)");
    CHECK_STR(v2_vector_name(0x20), "TRAP #0");
    CHECK_STR(v2_vector_name(0x2F), "TRAP #15 (IOCS)");
    CHECK_STR(v2_vector_name(0x46), "MFP GPIP4 V-DISP");
    CHECK_STR(v2_vector_name(0x4D), "MFP timer A");
    CHECK_STR(v2_vector_name(0x6A), "DMAC ch3 (ADPCM) end");
    CHECK_STR(v2_vector_name(0x6B), "DMAC ch3 (ADPCM) error");
    CHECK(v2_vector_name(0x80) == NULL);
}

static void test_registers(void)
{
    char text[128];
    const v2_io_register *r = v2_io_register_at(0xE80028);

    CHECK(r != NULL && strcmp(r->name, "CRTC R20") == 0);
    r = v2_io_register_at(0xE80029); /* low byte of the same register */
    CHECK(r != NULL && strcmp(r->name, "CRTC R20") == 0);
    CHECK(v2_io_register_at(0xE88000) == NULL); /* MFP registers sit at odd addresses */
    CHECK(v2_io_register_at(0x123456) == NULL);

    CHECK_STR(v2_io_area_of(0xE90003)->device, "OPM");
    CHECK_STR(v2_io_area_of(0xC12345)->device, "GVRAM");
    CHECK_STR(v2_io_area_of(0x080000)->device, "RAM");
    CHECK_STR(v2_io_area_of(0xFF000000u | 0xE82600)->device, "VC"); /* 24-bit bus */
    CHECK(v2_io_is_hardware(0xC00000) && !v2_io_is_hardware(0xBFFFFF));

    v2_io_describe(0xE82002, text, sizeof text);
    CHECK_STR(text, "graphic palette #1");
    v2_io_describe(0xE82222, text, sizeof text);
    CHECK_STR(text, "text/sprite palette block 1 #1");
    v2_io_describe(0xEB000A, text, sizeof text);
    CHECK_STR(text, "sprite 1 Y");
    v2_io_describe(0xE840C5, text, sizeof text);
    CHECK_STR(text, "DMAC ch3 OCR");
    v2_io_describe(0x000118, text, sizeof text);
    CHECK_STR(text, "vector $46 (MFP GPIP4 V-DISP)");
    v2_io_describe(0x000400 + 0x10 * 4, text, sizeof text);
    CHECK_STR(text, "IOCS table entry $10 _CRTMOD");
    v2_io_describe(0x080000, text, sizeof text);
    CHECK_STR(text, "");
}

void test_x68k(void)
{
    test_calls();
    test_vectors();
    test_registers();
}
