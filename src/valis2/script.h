/*
 * The script engine of the cutscenes, shared by the files that rewrite it.
 *
 * The opening (GLANG) and the cutscenes between the acts (VAL1, which carries
 * a copy of the engine) are scripts in a small language: one command per
 * line, a keyword then its arguments between parentheses, separated by
 * commas ("SCROLL(0,256,1,0)"), "WHILE A<10" ... "ENDWHILE", "IF" ...
 * "ENDIF", "GOSUB" and "RETURN" towards a "*" label, and assignments
 * ("A=A+1"). The values are 16-bit words; variables are named by up to 8
 * letters and created when first met.
 *
 * Before running, the script is compiled: each line of the text becomes
 * $FE, the command number (1-54, the index of its keyword in the keyword
 * table), then the rest of the line as written, up to CR LF; an assignment
 * becomes $FF then the whole line. The commands then read their arguments
 * from that text: each command has a list of 6 argument kinds, telling into
 * which slot of the argument block each argument's value goes (kinds 1-5
 * and 7, words) or whether it is a name (kind 6, 8 bytes copied as written).
 *
 * The parser works on an 8-byte word buffer, blank padded: a word ends at
 * '=', '<', '>', '(', '+', '-', a space or CR, or after 8 letters. A word is
 * looked up in a table of 8-byte entries; the index found (from 1) or $FF
 * is left in a variable.
 */
#ifndef V2_VALIS2_SCRIPT_H
#define V2_VALIS2_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"

/* The entries of the engine's routines in one copy (0: not in that copy). */
typedef struct script_code {
    /* The language (script.c). */
    uint32_t read_word, find_word, read_keyword, count_digits, parse_decimal, find_variable,
        evaluate, read_target, condition, split_arguments, evaluate_arguments, argument[7], compile,
        skip_past;
    /* Flow (script_commands.c). */
    uint32_t skip_while, skip_if, back_to_while, command_while, command_endwhile, command_if,
        command_endif, command_comment, command_label, command_buns, command_bune, command_endsm,
        command_end, command_gosub, command_return, command_seigyo;
    /* Commands. */
    uint32_t enter_supervisor, leave_supervisor, cursor_on, cursor_off, command_curon,
        command_curoff, clear_page, command_gcls, command_gpaset, command_wait, command_ghset,
        command_ghsetm, keep_palette, restore_palette, command_mojic, command_tscroll,
        command_scroll, command_home, command_tfill, command_mstart, command_moff, command_mmachi,
        command_mkouka, command_mkload, command_mloop, command_mfout, command_fmkouka,
        command_ghencls, command_gpacls, command_gjiwa, command_window, command_bgmask,
        command_scrollm;
    /* What the commands hand over to (the display ones see display.h, the sound ones sound.h). */
    uint32_t music_start, music_stop, music_wait_routine, effect_routine, effects_load, fade_out,
        fm_effect, bgmask_routine;
} script_code;

struct display_library;

/*
 * The sound routines of the program the commands hand over to (rewritten:
 * sound.h). stack: where their return address would be in the game (the
 * commands call them by BSR); some keep their stack pointer in memory.
 */
typedef struct script_sound {
    void (*music_start)(v2r_ctx *r, uint32_t stack);  /* MSTART */
    void (*music_stop)(v2r_ctx *r, uint32_t stack);   /* MOFF */
    void (*music_wait)(v2r_ctx *r, uint32_t stack);   /* MMACHI */
    void (*effect)(v2r_ctx *r, uint32_t stack);       /* MKOUKA */
    void (*effects_load)(v2r_ctx *r, uint32_t stack); /* MKLOAD */
    void (*fade_out)(v2r_ctx *r, uint32_t stack);     /* MFOUT */
    void (*fm_effect)(v2r_ctx *r, uint32_t stack);    /* FMKOUKA */
} script_sound;

