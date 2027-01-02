/*
   src/editor - tests for the marks of the selection

   Copyright (C) 2026
   Free Software Foundation, Inc.

   Written by:
   Yury V. Zaytsev <yury@shurup.com>, 2026

   This file is part of the Midnight Commander.

   The Midnight Commander is free software: you can redistribute it
   and/or modify it under the terms of the GNU General Public License as
   published by the Free Software Foundation, either version 3 of the License,
   or (at your option) any later version.

   The Midnight Commander is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#define TEST_SUITE_NAME "/src/editor"

#include "tests/mctest.h"

#include "lib/charsets.h"
#include "lib/keybind.h"
#include "src/selcodepage.h"

#include "src/editor/edit-impl.h"
#include "src/editor/editwidget.h"
#include "src/editor/editmacros.h"  // edit_load_macro_cmd()

static WGroup owner;
static WEdit *test_edit;
static edit_options_t saved_edit_options;

/* --------------------------------------------------------------------------------------------- */
/* @Mock */
void
message (int flags, const char *title, const char *text, ...)
{
    (void) flags;
    (void) title;
    (void) text;
}

/* --------------------------------------------------------------------------------------------- */
/* @Mock */
void
edit_load_syntax (WEdit *edit, GPtrArray *pnames, const char *type)
{
    (void) edit;
    (void) pnames;
    (void) type;
}

/* --------------------------------------------------------------------------------------------- */
/* @Mock */
int
edit_get_syntax_color (WEdit *edit, off_t byte_index)
{
    (void) edit;
    (void) byte_index;

    return 0;
}

/* --------------------------------------------------------------------------------------------- */
/* @Mock */
gboolean
edit_load_macro_cmd (WEdit *edit)
{
    (void) edit;

    return FALSE;
}

/* --------------------------------------------------------------------------------------------- */

/* @Before */
static void
setup (void)
{
    WRect r;

    str_init_strings (NULL);

    mc_global.sysconfig_dir = (char *) TEST_SHARE_DIR;
    load_codepages_list ();

    saved_edit_options = edit_options;
    edit_options.filesize_threshold = (char *) "64M";

    rect_init (&r, 0, 0, 24, 80);
    test_edit = edit_init (NULL, &r, NULL);
    memset (&owner, 0, sizeof (owner));
    group_add_widget (&owner, WIDGET (test_edit));

    mc_global.source_codepage = 0;
    mc_global.display_codepage = 0;
    cp_source = "ASCII";
    cp_display = "ASCII";

    do_set_codepage (0);
    edit_set_codeset (test_edit);
}

/* --------------------------------------------------------------------------------------------- */

/* @After */
static void
teardown (void)
{
    edit_clean (test_edit);
    group_remove_widget (test_edit);
    g_free (test_edit);

    free_codepages_list ();
    str_uninit_strings ();

    edit_options = saved_edit_options;
}

/* --------------------------------------------------------------------------------------------- */

static void
type_bytes (const char *s)
{
    for (; *s != '\0'; s++)
        edit_execute_key_command (test_edit, CK_InsertChar, (unsigned char) *s);
}

/* --------------------------------------------------------------------------------------------- */

