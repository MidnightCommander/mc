/*
   src/diffviewer - tests for do_merge_hunk()

   Copyright (C) 2026
   Free Software Foundation, Inc.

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

#define TEST_SUITE_NAME "/src/diffviewer"

#include "tests/mctest.h"

#include <glib/gstdio.h>

#include "src/vfs/local/local.c"

#include "src/diffviewer/ydiff.c"

/* --------------------------------------------------------------------------------------------- */

static char *test_dir;
static WDiff dview;

/* --------------------------------------------------------------------------------------------- */

static void
setup (void)
{
    diff_place_t ord;

    str_init_strings (NULL);
    vfs_init ();
    vfs_init_localfs ();
    vfs_setup_work_dir ();

    test_dir = g_dir_make_tmp ("mc-test-XXXXXX", NULL);
    ck_assert_ptr_nonnull (test_dir);

    memset (&dview, 0, sizeof (dview));
    dview.dsrc = DATA_SRC_MEM;

    for (ord = DIFF_LEFT; ord < DIFF_COUNT; ord++)
    {
        dview.file[ord] = g_build_filename (test_dir, ord == DIFF_LEFT ? "left" : "right", NULL);
        dview.merged[ord] = TRUE;  // no backup
        dview.a[ord] = g_array_new (FALSE, FALSE, sizeof (DIFFLN));
        g_array_set_clear_func (dview.a[ord], cc_free_elt);
    }
}

