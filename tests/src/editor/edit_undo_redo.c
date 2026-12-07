/*
   src/editor - tests for undo and redo

   Copyright (C) 2026
   Free Software Foundation, Inc.

   Written by:
   Ilia Maslakov <il.smind@gmail.com>, 2026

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
#include "lib/vfs/path.h"
#include "lib/vfs/vfs.h"
#include "src/selcodepage.h"
#include "src/vfs/local/local.c"

#include "src/editor/edit-impl.h"  // edit_cursor_move()
#include "src/editor/editwidget.h"
#include "src/editor/editmacros.h"  // edit_load_macro_cmd()

static WGroup owner;
static WEdit *test_edit;
static gboolean saved_utf8_display;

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
    saved_utf8_display = mc_global.utf8_display;

    mc_global.sysconfig_dir = (char *) TEST_SHARE_DIR;
    load_codepages_list ();

    edit_options.filesize_threshold = (char *) "64M";
    edit_options.group_undo = FALSE;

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

    // the terminal sends a UTF-8 character one byte at a time
    test_edit->utf8 = TRUE;
    mc_global.utf8_display = TRUE;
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
    mc_global.utf8_display = saved_utf8_display;
    edit_options.group_undo = FALSE;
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
START_TEST (test_redo_line_break)
{
    type_bytes ("a\n");

    edit_execute_key_command (test_edit, CK_BackSpace, -1);
    check_text ("a");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a\n");

    // redo removes the line break again
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("a");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_redo_enter)
{
    type_bytes ("abc\ndef\n");
    edit_cursor_move (test_edit, 3 - test_edit->buffer.curs1);

    edit_execute_key_command (test_edit, CK_Enter, -1);
    check_text ("abc\n\ndef\n");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("abc\ndef\n");

    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("abc\n\ndef\n");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_redo_delete_line_break)
{
    type_bytes ("abc\ndef\n");
    edit_cursor_move (test_edit, 3 - test_edit->buffer.curs1);

    edit_execute_key_command (test_edit, CK_Delete, -1);
    check_text ("abcdef\n");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("abc\ndef\n");

    // redo removes the line break again
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("abcdef\n");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_redo_after_load)
{
    // "one two\nthree\n", compressed with gzip
    static const unsigned char gz[] = {
        0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0xcb, 0xcf,
        0x4b, 0x55, 0x28, 0x29, 0xcf, 0xe7, 0x2a, 0xc9, 0x28, 0x4a, 0x4d, 0xe5,
        0x02, 0x00, 0xe5, 0x02, 0xd5, 0x41, 0x0e, 0x00, 0x00, 0x00,
    };
    char *gzip;
    char *path = NULL;
    int fd;
    edit_arg_t arg;
    WRect r;
    WEdit *edit;

    // the editor reads a ".gz" file through gzip, one byte at a time with edit_insert()
    gzip = g_find_program_in_path ("gzip");
    if (gzip == NULL)
        return;
    g_free (gzip);

    fd = g_file_open_tmp ("mc-test-undo-redo-XXXXXX.gz", &path, NULL);
    ck_assert_int_ge (fd, 0);
    close (fd);
    ck_assert_int_ne (g_file_set_contents (path, (const char *) gz, sizeof (gz), NULL), FALSE);

    vfs_init ();
    vfs_init_localfs ();
    vfs_setup_work_dir ();

    arg.file_vpath = vfs_path_from_str (path);
    arg.line_number = 1;
    rect_init (&r, 0, 0, 24, 80);
    edit = edit_init (NULL, &r, &arg);
    mctest_assert_not_null (edit);
    group_add_widget (&owner, WIDGET (edit));
    ck_assert_int_eq (edit->buffer.size, 14);

    // the load is not an action: redo as the first command does nothing
    edit_execute_key_command (edit, CK_Redo, -1);
    ck_assert_int_eq (edit->buffer.size, 14);
    ck_assert_int_eq (edit->buffer.curs1, 0);
    ck_assert_int_eq (edit->modified, 0);

    edit_clean (edit);
    group_remove_widget (edit);
    g_free (edit);
    vfs_path_free (arg.file_vpath, TRUE);
    vfs_shut ();
    unlink (path);
    g_free (path);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_undo_redo_utf8_char)
{
    // "a", U+0438 (2 bytes), U+65E5 (3 bytes)
    type_bytes ("a\xD0\xB8\xE6\x97\xA5");
    check_text ("a\xD0\xB8\xE6\x97\xA5");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a\xD0\xB8");
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a");

    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("a\xD0\xB8");
    ck_assert_int_eq (test_edit->buffer.curs1, 3);
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("a\xD0\xB8\xE6\x97\xA5");
    ck_assert_int_eq (test_edit->buffer.curs1, 6);

    // the redo of a character is one step for undo
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a\xD0\xB8");
    ck_assert_int_eq (test_edit->buffer.curs1, 3);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_undo_redo_utf8_char_overwrite)
{
    type_bytes ("xy");
    edit_cursor_move (test_edit, -test_edit->buffer.curs1);
    test_edit->overwrite = 1;

    // U+0438 replaces "x": the editor deletes "x" when the last byte of the character comes.
    // edit_translate_key() counts the bytes of an incomplete character in charpoint.
    test_edit->charpoint = 1;
    edit_execute_key_command (test_edit, CK_InsertChar, 0xD0);
    test_edit->charpoint = 0;
    edit_execute_key_command (test_edit, CK_InsertChar, 0xB8);
    check_text ("\xD0\xB8y");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("xy");
    ck_assert_int_eq (test_edit->buffer.curs1, 0);

    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("\xD0\xB8y");
    ck_assert_int_eq (test_edit->buffer.curs1, 2);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_undo_8bit_char)
{
    // in an 8-bit text, 0xA8 and 0xB8 are characters, not parts of a UTF-8 character
    test_edit->utf8 = FALSE;

    type_bytes ("a\xA8\xB8");
    check_text ("a\xA8\xB8");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a\xA8");
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a");

    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("a\xA8");
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("a\xA8\xB8");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_undo_char_of_8bit_terminal)
{
    // an 8-bit terminal sends a character as one key: U+00A9 is not a part of a UTF-8 character
    mc_global.utf8_display = FALSE;

    edit_execute_key_command (test_edit, CK_InsertChar, 'a');
    edit_execute_key_command (test_edit, CK_InsertChar, 0xA9);
    edit_execute_key_command (test_edit, CK_InsertChar, 0xA9);
    check_text ("a\xA9\xA9");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a\xA9");
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("a");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_group_undo_redo_utf8_char)
{
    edit_options.group_undo = TRUE;

    type_bytes ("\xD0\xB0\xD0\xB1");
    check_text ("\xD0\xB0\xD0\xB1");

    // group undo removes the whole word
    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("");

    // redo brings back one character at a time
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("\xD0\xB0");
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("\xD0\xB0\xD0\xB1");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_redo_deleted_line)
{
    type_bytes ("one\ntwo\n");
    edit_cursor_move (test_edit, -test_edit->buffer.curs1);

    edit_execute_key_command (test_edit, CK_DeleteLine, -1);
    check_text ("two\n");

    edit_execute_key_command (test_edit, CK_Undo, -1);
    check_text ("one\ntwo\n");

    // one redo deletes the whole line again
    edit_execute_key_command (test_edit, CK_Redo, -1);
    check_text ("two\n");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_get_utf_before_gap)
{
    int char_length;

    // U+0438 without its second byte: the byte stays in the gap after the cursor
    edit_buffer_insert (&test_edit->buffer, 0xD0);
    edit_buffer_insert (&test_edit->buffer, 0xB8);
    edit_buffer_backspace (&test_edit->buffer);

    edit_buffer_get_utf (&test_edit->buffer, 0, &char_length);
    ck_assert_int_eq (char_length, 0);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_get_utf_across_gap)
{
    edit_buffer_t *buf = &test_edit->buffer;
    int char_length;

    // the cursor is in U+0438: the gap after the first byte has the second byte of U+0430
    edit_buffer_insert (buf, 0xD0);
    edit_buffer_insert (buf, 0xB0);
    edit_buffer_backspace (buf);
    edit_buffer_insert_ahead (buf, 0xB8);

    ck_assert_int_eq (edit_buffer_get_utf (buf, 0, &char_length), 0x438);
    ck_assert_int_eq (char_length, 2);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_get_utf_across_chunks)
{
    const off_t chunk_size = 65536;  // EDIT_BUF_SIZE of editbuffer.c
    edit_buffer_t *buf = &test_edit->buffer;
    int char_length;

    // U+0438, filler, U+0438: the text is 1 byte longer than a chunk
    edit_buffer_insert (buf, 0xD0);
    edit_buffer_insert (buf, 0xB8);
    for (off_t i = 2; i < chunk_size - 1; i++)
        edit_buffer_insert (buf, 'a');
    edit_buffer_insert (buf, 0xD0);
    edit_buffer_insert (buf, 0xB8);

    // before the cursor: the first byte of the last character is the last byte of a chunk
    ck_assert_int_eq (edit_buffer_get_utf (buf, chunk_size - 1, &char_length), 0x438);
    ck_assert_int_eq (char_length, 2);

    while (buf->curs1 != 0)
        edit_buffer_insert_ahead (buf, edit_buffer_backspace (buf));

    // after the cursor, the chunks start from the end of the text: the same for the first character
    ck_assert_int_eq (edit_buffer_get_utf (buf, 0, &char_length), 0x438);
    ck_assert_int_eq (char_length, 2);
    ck_assert_int_eq (edit_buffer_get_utf (buf, chunk_size - 1, &char_length), 0x438);
    ck_assert_int_eq (char_length, 2);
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
    tcase_add_test (tc_core, test_redo_line_break);
    tcase_add_test (tc_core, test_redo_enter);
    tcase_add_test (tc_core, test_redo_delete_line_break);
    tcase_add_test (tc_core, test_redo_after_load);
    tcase_add_test (tc_core, test_undo_redo_utf8_char);
    tcase_add_test (tc_core, test_undo_redo_utf8_char_overwrite);
    tcase_add_test (tc_core, test_undo_8bit_char);
    tcase_add_test (tc_core, test_undo_char_of_8bit_terminal);
    tcase_add_test (tc_core, test_group_undo_redo_utf8_char);
    tcase_add_test (tc_core, test_redo_deleted_line);
    tcase_add_test (tc_core, test_get_utf_before_gap);
    tcase_add_test (tc_core, test_get_utf_across_gap);
    tcase_add_test (tc_core, test_get_utf_across_chunks);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
