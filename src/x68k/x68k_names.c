/*
 * Names of the X68000 system services, exception vectors and I/O registers.
 */
#include "x68k/x68k_names.h"

#include <stdio.h>
#include <string.h>

#include "base/compiler.h"

/* ---------------------------------------------------------------------------------------------
 * IOCS calls
 */

static const char *const k_iocs[256] = {
    [0x00] = "_B_KEYINP", [0x01] = "_B_KEYSNS", [0x02] = "_B_SFTSNS",  [0x03] = "_KEY_INIT",
    [0x04] = "_BITSNS",   [0x05] = "_SKEYSET",  [0x06] = "_LEDCTRL",   [0x07] = "_LEDSET",
    [0x08] = "_KEYDLY",   [0x09] = "_KEYREP",   [0x0A] = "_OPT2TVON",  [0x0B] = "_OPT2TVOFF",
    [0x0C] = "_TVCTRL",   [0x0D] = "_LEDMOD",   [0x0E] = "_TGUSEMD",   [0x0F] = "_DEFCHR",
    [0x10] = "_CRTMOD",   [0x11] = "_CONTRAST", [0x12] = "_HSVTORGB",  [0x13] = "_TPALET",
    [0x14] = "_TPALET2",  [0x15] = "_TCOLOR",   [0x16] = "_FNTADR",    [0x17] = "_VRAMGET",
    [0x18] = "_VRAMPUT",  [0x19] = "_FNTGET",   [0x1A] = "_TEXTGET",   [0x1B] = "_TEXTPUT",
    [0x1C] = "_CLIPPUT",  [0x1D] = "_SCROLL",   [0x1E] = "_B_CURON",   [0x1F] = "_B_CUROFF",
    [0x20] = "_B_PUTC",   [0x21] = "_B_PRINT",  [0x22] = "_B_COLOR",   [0x23] = "_B_LOCATE",
    [0x24] = "_B_DOWN_S", [0x25] = "_B_UP_S",   [0x26] = "_B_UP",      [0x27] = "_B_DOWN",
    [0x28] = "_B_RIGHT",  [0x29] = "_B_LEFT",   [0x2A] = "_B_CLR_ST",  [0x2B] = "_B_ERA_ST",
    [0x2C] = "_B_INS",    [0x2D] = "_B_DEL",    [0x2E] = "_B_CONSOL",  [0x2F] = "_B_PUTMES",
    [0x30] = "_SET232C",  [0x31] = "_LOF232C",  [0x32] = "_INP232C",   [0x33] = "_ISNS232C",
    [0x34] = "_OSNS232C", [0x35] = "_OUT232C",  [0x38] = "_SETFNTADR", [0x3B] = "_JOYGET",
    [0x3C] = "_INIT_PRN", [0x3D] = "_SNSPRN",   [0x3E] = "_OUTLPT",    [0x3F] = "_OUTPRN",
    [0x40] = "_B_SEEK",   [0x41] = "_B_VERIFY", [0x42] = "_B_READDI",  [0x43] = "_B_DSKINI",
    [0x44] = "_B_DRVSNS", [0x45] = "_B_WRITE",  [0x46] = "_B_READ",    [0x47] = "_B_RECALI",
    [0x48] = "_B_ASSIGN", [0x49] = "_B_WRITED", [0x4A] = "_B_READID",  [0x4B] = "_B_BADFMT",
    [0x4C] = "_B_READDL", [0x4D] = "_B_FORMAT", [0x4E] = "_B_DRVCHK",  [0x4F] = "_B_EJECT",
    [0x50] = "_DATEBCD",  [0x51] = "_DATESET",  [0x52] = "_TIMEBCD",   [0x53] = "_TIMESET",
    [0x54] = "_DATEGET",  [0x55] = "_DATEBIN",  [0x56] = "_TIMEGET",   [0x57] = "_TIMEBIN",
    [0x58] = "_DATECNV",  [0x59] = "_TIMECNV",  [0x5A] = "_DATEASC",   [0x5B] = "_TIMEASC",
    [0x5C] = "_DAYASC",   [0x5D] = "_ALARMMOD", [0x5E] = "_ALARMSET",  [0x5F] = "_ALARMGET",
    [0x60] = "_ADPCMOUT", [0x61] = "_ADPCMINP", [0x62] = "_ADPCMAOT",  [0x63] = "_ADPCMAIN",
    [0x64] = "_ADPCMLOT", [0x65] = "_ADPCMLIN", [0x66] = "_ADPCMSNS",  [0x67] = "_ADPCMMOD",
    [0x68] = "_OPMSET",   [0x69] = "_OPMSNS",   [0x6A] = "_OPMINTST",  [0x6B] = "_TIMERDST",
    [0x6C] = "_VDISPST",  [0x6D] = "_CRTCRAS",  [0x6E] = "_HSYNCST",   [0x6F] = "_PRNINTST",
    [0x70] = "_MS_INIT",  [0x71] = "_MS_CURON", [0x72] = "_MS_CUROF",  [0x73] = "_MS_STAT",
    [0x74] = "_MS_GETDT", [0x75] = "_MS_CURGT", [0x76] = "_MS_CURST",  [0x77] = "_MS_LIMIT",
    [0x78] = "_MS_OFFTM", [0x79] = "_MS_ONTM",  [0x7A] = "_MS_PATST",  [0x7B] = "_MS_SEL",
    [0x7C] = "_MS_SEL2",  [0x7D] = "_SKEY_MOD", [0x7E] = "_DENSNS",    [0x7F] = "_ONTIME",
    [0x80] = "_B_INTVCS", [0x81] = "_B_SUPER",  [0x82] = "_B_BPEEK",   [0x83] = "_B_WPEEK",
    [0x84] = "_B_LPEEK",  [0x85] = "_B_MEMSTR", [0x86] = "_B_BPOKE",   [0x87] = "_B_WPOKE",
    [0x88] = "_B_LPOKE",  [0x89] = "_B_MEMSET", [0x8A] = "_DMAMOVE",   [0x8B] = "_DMAMOV_A",
    [0x8C] = "_DMAMOV_L", [0x8D] = "_DMAMODE",  [0x8E] = "_BOOTINF",   [0x8F] = "_ROMVER",
    [0x90] = "_G_CLR_ON", [0x94] = "_GPALET",   [0xA0] = "_SFTJIS",    [0xA1] = "_JISSFT",
    [0xA2] = "_AKCONV",   [0xA3] = "_RMACNV",   [0xA4] = "_DAKJOB",    [0xA5] = "_HANJOB",
    [0xAC] = "_SYS_STAT", [0xAD] = "_B_CONMOD", [0xAE] = "_OS_CURON",  [0xAF] = "_OS_CUROF",
    [0xB0] = "_DRAWMODE", [0xB1] = "_APAGE",    [0xB2] = "_VPAGE",     [0xB3] = "_HOME",
    [0xB4] = "_WINDOW",   [0xB5] = "_WIPE",     [0xB6] = "_PSET",      [0xB7] = "_POINT",
    [0xB8] = "_LINE",     [0xB9] = "_BOX",      [0xBA] = "_FILL",      [0xBB] = "_CIRCLE",
    [0xBC] = "_PAINT",    [0xBD] = "_SYMBOL",   [0xBE] = "_GETGRM",    [0xBF] = "_PUTGRM",
    [0xC0] = "_SP_INIT",  [0xC1] = "_SP_ON",    [0xC2] = "_SP_OFF",    [0xC3] = "_SP_CGCLR",
    [0xC4] = "_SP_DEFCG", [0xC5] = "_SP_GTPCG", [0xC6] = "_SP_REGST",  [0xC7] = "_SP_REGGT",
    [0xC8] = "_BGSCRLST", [0xC9] = "_BGSCRLGT", [0xCA] = "_BGCTRLST",  [0xCB] = "_BGCTRLGT",
    [0xCC] = "_BGTEXTCL", [0xCD] = "_BGTEXTST", [0xCE] = "_BGTEXTGT",  [0xCF] = "_SPALET",
    [0xD3] = "_TXXLINE",  [0xD4] = "_TXYLINE",  [0xD5] = "_TXLINE",    [0xD6] = "_TXBOX",
    [0xD7] = "_TXFILL",   [0xD8] = "_TXREV",    [0xDF] = "_TXRASCPY",  [0xFD] = "_ABORTRST",
    [0xFE] = "_IPLERR",   [0xFF] = "_ABORTJOB"};