static void
teardown (void)
{
    diff_place_t ord;

    for (ord = DIFF_LEFT; ord < DIFF_COUNT; ord++)
    {
        g_array_free (dview.a[ord], TRUE);
        g_unlink (dview.file[ord]);
        g_free ((char *) dview.file[ord]);
    }

    g_rmdir (test_dir);
    g_free (test_dir);

    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

/* @DataSource("do_merge_hunk_ds") */
static const struct do_merge_hunk_ds
{
    const char *left;
    const char *right;
    DIFFCMD ops[2];  // differences as found by diff
    int skip_rows;
    const char *expected_left;   // after merging into the left file
    const char *expected_right;  // after merging into the right file
} do_merge_hunk_ds[] = {
    {
        // 0. the hunk is on the first line
        "X\na\nb\n",
        "a\nb\n",
        { { { { 1, 1 }, { 0, 0 } }, 'd' } },
        0,
        "a\nb\n",
        "X\na\nb\n",
    },
    {
        // 1. the hunk is on the second line
        "a\nX\nb\nc\n",
        "a\nb\nc\n",
        { { { { 2, 2 }, { 1, 1 } }, 'd' } },
        1,
        "a\nb\nc\n",
        "a\nX\nb\nc\n",
    },
    {
        // 2. changed line
        "a\nb\nX\nc\n",
        "a\nb\nY\nc\n",
        { { { { 3, 3 }, { 3, 3 } }, 'c' } },
        2,
        "a\nb\nY\nc\n",
        "a\nb\nX\nc\n",
    },
    {
        // 3. the hunk is at the end
        "a\nb\n",
        "a\nb\nX\nY\n",
        { { { { 2, 2 }, { 3, 4 } }, 'a' } },
        2,
        "a\nb\nX\nY\n",
        "a\nb\n",
    },
    {
        // 4. the hunk starts above the current row
        "a\nb\nX\nY\nc\nd\n",
        "a\nb\nZ\nc\nd\n",
        { { { { 3, 4 }, { 3, 3 } }, 'c' } },
        3,
        "a\nb\nZ\nc\nd\n",
        "a\nb\nX\nY\nc\nd\n",
    },
    {
        // 5. only the current hunk is merged
        "a\nX\nb\nY\nc\n",
        "a\nb\nc\n",
        { { { { 2, 2 }, { 1, 1 } }, 'd' }, { { { 4, 4 }, { 2, 2 } }, 'd' } },
        3,
        "a\nX\nb\nc\n",
        "a\nb\nY\nc\n",
    },
    {
        // 6. no hunk at the current row
        "a\nX\nb\n",
        "a\nY\nb\n",
        { { { { 2, 2 }, { 2, 2 } }, 'c' } },
        0,
        "a\nX\nb\n",
        "a\nY\nb\n",
    },
    {
        // 7. the line after the hunk differs in ignored spaces only
        "a\nX\nb  c\n",
        "a\nb c\n",
        { { { { 2, 2 }, { 1, 1 } }, 'd' } },
        1,
        "a\nb  c\n",
        "a\nX\nb c\n",
    },
    {
        // 8. no newline before the hunk (ignored difference)
        "a\nb",
        "a\nb\nX\n",
        { { { { 2, 2 }, { 3, 3 } }, 'a' } },
        2,
        "a\nb\nX\n",
        "a\nb\n",
    },
};

/* --------------------------------------------------------------------------------------------- */

static void
check_merge (const char *left, const char *right, const DIFFCMD ops[2], int skip_rows,
             action_direction_t direction, const char *expected_left, const char *expected_right)
{
    char *actual_left, *actual_right;
    GArray *a;
    diff_place_t ord;

    // given
    ck_assert (g_file_set_contents (dview.file[DIFF_LEFT], left, -1, NULL));
    ck_assert (g_file_set_contents (dview.file[DIFF_RIGHT], right, -1, NULL));

    a = g_array_new (FALSE, FALSE, sizeof (DIFFCMD));
    g_array_append_vals (a, ops, ops[1].cmd == 0 ? 1 : 2);

    for (ord = DIFF_LEFT; ord < DIFF_COUNT; ord++)
    {
        PRINTER_CTX ctx = {
            .a = g_array_set_size (dview.a[ord], 0),
            .dsrc = dview.dsrc,
        };

        ck_assert_int_eq (dff_reparse (ord, dview.file[ord], a, printer, &ctx), 0);
    }

    g_array_free (a, TRUE);

    dview.skip_rows = skip_rows;

    // when
    do_merge_hunk (&dview, direction);

    // then
    ck_assert (g_file_get_contents (dview.file[DIFF_LEFT], &actual_left, NULL, NULL));
    ck_assert (g_file_get_contents (dview.file[DIFF_RIGHT], &actual_right, NULL, NULL));

    mctest_assert_str_eq (actual_left, expected_left);
    mctest_assert_str_eq (actual_right, expected_right);

    g_free (actual_left);
    g_free (actual_right);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test(dataSource = "do_merge_hunk_ds") */
START_PARAMETRIZED_TEST (test_do_merge_hunk, do_merge_hunk_ds)
{
    // FROM_LEFT_TO_RIGHT changes the left file
    check_merge (data->left, data->right, data->ops, data->skip_rows, FROM_LEFT_TO_RIGHT,
                 data->expected_left, data->right);
    check_merge (data->left, data->right, data->ops, data->skip_rows, FROM_RIGHT_TO_LEFT,
                 data->left, data->expected_right);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_do_merge_hunk_after_long_line)
{
    const DIFFCMD ops[2] = { { { { 3, 3 }, { 2, 2 } }, 'd' } };
    char *line, *left, *right;

    line = g_strnfill (BUF_10K + 1, 'a');
    left = g_strconcat (line, "\na\nX\nb\n", (char *) NULL);
    right = g_strconcat (line, "\na\nb\n", (char *) NULL);

    check_merge (left, right, ops, 2, FROM_LEFT_TO_RIGHT, right, right);
    check_merge (left, right, ops, 2, FROM_RIGHT_TO_LEFT, left, left);

    g_free (right);
    g_free (left);
    g_free (line);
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
    mctest_add_parameterized_test (tc_core, test_do_merge_hunk, do_merge_hunk_ds);
    tcase_add_test (tc_core, test_do_merge_hunk_after_long_line);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
