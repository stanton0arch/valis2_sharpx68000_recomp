/*
 * The script engine of the cutscenes: the language (see script.h).
 *
 * Words, tables, numbers, variables, expressions, conditions and arguments,
 * then the compilation of a script. Each function leaves the registers as
 * its routine does: the game's code keeps values in them from one routine to
 * the next (the command dispatch, for one, shifts a register whose upper word
 * the argument routines leave at 0).
 */
#include "valis2/routines.h"
#include "valis2/script.h"

enum {
    WORD_SIZE = 8,
    ENTRY_SIZE = 8,
    CR = 0x0D,
    LF = 0x0A,
    COMPILED_LINE = 0xFE,
    ASSIGNMENT_LINE = 0xFF,
    NOT_FOUND = 0xFF
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

/* ---------------------------------------------------------------------------------------------
 * Words
 */

static bool ends_word(uint8_t c)
{
    return c == '=' || c == '>' || c == '<' || c == '(' || c == '+' || c == '-' || c == ' ' ||
           c == CR;
}

/*
 * Reads a word at the parser's position into the word buffer (spaces before
 * it skipped): up to the character that ends a word, 8 letters at most.
 * Leaves A0 = the new position, A1 past the letters copied, D0.w = 8 minus
 * the letters copied when a word end follows them, $FFFF after 8 letters
 * with none.
 */
void script_read_word(v2r_ctx *r, const script_engine *s)
{
    /* A test of the word's end after each letter: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 33);
    uint32_t text = v2r_rd32(r, s->text);
    unsigned copied = 0;
    uint16_t left = 7;

    while (v2r_rd8(r, text) == ' ') {
        ++text;
    }
    v2r_wr32(r, s->word, 0x20202020u);
    v2r_wr32(r, s->word + 4, 0x20202020u);
    for (;;) {
        v2r_wr8(r, s->word + copied++, v2r_rd8(r, text++));
        if (ends_word(v2r_rd8(r, text))) {
            break;
        }
        if (left-- == 0) {
            left = 0xFFFF;
            break;
        }
    }
    v2r_wr32(r, s->text, text);
    v2r_set_d16(r, 0, left);
    v2r_set_a(r, 0, text);
    v2r_set_a(r, 1, s->word + copied);
    v2r_access_cost(r, cost);
}

/*
 * Looks the word up in a table of 8-byte entries; the index (from 1) or $FF
 * goes to the "found" variable. The table ends where, after the first letter
 * that differs from the word in an entry, the next byte is 0.
 * Leaves D0.w = $FFFF, A0 past the word, A1 past the entry and A2 on it
 * when found; else D0.w = 7 minus the place of the last difference, A0 on
 * the word, A1 past that difference, A2 past the last entry tried.
 */
static void find_word(v2r_ctx *r, const script_engine *s, uint32_t table)
{
    uint32_t entry = table;
    uint16_t index = 0;

    for (;;) {
        unsigned same = 0;

        ++index;
        while (same < WORD_SIZE && v2r_rd8(r, s->word + same) == v2r_rd8(r, entry + same)) {
            ++same;
        }
        if (same == WORD_SIZE) {
            wr16(r, s->found, index);
            v2r_set_d16(r, 0, 0xFFFF);
            v2r_set_a(r, 0, s->word + WORD_SIZE);
            v2r_set_a(r, 1, entry + ENTRY_SIZE);
            v2r_set_a(r, 2, entry);
            return;
        }
        v2r_set_d16(r, 0, (uint16_t)(7u - same));
        v2r_set_a(r, 1, entry + same + 1u);
        if (v2r_rd8(r, entry + same + 1u) == 0) {
            wr16(r, s->found, NOT_FOUND);
            v2r_set_a(r, 0, s->word);
            v2r_set_a(r, 2, entry + ENTRY_SIZE);
            return;
        }
        entry += ENTRY_SIZE;
    }
}

void script_find_word(v2r_ctx *r, const script_engine *s, uint32_t table)
{
    /* Its loops over the letters and the entries: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 38);

    find_word(r, s, table);
    v2r_access_cost(r, cost);
}

/* The first word of the line being compiled, looked up among the keywords. */
static void read_keyword(v2r_ctx *r, const script_engine *s)
{
    v2r_wr32(r, s->text, v2r_rd32(r, s->line));
    script_read_word(r, s);
    script_find_word(r, s, s->keywords);
}

/* ---------------------------------------------------------------------------------------------
 * Numbers and variables
 */

/*
 * Counts the characters of the number from its first up to a space (taken)
 * or CR (left), the first one included. Leaves A0 where it stopped.
 */
static void count_digits(v2r_ctx *r, const script_engine *s)
{
    uint32_t at = v2r_rd32(r, s->digits_text) + 1u;
    uint16_t count = 0;

    for (;;) {
        ++count;
        if (v2r_rd8(r, at) == CR || v2r_rd8(r, at++) == ' ') {
            break;
        }
    }
    wr16(r, s->digit_count, count);
    v2r_set_a(r, 0, at);
}

/*
 * The decimal number at digits_text, its value written where number_out
 * points. Each digit is weighted by a power of ten made of 16-bit products,
 * as the routine computes it; a character that is no digit counts with its
 * code minus '0'. Leaves D0.w = 1, D4 = the value, A0 = number_out, D1 the
 * last digit (above it, the upper word of the last product), and D2, D3 as
 * the weighing of the last but one digit leaves them.
 */
void script_parse_decimal(v2r_ctx *r, const script_engine *s)
{
    /* The powers of ten made of multiplications for each digit: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 29);
    uint32_t at;
    uint16_t count;
    uint16_t value = 0;
    uint32_t d1 = v2r_d(r, 1);
    uint32_t d2 = v2r_d(r, 2);
    uint32_t d3 = v2r_d(r, 3);

    count_digits(r, s);
    at = v2r_rd32(r, s->digits_text);
    count = rd16(r, s->digit_count);
    for (; count != 1; --count) {
        uint32_t power = 1;

        for (uint16_t k = (uint16_t)(count - 2u);; --k) {
            power = (power & 0xFFFFu) * 10u;
            if (k == 0) {
                break;
            }
        }
        d1 = (uint32_t)(uint8_t)(v2r_rd8(r, at++) - '0') * (power & 0xFFFFu);
        value = (uint16_t)(value + d1);
        d2 = (v2r_d(r, 0) & 0xFFFF0000u) | 0xFFFFu;
        d3 = power;
    }
    d1 = (d1 & 0xFFFF0000u) | (uint8_t)(v2r_rd8(r, at) - '0');
    value = (uint16_t)(value + d1);
    v2r_set_d16(r, 0, 1);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, value);
    v2r_set_a(r, 0, v2r_rd32(r, s->number_out));
    wr16(r, v2r_rd32(r, s->number_out), value);
    v2r_access_cost(r, cost);
}

/*
 * The word read, as a value into "term": a variable's value, a number, or a
 * new variable (value 0) named by the word. "variable" gets the variable's
 * index, 0 for a number.
 */
void script_find_variable(v2r_ctx *r, const script_engine *s)
{
    const uint8_t first = v2r_rd8(r, s->word);
    uint16_t index;

    script_find_word(r, s, s->names);
    if (rd16(r, s->found) != NOT_FOUND) {
        index = (uint16_t)(rd16(r, s->found) - 1u);
        wr16(r, s->variable, index);
        wr16(r, s->term, rd16(r, s->values + 2u * index));
        v2r_set_d(r, 0, 2u * index);
        v2r_set_a(r, 0, s->values + 2u * index);
        return;
    }
    if (first >= '0' && first <= '9') {
        v2r_wr32(r, s->digits_text, s->word);
        v2r_wr32(r, s->number_out, s->term);
        script_parse_decimal(r, s);
        wr16(r, s->variable, 0);
        return;
    }
    /* A new variable: its name is the word. */
    index = rd16(r, s->variables);
    wr16(r, s->variable, index);
    wr16(r, s->values + 2u * index, 0);
    for (unsigned i = 0; i < WORD_SIZE; ++i) {
        v2r_wr8(r, s->names + 8u * index + i, v2r_rd8(r, s->word + i));
    }
    wr16(r, s->variables, (uint16_t)(index + 1u));
    wr16(r, s->term, 0);
    v2r_set_d(r, 0, ((8u * index) & 0xFFFF0000u) | 0xFFFFu);
    v2r_set_a(r, 0, s->word + WORD_SIZE);
    v2r_set_a(r, 1, s->names + 8u * index + WORD_SIZE);
}

/* ---------------------------------------------------------------------------------------------
 * Expressions and conditions
 */

/*
 * The expression at the parser's position, into "result": terms (variables
 * or numbers) added or subtracted, the first one added; it ends at the first
 * term not preceded by '+' or '-'. Leaves A0 at that place, D0.w = the result.
 */
void script_evaluate(v2r_ctx *r, const script_engine *s)
{
    wr16(r, s->result, 0);
    wr16(r, s->sign, 1);
    wr16(r, s->started, 0);
    for (;;) {
        const uint32_t text = v2r_rd32(r, s->text);
        const uint8_t c = v2r_rd8(r, text);
        uint16_t value;

        v2r_set_a(r, 0, text);
        if (c == '+' || c == '-') {
            v2r_wr32(r, s->text, text + 1u);
            script_read_word(r, s);
            wr16(r, s->sign, c == '+' ? 1 : 2);
        } else if (rd16(r, s->started) != 0) {
            return;
        } else {
            script_read_word(r, s);
        }
        script_find_variable(r, s);
        value = rd16(r, s->result);
        value = rd16(r, s->sign) == 1 ? (uint16_t)(value + rd16(r, s->term))
                                      : (uint16_t)(value - rd16(r, s->term));
        v2r_set_d16(r, 0, value);
        wr16(r, s->result, value);
        wr16(r, s->started, 0xFF);
    }
}

/* The variable a line starts with: it becomes the target, its value kept. */
static void read_target(v2r_ctx *r, const script_engine *s)
{
    script_read_word(r, s);
    script_find_variable(r, s);
    wr16(r, s->target, rd16(r, s->variable));
    wr16(r, s->target_value, rd16(r, s->term));
}

/*
 * A line "VARIABLE=expression" (assigns) or "VARIABLE==expression",
 * "VARIABLE<expression", "VARIABLE>expression" (compares: "condition" is $FF
 * when the comparison holds, else 0). The relation is the first '=', '<' or
 * '>' after the variable.
 */
void script_condition(v2r_ctx *r, const script_engine *s)
{
    uint32_t text;
    uint16_t relation = 0;
    int16_t value;
    int16_t target_value;
    bool holds;

    read_target(r, s);
    text = v2r_rd32(r, s->text);
    for (;; ++text) {
        const uint8_t c = v2r_rd8(r, text);

        if (c == '=') {
            ++text;
            if (v2r_rd8(r, text) == '=') {
                ++text;
                relation = 1;
            }
            break;
        }
        if (c == '<' || c == '>') {
            ++text;
            relation = c == '<' ? 2 : 3;
            break;
        }
    }
    wr16(r, s->relation, relation);
    v2r_wr32(r, s->text, text);
    script_evaluate(r, s);
    if (relation == 0) {
        const uint32_t offset = 2u * rd16(r, s->target);

        wr16(r, s->values + offset, rd16(r, s->result));
        v2r_set_d(r, 0, offset);
        v2r_set_a(r, 0, s->values + offset);
        return;
    }
    value = (int16_t)rd16(r, s->result);
    target_value = (int16_t)rd16(r, s->target_value);
    holds = relation == 1 ? target_value == value
                          : (relation == 2 ? target_value < value : target_value > value);
    wr16(r, s->condition, holds ? 0xFF : 0);
    v2r_set_d16(r, 0, 0);
    v2r_set_d16(r, 1, (uint16_t)value);
}

/* ---------------------------------------------------------------------------------------------
 * Arguments
 */

/*
 * "(a,b,c)" after the command: each argument's text into its 8-byte field,
 * blank padded, the parser left on ')'. More than 8 characters in an
 * argument is an error that ends the program.
 */
static void split_arguments_of(v2r_ctx *r, const script_engine *s)
{
    uint32_t text = v2r_rd32(r, s->text);
    uint16_t count = 0;

    wr16(r, s->error, 0);
    if (v2r_rd8(r, text++) != '(') {
        v2r_set_a(r, 0, text);
        return;
    }
    wr16(r, s->arg_count, 0);
    for (;;) {
        const uint32_t field = s->arg_texts + 8u * count;
        uint32_t at = field;
        uint16_t left = 8;
        bool closed;

        v2r_set_d(r, 1, 8u * count);
        for (;;) {
            const uint8_t c = v2r_rd8(r, text);

            v2r_wr8(r, at++, c);
            if (c == ')') {
                closed = true;
                break;
            }
            ++text;
            if (c == ',') {
                closed = false;
                break;
            }
            if (left-- == 0) {
                wr16(r, s->error, 2);
                v2r_set_d16(r, 0, 0xFFFF);
                v2r_set_a(r, 0, text);
                v2r_set_a(r, 1, at);
                v2r_call(r, s->error_exit); /* does not come back */
                return;
            }
        }
        /* The comma or ')' copied becomes the first space of the padding. */
        --at;
        for (;;) {
            v2r_wr8(r, at++, ' ');
            if (left == 0 || --left == 0) {
                break;
            }
        }
        v2r_set_d16(r, 0, left);
        v2r_set_a(r, 0, text);
        v2r_set_a(r, 1, at);
        if (closed) {
            return;
        }
        wr16(r, s->arg_count, ++count);
    }
}

static void split_arguments(v2r_ctx *r)
{
    /* Each character tested against ')', ',' and the count: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 35);

    split_arguments_of(r, v2r_data(r));
    v2r_access_cost(r, cost);
}

/* The slot of each argument kind in the block (kind 6, the name, has its own routine). */
static const uint8_t k_kind_slot[8] = {0,           SCRIPT_ARG1, SCRIPT_ARG2, SCRIPT_ARG3,
                                       SCRIPT_ARG4, SCRIPT_ARG5, SCRIPT_NAME, SCRIPT_ARG7};

/* An argument of kind 1-5 or 7: its text evaluated into its slot. */
static void argument_value(v2r_ctx *r, const script_engine *s, unsigned kind)
{
    v2r_wr32(r, s->text, v2r_rd32(r, s->arg_text_at));
    script_evaluate(r, s);
    wr16(r, s->args + k_kind_slot[kind], rd16(r, s->result));
}

/*
 * An argument of kind 6: its 8 characters copied as they are. The count is
 * D0.w with its low byte set to 7, plus one (D0 holds 20 when the argument
 * routine calls it).
 */
static void argument_name(v2r_ctx *r, const script_engine *s)
{
    const uint32_t from = v2r_rd32(r, s->arg_text_at);
    const uint32_t count = ((v2r_d(r, 0) & 0xFF00u) | 7u) + 1u;

    for (uint32_t i = 0; i < count; ++i) {
        v2r_wr8(r, s->args + SCRIPT_NAME + i, v2r_rd8(r, from + i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, from + count);
    v2r_set_a(r, 1, s->args + SCRIPT_NAME + count);
}

static void argument_kind(v2r_ctx *r, const script_engine *s, unsigned kind)
{
    if (kind == 6) {
        argument_name(r, s);
    } else {
        argument_value(r, s, kind);
    }
}

/* The routines of the argument kinds, as they are called. */
static void argument_1(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 1);
}
static void argument_2(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 2);
}
static void argument_3(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 3);
}
static void argument_4(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 4);
}
static void argument_5(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 5);
}
static void argument_6(v2r_ctx *r)
{
    argument_name(r, v2r_data(r));
}
static void argument_7(v2r_ctx *r)
{
    argument_value(r, v2r_data(r), 7);
}

/*
 * The arguments of the line's command, from the fields split_arguments
 * filled: the command's 6 argument kinds say which slot each field goes to
 * (0: the field is not used). The routine of each kind is the one its table
 * gives (the game's own, unless the table was changed).
 */
static void evaluate_arguments(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint16_t per_command = rd16(r, s->kinds_per_command);
    const uint16_t command = rd16(r, s->command);

    v2r_wr32(r, s->kind_at, s->kinds + (uint32_t)(uint16_t)(command - 1u) * per_command);
    v2r_wr32(r, s->arg_text_at, s->arg_texts);
    v2r_set_d(r, 0,
              ((uint32_t)(uint16_t)(command - 1u) * per_command & 0xFFFF0000u) |
                  (uint16_t)(per_command - 1u));
    v2r_set_d16(r, 1, per_command);
    for (uint16_t left = (uint16_t)(per_command - 1u);;) {
        const uint32_t kind_at = v2r_rd32(r, s->kind_at);
        const uint8_t kind = v2r_rd8(r, kind_at);

        wr16(r, s->args_left, left);
        if (kind != 0) {
            const uint32_t entry = s->handlers + (((uint32_t)kind - 1u) & 0xFFFFu) * 4u;
            const uint32_t handler = v2r_rd32(r, entry);

            v2r_set_d(r, 0, (((uint32_t)kind - 1u) & 0xFFFFu) << 2);
            v2r_set_a(r, 0, entry);
            v2r_set_a(r, 1, handler);
            if (kind <= 7 && handler == s->code.argument[kind - 1u]) {
                argument_kind(r, s, kind);
            } else {
                v2r_call(r, handler);
            }
        }
        v2r_wr32(r, s->arg_text_at, v2r_rd32(r, s->arg_text_at) + 8u);
        v2r_wr32(r, s->kind_at, v2r_rd32(r, s->kind_at) + 1u);
        v2r_set_a(r, 0, v2r_rd32(r, s->kind_at));
        left = rd16(r, s->args_left);
        if (left == 0) {
            v2r_set_d16(r, 0, 0xFFFF);
            return;
        }
        --left;
        v2r_set_d16(r, 0, left);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Compilation
 */

/*
 * The script compiled line by line from its start: a command line becomes
 * $FE, the command number and the rest of the line after the keyword, an
 * assignment line $FF and the whole line, each up to CR and the byte after
 * it (LF). Compilation ends at the first line that is neither.
 */
static void compile_script(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_wr32(r, s->line, v2r_rd32(r, s->start));
    v2r_wr32(r, s->output, s->compiled);
    for (;;) {
        uint16_t command;
        uint32_t out;
        uint32_t from;

        read_keyword(r, s);
        command = rd16(r, s->found);
        wr16(r, s->command, command);
        out = v2r_rd32(r, s->output);
        if (v2r_rd8(r, v2r_rd32(r, s->text)) == '=') {
            v2r_wr8(r, out++, ASSIGNMENT_LINE);
            v2r_wr32(r, s->text, v2r_rd32(r, s->line));
        } else {
            v2r_set_d16(r, 0, command);
            v2r_set_a(r, 0, out);
            if (command == NOT_FOUND) {
                return;
            }
            v2r_wr8(r, out++, COMPILED_LINE);
            v2r_wr8(r, out++, (uint8_t)command);
        }
        from = v2r_rd32(r, s->text);
        for (;;) {
            const uint8_t c = v2r_rd8(r, from++);

            v2r_wr8(r, out, c);
            if (c == CR) {
                break;
            }
            ++out;
        }
        ++out;
        v2r_wr8(r, out++, v2r_rd8(r, from++));
        v2r_wr32(r, s->output, out);
        v2r_wr32(r, s->line, from);
        v2r_set_a(r, 0, out);
        v2r_set_a(r, 1, from);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Searching the compiled script
 */

/*
 * Moves A0 past the first place where the bytes of the 0-terminated pattern
 * follow one another. A byte that differs is passed over and the pattern
 * starts again from its first byte (without looking back). Leaves A2 on the
 * pattern's 0.
 */
void script_skip_past(v2r_ctx *r, uint32_t pattern)
{
    uint32_t text = v2r_a(r, 0);
    uint32_t at = pattern;
    const unsigned cost = v2r_access_cost(r, 16); /* (the pattern's byte read once by the game) */

    while (v2r_rd8(r, at) != 0) {
        const uint8_t expected = v2r_rd8(r, at++);

        if (v2r_rd8(r, text++) != expected) {
            at = pattern;
        }
    }
    v2r_set_a(r, 0, text);
    v2r_set_a(r, 2, at);
    v2r_access_cost(r, cost);
}

/* The routine: the pattern in A1. */
static void skip_past(v2r_ctx *r)
{
    script_skip_past(r, v2r_a(r, 1));
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

static void read_word_routine(v2r_ctx *r)
{
    script_read_word(r, v2r_data(r));
}

/* The word looked up in the table at A2. */
static void find_word_routine(v2r_ctx *r)
{
    script_find_word(r, v2r_data(r), v2r_a(r, 2));
}

static void read_keyword_routine(v2r_ctx *r)
{
    read_keyword(r, v2r_data(r));
}

static void count_digits_routine(v2r_ctx *r)
{
    count_digits(r, v2r_data(r));
}

static void parse_decimal_routine(v2r_ctx *r)
{
    script_parse_decimal(r, v2r_data(r));
}

static void find_variable_routine(v2r_ctx *r)
{
    script_find_variable(r, v2r_data(r));
}

static void evaluate_routine(v2r_ctx *r)
{
    script_evaluate(r, v2r_data(r));
}

static void read_target_routine(v2r_ctx *r)
{
    read_target(r, v2r_data(r));
}

static void condition_routine(v2r_ctx *r)
{
    script_condition(r, v2r_data(r));
}

#define CODE(field) offsetof(script_code, field)

const script_routine v2_script_language[] = {
    {CODE(read_word), read_word_routine, "script_read_word", 0},
    {CODE(find_word), find_word_routine, "script_find_word", 0},
    {CODE(read_keyword), read_keyword_routine, "script_read_keyword", 0},
    {CODE(count_digits), count_digits_routine, "script_count_digits", 0},
    {CODE(parse_decimal), parse_decimal_routine, "script_parse_decimal", 0},
    {CODE(find_variable), find_variable_routine, "script_find_variable", 0},
    {CODE(evaluate), evaluate_routine, "script_evaluate", 0},
    {CODE(read_target), read_target_routine, "script_read_target", 0},
    {CODE(condition), condition_routine, "script_condition", 0},
    {CODE(split_arguments), split_arguments, "script_split_arguments", 0},
    {CODE(evaluate_arguments), evaluate_arguments, "script_evaluate_arguments", 0},
    {CODE(argument[0]), argument_1, "script_argument_1", 0},
    {CODE(argument[1]), argument_2, "script_argument_2", 0},
    {CODE(argument[2]), argument_3, "script_argument_3", 0},
    {CODE(argument[3]), argument_4, "script_argument_4", 0},
    {CODE(argument[4]), argument_5, "script_argument_5", 0},
    {CODE(argument[5]), argument_6, "script_argument_6", 0},
    {CODE(argument[6]), argument_7, "script_argument_7", 0},
    {CODE(compile), compile_script, "script_compile", 200000000},
    {CODE(skip_past), skip_past, "script_skip_past", 0},
};

const size_t v2_script_language_count = sizeof v2_script_language / sizeof v2_script_language[0];
