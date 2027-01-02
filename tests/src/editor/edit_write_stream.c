/*
   src/editor - tests for saving with conversion of line breaks

   Copyright (C) 2026
   Free Software Foundation, Inc.

   Written by:
   Kuzin Andrey <kuzinandrey@yandex.ru>, 2026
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

#include <stdio.h>

#include "lib/charsets.h"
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
load_text (const char *text)
{
    for (; *text != '\0'; text++)
        edit_insert (test_edit, (unsigned char) *text);
}

/* --------------------------------------------------------------------------------------------- */

static const struct test_write_stream_ds
{
    const char *in;
    LineBreaks lb;
    const char *out;
} test_write_stream_ds[] = {
    // no conversion
    { "a\r\nb\n\rc\r", LB_ASIS, "a\r\nb\n\rc\r" },
    // each "\r\n", "\r" and "\n" is one line break
    { "a\nb\n", LB_UNIX, "a\nb\n" },
    { "a\nb\n", LB_WIN, "a\r\nb\r\n" },
    { "a\nb\n", LB_MAC, "a\rb\r" },
    { "a\r\nb\r\n", LB_UNIX, "a\nb\n" },
    { "a\r\nb\r\n", LB_WIN, "a\r\nb\r\n" },
    { "a\r\nb\r\n", LB_MAC, "a\rb\r" },
    { "a\rb\r", LB_UNIX, "a\nb\n" },
    { "a\rb\r", LB_WIN, "a\r\nb\r\n" },
    { "a\rb\r", LB_MAC, "a\rb\r" },
    // the last line has no line break
    { "a\nb", LB_WIN, "a\r\nb" },
    { "a\r\nb", LB_UNIX, "a\nb" },
    { "abc", LB_WIN, "abc" },
    // empty lines
    { "\n\n", LB_WIN, "\r\n\r\n" },
    { "a\r\n\r\nb", LB_UNIX, "a\n\nb" },
    { "a\n\nb", LB_MAC, "a\r\rb" },
    // a line break after a line break of a different type
    { "a\n\rb", LB_UNIX, "a\n\nb" },
    { "a\n\r\nb", LB_MAC, "a\r\rb" },
    { "a\r\r\nb", LB_UNIX, "a\n\nb" },
};

/* @Test(dataSource = "test_write_stream_ds") */
START_PARAMETRIZED_TEST (test_write_stream, test_write_stream_ds)
{
    char *mem = NULL;
    size_t mem_size = 0;
    FILE *f;
    off_t written;

    // given
    load_text (data->in);
    test_edit->lb = data->lb;

    // when
    f = open_memstream (&mem, &mem_size);
    written = edit_write_stream (test_edit, f);
    fclose (f);

    // then
    ck_assert_int_eq (written, test_edit->buffer.size);
    mctest_assert_str_eq (mem, data->out);
    free (mem);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

int
main (void)
{
    TCase *tc_core;

    tc_core = tcase_create ("Core");

    tcase_add_checked_fixture (tc_core, setup, teardown);

    // Add new tests here: ***************
    mctest_add_parameterized_test (tc_core, test_write_stream, test_write_stream_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