/* Call numbers given in docs/x68000-dev-guide. */
static const uint8_t k_iocs_documented[] = {
    0x00, 0x01, 0x02, 0x04, 0x10, 0x13, 0x1D, 0x20, 0x3B, 0x40, 0x41, 0x42, 0x43, 0x44,
    0x45, 0x46, 0x47, 0x48, 0x4D, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x90, 0x94, 0xB3, 0xB4, 0xB6, 0xB7, 0xB8, 0xB9,
    0xBA, 0xBB, 0xBC, 0xBD, 0xC0, 0xC1, 0xC2, 0xC4, 0xC5, 0xC6, 0xC8, 0xCA};

const char *v2_iocs_name(unsigned number)
{
    return number < 256 ? k_iocs[number] : NULL;
}

bool v2_iocs_documented(unsigned number)
{
    for (size_t i = 0; i < V2_ARRAY_COUNT(k_iocs_documented); ++i) {
        if (k_iocs_documented[i] == number) {
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * DOS calls
 */

static const char *const k_dos[256] = {
    [0x00] = "_EXIT",     [0x01] = "_GETCHAR",  [0x02] = "_PUTCHAR",   [0x03] = "_COMINP",
    [0x04] = "_COMOUT",   [0x05] = "_PRNOUT",   [0x06] = "_INPOUT",    [0x07] = "_INKEY",
    [0x08] = "_GETC",     [0x09] = "_PRINT",    [0x0A] = "_GETS",      [0x0B] = "_KEYSNS",
    [0x0C] = "_KFLUSH",   [0x0D] = "_FFLUSH",   [0x0E] = "_CHGDRV",    [0x0F] = "_DRVCTRL",
    [0x10] = "_CONSNS",   [0x11] = "_PRNSNS",   [0x12] = "_CINSNS",    [0x13] = "_COUTSNS",
    [0x17] = "_FATCHK",   [0x18] = "_HENDSP",   [0x19] = "_CURDRV",    [0x1A] = "_GETSS",
    [0x1B] = "_FGETC",    [0x1C] = "_FGETS",    [0x1D] = "_FPUTC",     [0x1E] = "_FPUTS",
    [0x1F] = "_ALLCLOSE", [0x20] = "_SUPER",    [0x21] = "_FNCKEY",    [0x22] = "_KNJCTRL",
    [0x23] = "_CONCTRL",  [0x24] = "_KEYCTRL",  [0x25] = "_INTVCS",    [0x26] = "_PSPSET",
    [0x27] = "_GETTIM2",  [0x28] = "_SETTIM2",  [0x29] = "_NAMESTS",   [0x2A] = "_GETDATE",
    [0x2B] = "_SETDATE",  [0x2C] = "_GETTIME",  [0x2D] = "_SETTIME",   [0x2E] = "_VERIFY",
    [0x2F] = "_DUP0",     [0x30] = "_VERNUM",   [0x31] = "_KEEPPR",    [0x32] = "_GETDPB",
    [0x33] = "_BREAKCK",  [0x34] = "_DRVXCHG",  [0x35] = "_INTVCG",    [0x36] = "_DSKFRE",
    [0x37] = "_NAMECK",   [0x39] = "_MKDIR",    [0x3A] = "_RMDIR",     [0x3B] = "_CHDIR",
    [0x3C] = "_CREATE",   [0x3D] = "_OPEN",     [0x3E] = "_CLOSE",     [0x3F] = "_READ",
    [0x40] = "_WRITE",    [0x41] = "_DELETE",   [0x42] = "_SEEK",      [0x43] = "_CHMOD",
    [0x44] = "_IOCTRL",   [0x45] = "_DUP",      [0x46] = "_DUP2",      [0x47] = "_CURDIR",
    [0x48] = "_MALLOC",   [0x49] = "_MFREE",    [0x4A] = "_SETBLOCK",  [0x4B] = "_EXEC",
    [0x4C] = "_EXIT2",    [0x4D] = "_WAIT",     [0x4E] = "_FILES",     [0x4F] = "_NFILES",
    [0x50] = "_SETPDB",   [0x51] = "_GETPDB",   [0x52] = "_SETENV",    [0x53] = "_GETENV",
    [0x54] = "_VERIFYG",  [0x55] = "_COMMON",   [0x56] = "_RENAME",    [0x57] = "_FILEDATE",
    [0x58] = "_MALLOC2",  [0x5A] = "_MAKETMP",  [0x5B] = "_NEWFILE",   [0x5C] = "_LOCK",
    [0x5F] = "_ASSIGN",   [0x7D] = "_S_MALLOC", [0x7E] = "_S_MFREE",   [0x7F] = "_S_PROCESS",
    [0xF0] = "_EXITVC",   [0xF1] = "_CTRLVC",   [0xF2] = "_ERRJVC",    [0xF3] = "_DISKRED",
    [0xF4] = "_DISKWRT",  [0xF5] = "_INDOSFLG", [0xF6] = "_SUPER_JSR", [0xF7] = "_BUS_ERR",
    [0xF8] = "_OPEN_PR",  [0xF9] = "_KILL_PR",  [0xFA] = "_GET_PR",    [0xFB] = "_SUSPEND_PR",
    [0xFC] = "_SLEEP_PR", [0xFD] = "_SEND_PR",  [0xFE] = "_TIME_PR",   [0xFF] = "_CHANGE_PR"};

const char *v2_dos_name(unsigned number)
{
    return number < 256 ? k_dos[number] : NULL;
}

bool v2_dos_no_return(unsigned number)
{
    return number == 0x00 || number == 0x31 || number == 0x4C;
}

/* ---------------------------------------------------------------------------------------------
 * Exception vectors
 */

const char *v2_vector_name(unsigned vector)
{
    static const char *const cpu[] = {"reset SSP",
                                      "reset PC",
                                      "bus error",
                                      "address error",
                                      "illegal instruction",
                                      "zero divide",
                                      "CHK",
                                      "TRAPV",
                                      "privilege violation",
                                      "trace",
                                      "line A ($Axxx)",
                                      "line F ($Fxxx, DOS calls)"};
    static const char *const mfp[16] = {"MFP GPIP0 RTC alarm",
                                        "MFP GPIP1 external power",
                                        "MFP GPIP2 front switch",
                                        "MFP GPIP3 OPM (FM sound)",
                                        "MFP timer D",
                                        "MFP timer C",
                                        "MFP GPIP4 V-DISP",
                                        "MFP GPIP5 (unused)",
                                        "MFP timer B",
                                        "MFP USART send error",
                                        "MFP USART send empty",
                                        "MFP USART receive error",
                                        "MFP USART receive (keyboard)",
                                        "MFP timer A",
                                        "MFP GPIP6 CRTC raster",
                                        "MFP GPIP7 H-SYNC"};
    static const char *const autovectors[7] = {
        "level 1 autovector", "level 2 autovector", "level 3 autovector",      "level 4 autovector",
        "level 5 autovector", "level 6 autovector", "level 7 autovector (NMI)"};
    static const char *const traps[16] = {
        "TRAP #0",         "TRAP #1",           "TRAP #2",          "TRAP #3",
        "TRAP #4",         "TRAP #5",           "TRAP #6",          "TRAP #7",
        "TRAP #8",         "TRAP #9",           "TRAP #10",         "TRAP #11 (BREAK)",
        "TRAP #12 (COPY)", "TRAP #13 (CTRL-C)", "TRAP #14 (error)", "TRAP #15 (IOCS)"};

    if (vector < V2_ARRAY_COUNT(cpu)) {
        return cpu[vector];
    }
    if (vector == 0x18) {
        return "spurious interrupt";
    }
    if (vector >= 0x19 && vector <= 0x1F) {
        return autovectors[vector - 0x19];
    }
    if (vector >= 0x20 && vector <= 0x2F) {
        return traps[vector - 0x20];
    }
    if (vector >= 0x40 && vector <= 0x4F) {
        return mfp[vector - 0x40];
    }
    if (vector >= 0x50 && vector <= 0x57) {
        return "SCC channel B (mouse)";
    }
    if (vector >= 0x58 && vector <= 0x5F) {
        return "SCC channel A (RS-232C)";
    }
    if (vector >= 0x64 && vector <= 0x6B) {
        /* Two vectors per channel: transfer end, then error. */
        static const char *const dmac[8] = {"DMAC ch0 (FDD) end",   "DMAC ch0 (FDD) error",
                                            "DMAC ch1 (HDD) end",   "DMAC ch1 (HDD) error",
                                            "DMAC ch2 end",         "DMAC ch2 error",
                                            "DMAC ch3 (ADPCM) end", "DMAC ch3 (ADPCM) error"};

        return dmac[vector - 0x64];
    }
    switch (vector) {
    case 0x60:
        return "FDC status";
    case 0x61:
        return "FDC insert/eject";
    case 0x62:
        return "HDC status";
    case 0x63:
        return "printer ready";
    case 0x6C:
        return "internal SCSI";
    default:
        return NULL;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Address map
 */

static const v2_io_area k_areas[] = {
    {0x000000, 0x0003FF, "VECTORS", "exception vector table"},
    {0x000400, 0x0007FF, "IOCSVEC", "IOCS call table (one long per call number)"},
    {0x000800, 0x001FFF, "SYSWORK", "IOCS and system work area"},
    {0x002000, 0x0BFFFF, "RAM", "main RAM"},
    {0x0C0000, 0xBFFFFF, "RAM", "main RAM (above 768 KB)"},
    {0xC00000, 0xDFFFFF, "GVRAM", "graphic VRAM"},
    {0xE00000, 0xE7FFFF, "TVRAM", "text VRAM (4 planes of 128 KB)"},
    {0xE80000, 0xE81FFF, "CRTC", "CRT controller"},
    {0xE82000, 0xE83FFF, "VC", "video controller (palettes, priority, enable)"},
    {0xE84000, 0xE85FFF, "DMAC", "DMA controller HD63450"},
    {0xE86000, 0xE87FFF, "AREA", "supervisor area setting"},
    {0xE88000, 0xE89FFF, "MFP", "multi-function peripheral MC68901"},
    {0xE8A000, 0xE8BFFF, "RTC", "real-time clock RP5C15"},
    {0xE8C000, 0xE8DFFF, "PRN", "printer port"},
    {0xE8E000, 0xE8FFFF, "SYSPORT", "system port"},
    {0xE90000, 0xE91FFF, "OPM", "FM sound YM2151"},
    {0xE92000, 0xE93FFF, "ADPCM", "ADPCM MSM6258"},
    {0xE94000, 0xE95FFF, "FDC", "floppy disk controller"},
    {0xE96000, 0xE97FFF, "HDC", "hard disk interface (SASI/SCSI)"},
    {0xE98000, 0xE99FFF, "SCC", "serial controller Z8530 (mouse, RS-232C)"},
    {0xE9A000, 0xE9BFFF, "PPI", "parallel interface 8255 (joysticks, ADPCM control)"},
    {0xE9C000, 0xE9DFFF, "IOC", "I/O controller (interrupt control)"},
    {0xE9E000, 0xE9FFFF, "IOEXT", "I/O expansion"},
    {0xEA0000, 0xEAFFFF, "EXTIO", "external I/O expansion"},
    {0xEB0000, 0xEB07FF, "SPRITE", "sprite attribute registers"},
    {0xEB0800, 0xEB7FFF, "SPRCTL", "BG and sprite control registers"},
    {0xEB8000, 0xEBFFFF, "PCG", "PCG patterns and BG data areas"},
    {0xEC0000, 0xECFFFF, "USERIO", "user I/O expansion"},
    {0xED0000, 0xED3FFF, "SRAM", "battery-backed SRAM"},
    {0xED4000, 0xEFFFFF, "RESERVED", "unused area"},
    {0xF00000, 0xFBFFFF, "CGROM", "character generator ROM (fonts)"},
    {0xFC0000, 0xFDFFFF, "SCSIROM", "SCSI ROM"},
    {0xFE0000, 0xFFFFFF, "IPLROM", "IPL ROM (IOCS)"},
};

static const v2_io_register k_registers[] = {
    /* CRTC */
    {0xE80000, 2, "CRTC R00", "horizontal total"},
    {0xE80002, 2, "CRTC R01", "horizontal sync end"},
    {0xE80004, 2, "CRTC R02", "horizontal display start"},
    {0xE80006, 2, "CRTC R03", "horizontal display end"},
    {0xE80008, 2, "CRTC R04", "vertical total"},
    {0xE8000A, 2, "CRTC R05", "vertical sync end"},
    {0xE8000C, 2, "CRTC R06", "vertical display start"},
    {0xE8000E, 2, "CRTC R07", "vertical display end"},
    {0xE80010, 2, "CRTC R08", "external sync horizontal adjust"},
    {0xE80012, 2, "CRTC R09", "raster interrupt line"},
    {0xE80014, 2, "CRTC R10", "text X scroll"},
    {0xE80016, 2, "CRTC R11", "text Y scroll"},
    {0xE80018, 2, "CRTC R12", "graphic page 0 X scroll"},
    {0xE8001A, 2, "CRTC R13", "graphic page 0 Y scroll"},
    {0xE8001C, 2, "CRTC R14", "graphic page 1 X scroll"},
    {0xE8001E, 2, "CRTC R15", "graphic page 1 Y scroll"},
    {0xE80020, 2, "CRTC R16", "graphic page 2 X scroll"},
    {0xE80022, 2, "CRTC R17", "graphic page 2 Y scroll"},
    {0xE80024, 2, "CRTC R18", "graphic page 3 X scroll"},
    {0xE80026, 2, "CRTC R19", "graphic page 3 Y scroll"},
    {0xE80028, 2, "CRTC R20", "memory mode / display mode"},
    {0xE8002A, 2, "CRTC R21", "text access control (plane select, simultaneous write)"},
    {0xE8002C, 2, "CRTC R22", "text raster copy source/destination"},
    {0xE8002E, 2, "CRTC R23", "text bit mask"},
    {0xE80480, 2, "CRTC OP", "operation port (raster copy, fast clear)"},
    /* Video controller */
    {0xE82400, 2, "VC R0", "color mode / graphic size"},
    {0xE82500, 2, "VC R1", "layer priority"},
    {0xE82600, 2, "VC R2", "layer enable"},
    /* DMAC global */
    {0xE840FF, 1, "DMAC GCR", "general control"},
    /* Area setting */
    {0xE86001, 1, "AREA SET", "supervisor area setting"},
    /* MFP */
    {0xE88001, 1, "MFP GPIP", "general purpose I/O (V-DISP, H-SYNC, raster, OPM IRQ)"},
    {0xE88003, 1, "MFP AER", "active edge"},
    {0xE88005, 1, "MFP DDR", "data direction"},
    {0xE88007, 1, "MFP IERA", "interrupt enable A"},
    {0xE88009, 1, "MFP IERB", "interrupt enable B"},
    {0xE8800B, 1, "MFP IPRA", "interrupt pending A"},
    {0xE8800D, 1, "MFP IPRB", "interrupt pending B"},
    {0xE8800F, 1, "MFP ISRA", "interrupt in service A"},
    {0xE88011, 1, "MFP ISRB", "interrupt in service B"},
    {0xE88013, 1, "MFP IMRA", "interrupt mask A"},
    {0xE88015, 1, "MFP IMRB", "interrupt mask B"},
    {0xE88017, 1, "MFP VR", "vector register"},
    {0xE88019, 1, "MFP TACR", "timer A control"},
    {0xE8801B, 1, "MFP TBCR", "timer B control"},
    {0xE8801D, 1, "MFP TCDCR", "timer C/D control"},
    {0xE8801F, 1, "MFP TADR", "timer A data"},
    {0xE88021, 1, "MFP TBDR", "timer B data"},
    {0xE88023, 1, "MFP TCDR", "timer C data"},
    {0xE88025, 1, "MFP TDDR", "timer D data"},
    {0xE88027, 1, "MFP SCR", "sync character"},
    {0xE88029, 1, "MFP UCR", "USART control"},
    {0xE8802B, 1, "MFP RSR", "receiver status"},
    {0xE8802D, 1, "MFP TSR", "transmitter status"},
    {0xE8802F, 1, "MFP UDR", "USART data (keyboard)"},
    /* Printer */
    {0xE8C001, 1, "PRN DATA", "printer data"},
    {0xE8C003, 1, "PRN STROBE", "printer strobe"},
    /* System port */
    {0xE8E001, 1, "SYS #1", "contrast"},
    {0xE8E003, 1, "SYS #2", "display / 3D scope control"},
    {0xE8E005, 1, "SYS #3", "color image unit"},
    {0xE8E007, 1, "SYS #4", "keyboard control, NMI reset, HRL"},
    {0xE8E009, 1, "SYS #5", "ROM / DRAM access wait"},
    {0xE8E00B, 1, "SYS #6", "MPU type and clock"},
    {0xE8E00D, 1, "SYS #7", "SRAM write enable"},
    {0xE8E00F, 1, "SYS #8", "power off control"},
    /* OPM */
    {0xE90001, 1, "OPM ADDR", "YM2151 register select"},
    {0xE90003, 1, "OPM DATA", "YM2151 data (write) / status (read)"},
    /* ADPCM */
    {0xE92001, 1, "ADPCM CMD", "MSM6258 command / status"},
    {0xE92003, 1, "ADPCM DATA", "MSM6258 data"},
    /* FDC */
    {0xE94001, 1, "FDC STATUS", "uPD72065 main status / command"},
    {0xE94003, 1, "FDC DATA", "uPD72065 data"},
    {0xE94005, 1, "FDC OPTION", "drive option (LED, eject, inserted)"},
    {0xE94007, 1, "FDC SELECT", "drive select, motor, data rate"},
    /* SCC */
    {0xE98001, 1, "SCC B CMD", "channel B command (mouse)"},
    {0xE98003, 1, "SCC B DATA", "channel B data (mouse)"},
    {0xE98005, 1, "SCC A CMD", "channel A command (RS-232C)"},
    {0xE98007, 1, "SCC A DATA", "channel A data (RS-232C)"},
    /* PPI */
    {0xE9A001, 1, "PPI PORT A", "joystick 1"},
    {0xE9A003, 1, "PPI PORT B", "joystick 2"},
    {0xE9A005, 1, "PPI PORT C", "ADPCM rate and pan, joystick control"},
    {0xE9A007, 1, "PPI CTRL", "8255 control"},
    /* I/O controller */
    {0xE9C001, 1, "IOC STATUS", "interrupt status / mask"},
    {0xE9C003, 1, "IOC VECTOR", "interrupt vector"},
    /* BG and sprite control */
    {0xEB0800, 2, "BG0 X", "BG0 X scroll"},
    {0xEB0802, 2, "BG0 Y", "BG0 Y scroll"},
    {0xEB0804, 2, "BG1 X", "BG1 X scroll"},
    {0xEB0806, 2, "BG1 Y", "BG1 Y scroll"},
    {0xEB0808, 2, "BG CTRL", "BG control (display, data area selection)"},
    {0xEB080A, 2, "SPR HTOTAL", "sprite/BG horizontal total"},
    {0xEB080C, 2, "SPR HDISP", "sprite/BG horizontal display position"},
    {0xEB080E, 2, "SPR VDISP", "sprite/BG vertical display position"},
    {0xEB0810, 2, "SPR RES", "sprite/BG resolution and BG tile size"},
};

/* DMAC channel registers (offsets within a 0x40-byte channel block). */
static const struct {
    unsigned offset;
    unsigned width;
    const char *name;
} k_dmac[] = {{0x00, 1, "CSR"}, {0x01, 1, "CER"}, {0x04, 1, "DCR"}, {0x05, 1, "OCR"},
              {0x06, 1, "SCR"}, {0x07, 1, "CCR"}, {0x0A, 2, "MTC"}, {0x0C, 4, "MAR"},
              {0x14, 4, "DAR"}, {0x1A, 2, "BTC"}, {0x1C, 4, "BAR"}, {0x25, 1, "NIV"},
              {0x27, 1, "EIV"}, {0x29, 1, "MFC"}, {0x2D, 1, "CPR"}, {0x31, 1, "DFC"},
              {0x39, 1, "BFC"}};

const v2_io_area *v2_io_area_of(uint32_t address)
{
    address &= 0xFFFFFF;
    for (size_t i = 0; i < V2_ARRAY_COUNT(k_areas); ++i) {
        if (address >= k_areas[i].start && address <= k_areas[i].end) {
            return &k_areas[i];
        }
    }
    return &k_areas[3];
}

bool v2_io_is_hardware(uint32_t address)
{
    return (address & 0xFFFFFF) >= 0xC00000;
}

const v2_io_register *v2_io_register_at(uint32_t address)
{
    address &= 0xFFFFFF;
    for (size_t i = 0; i < V2_ARRAY_COUNT(k_registers); ++i) {
        const v2_io_register *r = &k_registers[i];

        if (address >= r->address && address < r->address + r->width) {
            return r;
        }
    }
    return NULL;
}

void v2_io_describe(uint32_t address, char *out, unsigned capacity)
{
    const v2_io_register *r;
    const v2_io_area *area;

    address &= 0xFFFFFF;
    out[0] = '\0';
    r = v2_io_register_at(address);
    if (r != NULL) {
        if (address == r->address) {
            snprintf(out, capacity, "%s (%s)", r->name, r->description);
        } else {
            snprintf(out, capacity, "%s+%u (%s)", r->name, (unsigned)(address - r->address),
                     r->description);
        }
        return;
    }
    if (address < 0x400) {
        const char *name = v2_vector_name(address / 4);

        snprintf(out, capacity, "vector $%02X%s%s%s", (unsigned)(address / 4),
                 name != NULL ? " (" : "", name != NULL ? name : "", name != NULL ? ")" : "");
        if (address % 4 != 0) {
            snprintf(out + strlen(out), capacity - strlen(out), " +%u", (unsigned)(address % 4));
        }
        return;
    }
    if (address < 0x800) {
        const unsigned call = (address - 0x400) / 4;
        const char *name = v2_iocs_name(call);

        snprintf(out, capacity, "IOCS table entry $%02X%s%s", call, name != NULL ? " " : "",
                 name != NULL ? name : "");
        return;
    }
    if (address >= 0xE84000 && address < 0xE84100) {
        const unsigned channel = (address - 0xE84000) / 0x40;
        const unsigned offset = (address - 0xE84000) % 0x40;

        for (size_t i = 0; i < V2_ARRAY_COUNT(k_dmac); ++i) {
            if (offset >= k_dmac[i].offset && offset < k_dmac[i].offset + k_dmac[i].width) {
                snprintf(out, capacity, "DMAC ch%u %s", channel, k_dmac[i].name);
                return;
            }
        }
        snprintf(out, capacity, "DMAC ch%u +$%02X", channel, offset);
        return;
    }
    if (address >= 0xE82000 && address < 0xE82200) {
        snprintf(out, capacity, "graphic palette #%u", (unsigned)((address - 0xE82000) / 2));
        return;
    }
    if (address >= 0xE82200 && address < 0xE82400) {
        const unsigned entry = (address - 0xE82200) / 2;

        snprintf(out, capacity, "text/sprite palette block %u #%u", entry / 16, entry % 16);
        return;
    }
    if (address >= 0xEB0000 && address < 0xEB0400) {
        static const char *const fields[4] = {"X", "Y", "pattern/color", "priority"};
        const unsigned offset = address - 0xEB0000;

        snprintf(out, capacity, "sprite %u %s", offset / 8, fields[(offset % 8) / 2]);
        return;
    }
    if (address >= 0xEB8000 && address <= 0xEBFFFF) {
        if (address >= 0xEBC000) {
            snprintf(out, capacity, "BG data area %u +$%X (PCG pattern %u)",
                     (unsigned)((address - 0xEBC000) / 0x2000),
                     (unsigned)((address - 0xEBC000) % 0x2000),
                     (unsigned)((address - 0xEB8000) / 128));
        } else {
            snprintf(out, capacity, "PCG pattern %u", (unsigned)((address - 0xEB8000) / 128));
        }
        return;
    }
    if (address >= 0xE00000 && address < 0xE80000) {
        snprintf(out, capacity, "text VRAM plane %u +$%X",
                 (unsigned)((address - 0xE00000) / 0x20000),
                 (unsigned)((address - 0xE00000) % 0x20000));
        return;
    }
    area = v2_io_area_of(address);
    if (strcmp(area->device, "RAM") == 0) {
        return;
    }
    snprintf(out, capacity, "%s +$%X (%s)", area->device, (unsigned)(address - area->start),
             area->description);
}
