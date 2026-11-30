/*
 * The rewritten routines and a language's scripts (lang/scripts.h): where the
 * routines that read a script turn on the writer of its dialogue (text.c,
 * display_set_language_writer in display.h), for the program that runs it.
 */
#ifndef V2_VALIS2_LANGUAGE_H
#define V2_VALIS2_LANGUAGE_H

#include <stdbool.h>

/* The writer of the cutscenes of VAL1 (WMOJI), of the opening (GLANG's MOJI). */
void language_writer_val1(bool on);
void language_writer_glang(bool on);

#endif
