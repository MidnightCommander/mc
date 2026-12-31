/*
   src/filemanager - tests for link_cmd()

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

/* Redirect the calls in cmd.c to the mocks. */
#define get_other_type  get_other_type__mock
#define get_other_panel get_other_panel__mock
#define symlink_box     symlink_box__mock
#include "src/filemanager/cmd.c"

/* --------------------------------------------------------------------------------------------- */

static panel_view_mode_t get_other_type__return_value;
static char *symlink_box__existing;

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
panel_view_mode_t
get_other_type (void)
{
    return get_other_type__return_value;
}

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
WPanel *
get_other_panel (void)
{
    return NULL;  // there is no file list
}

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
void
symlink_box (const vfs_path_t *existing_vpath, const vfs_path_t *new_vpath, char **ret_existing,
             char **ret_new)
{
    (void) new_vpath;
    (void) ret_existing;
    (void) ret_new;

    symlink_box__existing = g_strdup (vfs_path_as_str (existing_vpath));
}

/* --------------------------------------------------------------------------------------------- */

static void
setup (void)
{
    str_init_strings (NULL);
    vfs_init ();
    vfs_init_localfs ();
    vfs_set_raw_current_dir (vfs_path_from_str ("/parent/dir"));

    current_panel = g_new0 (WPanel, 1);
    current_panel->cwd_vpath = vfs_path_from_str ("/parent/dir");
    current_panel->dir.size = 1;
    current_panel->dir.len = 1;
    current_panel->dir.list = g_new0 (file_entry_t, 1);
}

/* --------------------------------------------------------------------------------------------- */

static void
teardown (void)
{
    g_free (symlink_box__existing);

    dir_list_free_list (&current_panel->dir);
    vfs_path_free (current_panel->cwd_vpath, TRUE);
    MC_PTR_FREE (current_panel);

    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

static const struct relative_symlink_ds
{
    panel_view_mode_t other_type;
    const char *fname;
    const char *expected;
} relative_symlink_ds[] = {
    { view_info, "file", "file" },  { view_tree, "file", "file" },
    { view_quick, "file", "file" }, { view_info, "sub/file", "file" },  // panelized
    { view_info, "..", "parent" },
};

/* --------------------------------------------------------------------------------------------- */

START_PARAMETRIZED_TEST (test_relative_symlink_without_other_file_list, relative_symlink_ds)
{
    get_other_type__return_value = data->other_type;
    current_panel->dir.list[0].fname = g_string_new (data->fname);

    link_cmd (LINK_SYMLINK_RELATIVE);

    mctest_assert_str_eq (symlink_box__existing, data->expected);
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
    mctest_add_parameterized_test (tc_core, test_relative_symlink_without_other_file_list,
                                   relative_symlink_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
