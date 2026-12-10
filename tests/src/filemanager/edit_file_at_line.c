/*
   src/filemanager - tests for edit_file_at_line() function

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

#define TEST_SUITE_NAME "/src/filemanager"

#include "tests/mctest.h"

#include "src/vfs/local/local.h"

/* The real edit_file() can't be replaced at link time: editwidget.o is linked in
   anyway for its other symbols. Redirect the call in cmd.c to the mock instead. */
#define edit_file edit_file__mock
#include "src/filemanager/cmd.c"

/* --------------------------------------------------------------------------------------------- */

static int edit_file__calls;
static int hook__calls;
static int hook_calls_at_edit_file;

/* @Mock */
gboolean
edit_file (const edit_arg_t *arg)
{
    (void) arg;

    edit_file__calls++;
    hook_calls_at_edit_file = hook__calls;
    return TRUE;
}

/* --------------------------------------------------------------------------------------------- */

static void
count_hook (void *data)
{
    (void) data;

    hook__calls++;
}

/* --------------------------------------------------------------------------------------------- */

static void
setup (void)
{
    edit_file__calls = 0;
    hook__calls = 0;
    hook_calls_at_edit_file = 0;
    str_init_strings (NULL);
    vfs_init ();
    vfs_init_localfs ();
    add_hook (&select_file_hook, count_hook, NULL);
}

/* --------------------------------------------------------------------------------------------- */

static void
teardown (void)
{
    delete_hook (&select_file_hook, count_hook);
    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

/* Regression test for #4939: Quick view must be refreshed after the editor returns. */
START_TEST (test_select_file_hook_runs_after_internal_editor)
{
    vfs_path_t *vpath;

    vpath = vfs_path_from_str ("/tmp/some_file");
    edit_file_at_line (vpath, TRUE, 1);
    vfs_path_free (vpath, TRUE);

    ck_assert_int_eq (edit_file__calls, 1);
    ck_assert_int_eq (hook_calls_at_edit_file, 0);  // hook runs after the editor, not before
    ck_assert_int_eq (hook__calls, 1);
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
    tcase_add_test (tc_core, test_select_file_hook_runs_after_internal_editor);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