static void
check_text (const char *expected)
{
    GString *actual;

    actual = g_string_new ("");
    for (off_t i = 0; i < test_edit->buffer.size; i++)
        g_string_append_c (actual, (char) edit_buffer_get_byte (&test_edit->buffer, i));

    mctest_assert_str_eq (actual->str, expected);
    g_string_free (actual, TRUE);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_undo_delete_before_selection)
{
    edit_options.persistent_selections = TRUE;

    type_bytes ("abcdef");

    // start the selection before "e" and move its end to the cursor before "b"
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Mark, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);

    // delete "b" and "c": the bytes before the start of the selection
    edit_execute_key_command (test_edit, CK_Delete, -1);
    edit_execute_key_command (test_edit, CK_Delete, -1);
    check_text ("adef");
    ck_assert_int_eq (test_edit->mark1, 2);
    ck_assert_int_eq (test_edit->mark2, -1);

    type_bytes ("x");
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("adef");

    // the end of the selection still follows the cursor
    ck_assert_int_eq (test_edit->mark1, 2);
    ck_assert_int_eq (test_edit->mark2, -1);
    ck_assert_int_eq (test_edit->end_mark_curs, -1);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_end_mark_curs_moves_with_text)
{
    edit_options.persistent_selections = TRUE;

    type_bytes ("abcdef");

    // select "de"
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Mark, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Mark, -1);
    ck_assert_int_eq (test_edit->mark1, 3);
    ck_assert_int_eq (test_edit->mark2, 5);
    ck_assert_int_eq (test_edit->end_mark_curs, 5);

    // type before the selection
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    type_bytes ("x");
    check_text ("axbcdef");
    ck_assert_int_eq (test_edit->mark1, 4);
    ck_assert_int_eq (test_edit->mark2, 6);
    ck_assert_int_eq (test_edit->end_mark_curs, 6);

    // delete before the selection
    edit_execute_key_command (test_edit, CK_BackSpace, -1);
    edit_execute_key_command (test_edit, CK_Delete, -1);
    check_text ("acdef");
    ck_assert_int_eq (test_edit->mark1, 2);
    ck_assert_int_eq (test_edit->mark2, 4);
    ck_assert_int_eq (test_edit->end_mark_curs, 4);

    // delete in the selection: its start does not move
    edit_execute_key_command (test_edit, CK_Right, -1);
    edit_execute_key_command (test_edit, CK_Delete, -1);
    check_text ("acef");
    ck_assert_int_eq (test_edit->mark1, 2);
    ck_assert_int_eq (test_edit->mark2, 3);
    ck_assert_int_eq (test_edit->end_mark_curs, 3);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_redo_keeps_marks_in_text)
{
    edit_options.persistent_selections = TRUE;

    type_bytes ("abcdef");

    // select "de"
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Mark, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Mark, -1);

    // type before the selection
    edit_execute_key_command (test_edit, CK_Left, -1);
    edit_execute_key_command (test_edit, CK_Left, -1);
    type_bytes ("x");
    check_text ("axbcdef");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("abcdef");

    // undo saved the marks for redo: redo must not read end_mark_curs as mark2
    for (int i = 0; i < 4; i++)
    {
        edit_execute_key_command (test_edit, CK_Redo, -1);
        ck_assert_int_le (test_edit->mark1, test_edit->buffer.size);
        ck_assert_int_le (test_edit->mark2, test_edit->buffer.size);
    }

    check_text ("axbcdef");
    ck_assert_int_eq (test_edit->mark1, 4);
    ck_assert_int_eq (test_edit->mark2, 6);
    ck_assert_int_eq (test_edit->end_mark_curs, 6);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_column_block_with_old_end_mark_curs)
{
    off_t start_mark, end_mark;

    type_bytes ("abcd\nefgh\n");

    /* A complete column selection of the columns 0 and 1 in two lines: from the 'c' in the
       first line to the 'e' in the second line. Undo can bring back such marks together
       with end_mark_curs of some other time. */
    edit_set_markers (test_edit, 2, 5, 2, 0);
    test_edit->column_highlight = 1;
    test_edit->end_mark_curs = 0;

    ck_assert_int_eq (eval_marks (test_edit, &start_mark, &end_mark), TRUE);

    // the block starts at the 'a', not at the 'c'
    ck_assert_int_eq (start_mark, 0);
    ck_assert_int_eq (end_mark, 7);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

int
main (void)
{
    TCase *tc_core;

    tc_core = tcase_create ("Core");

    tcase_add_checked_fixture (tc_core, setup, teardown);

    // Add new tests here: ***************
    tcase_add_test (tc_core, test_undo_delete_before_selection);
    tcase_add_test (tc_core, test_end_mark_curs_moves_with_text);
    tcase_add_test (tc_core, test_redo_keeps_marks_in_text);
    tcase_add_test (tc_core, test_column_block_with_old_end_mark_curs);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