/* Where one copy of the engine keeps its things (listing addresses). */
typedef struct script_engine {
    script_code code;
    const struct display_library *display; /* the display library of the same program */
    const script_sound *sound;             /* the sound routines of the same program */

    /* The script and its compiled form. */
    uint32_t start;    /* long: the script's text */
    uint32_t line;     /* long: the line being run (while compiling: the text read) */
    uint32_t output;   /* long: where compilation writes */
    uint32_t compiled; /* the compiled script */
    uint32_t command;  /* word: command number of the line */
    uint32_t jumped;   /* word: set by the commands that move to another line */
    uint32_t ended;    /* word: set by END */
    uint32_t keywords; /* the keyword table, 54 entries of 8 bytes */

    /* Reading. */
    uint32_t text;  /* long: where the parser reads */
    uint32_t word;  /* 8 bytes: the word read */
    uint32_t found; /* word: index of the word in the table searched, or $FF */

    /* Numbers and variables. */
    uint32_t digits_text;  /* long: the digits of the number being read */
    uint32_t digit_count;  /* word */
    uint32_t number_out;   /* long: where its value goes */
    uint32_t names;        /* the variables' names, 8 bytes each */
    uint32_t values;       /* their values, a word each */
    uint32_t variable;     /* word: index of the variable read (0 for a number) */
    uint32_t variables;    /* word: how many there are */
    uint32_t term;         /* word: value of the variable or number read */
    uint32_t target;       /* word: the variable a line assigns or compares */
    uint32_t target_value; /* word: its value */
    uint32_t result;       /* word: value of the expression evaluated */
    uint32_t sign;         /* word: 1 add, 2 subtract the next term */
    uint32_t started;      /* word: a term was read */
    uint32_t relation;     /* word: 0 assignment, 1 "==", 2 "<", 3 ">" */
    uint32_t condition;    /* word: $FF when the comparison holds */

    /* Arguments. */
    uint32_t args;              /* the argument block: 5 words, a name of 8 bytes, a word */
    uint32_t arg_texts;         /* the arguments as written, 8 bytes each */
    uint32_t arg_count;         /* word */
    uint32_t kinds_per_command; /* word: 6 */
    uint32_t kinds;             /* the argument kinds of each command */
    uint32_t kind_at;           /* long: kind of the argument being evaluated */
    uint32_t arg_text_at;       /* long: its text */
    uint32_t args_left;         /* word */
    uint32_t handlers;          /* the routines of the argument kinds, 7 longs */
    uint32_t error;             /* word: error number for the error exit */
    uint32_t error_exit;        /* code: prints the error and ends the program */

    /* Flow. */
    uint32_t depth;     /* word: nesting while looking for the end of a block */
    uint32_t loop_line; /* long: the WHILE line being run */
    uint32_t line_end;  /* CR LF, as searched for */
    uint32_t calls;     /* word: GOSUB nesting */
    uint32_t returns;   /* the return lines of GOSUB, a long per level (from 1) */

    uint32_t endsei_line; /* $FE and the ENDSEI command, as searched for */

    /* What the commands set. */
    uint32_t saved_ssp;      /* long: the system stack pointer kept by enter_supervisor */
    uint32_t clear_page;     /* word: page cleared by GCLS */
    uint32_t palettes;       /* the palette kept in memory, 256 words */
    uint32_t palette_banks;  /* palettes of 256 words GHSETM chooses from */
    uint32_t palette_kept;   /* a copy of the palette in memory */
    uint32_t text_colour;    /* word */
    uint32_t text_scroll_x;  /* word */
    uint32_t text_scroll_y;  /* word */
    uint32_t scroll_args;    /* 4 words: page, x, y, mode */
    uint32_t fill_args;      /* 5 words: x1, y1, x2, y2, colour */
    uint32_t music_number;   /* word */
    uint32_t music_loop;     /* byte */
    uint32_t music_wait;     /* word */
    uint32_t effect_number;  /* word */
    uint32_t effects_loaded; /* word */
    uint32_t fade_flag;      /* byte */
    uint32_t fm_effect_args; /* 2 words */
    uint32_t gjiwa_mode;     /* word */
    uint32_t gjiwa_steps;    /* word */
    uint32_t window_args;    /* 4 words */
    uint32_t window_flag;    /* word */
    uint32_t window_mode;    /* word */
    uint32_t bgmask_args;    /* 5 words: on, x1, y1, x2, y2 */
    uint32_t scrollm_pages;  /* word */
    uint32_t scrollm_bit;    /* word */
} script_engine;

/* A routine of the engine: its entry (in script_code), its rewrite, name and budget. */
typedef struct script_routine {
    size_t entry;
    void (*run)(v2r_ctx *r);
    const char *name;
    uint32_t budget;
} script_routine;

/* script.c, script_commands.c: the routines rewritten. */
extern const script_routine v2_script_language[];
extern const size_t v2_script_language_count;
extern const script_routine v2_script_commands[];
extern const size_t v2_script_command_count;

/* script_engines.c: the copies of the engine. */
extern const script_engine v2_script_glang;
extern const script_engine v2_script_val1;

/* The argument slots in the block: kinds 1-5 and 7 are words, kind 6 a name. */
enum {
    SCRIPT_ARG1 = 0,
    SCRIPT_ARG2 = 2,
    SCRIPT_ARG3 = 4,
    SCRIPT_ARG4 = 6,
    SCRIPT_ARG5 = 8,
    SCRIPT_NAME = 10,
    SCRIPT_ARG7 = 18
};

/* script.c: the parser, used by the commands. */
void script_read_word(v2r_ctx *r, const script_engine *s);
void script_find_word(v2r_ctx *r, const script_engine *s, uint32_t table);
void script_find_variable(v2r_ctx *r, const script_engine *s);
/* The decimal number at digits_text, its value written where number_out points. */
void script_parse_decimal(v2r_ctx *r, const script_engine *s);

/*
 * script_commands.c: supervisor mode (IOCS _B_SUPER), entered and left around
 * the accesses to the video registers and memories.
 */
void script_enter_supervisor(v2r_ctx *r, const script_engine *s);
void script_leave_supervisor(v2r_ctx *r, const script_engine *s);
void script_evaluate(v2r_ctx *r, const script_engine *s);
void script_condition(v2r_ctx *r, const script_engine *s);
void script_skip_past(v2r_ctx *r, uint32_t pattern);

#endif
