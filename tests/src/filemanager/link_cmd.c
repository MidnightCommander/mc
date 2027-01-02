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
#define mc_lstat        mc_lstat__mock

int mc_lstat__mock (const vfs_path_t *vpath, struct stat *buf);

#include "src/filemanager/cmd.c"

/* --------------------------------------------------------------------------------------------- */

static panel_view_mode_t get_other_type__return_value;
static WPanel *get_other_panel__return_value;
static char *symlink_box__existing;
static char *symlink_box__new;
static const char *mc_lstat__existing;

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
    return get_other_panel__return_value;
}

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
void
symlink_box (const vfs_path_t *existing_vpath, const vfs_path_t *new_vpath, char **ret_existing,
             char **ret_new)
{
    (void) ret_existing;
    (void) ret_new;

    symlink_box__existing = g_strdup (vfs_path_as_str (existing_vpath));
    symlink_box__new = g_strdup (vfs_path_as_str (new_vpath));
}

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
int
mc_lstat (const vfs_path_t *vpath, struct stat *buf)
{
    (void) buf;

    return g_strcmp0 (vfs_path_as_str (vpath), mc_lstat__existing) == 0 ? 0 : -1;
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

    get_other_panel__return_value = NULL;  // there is no file list
    mc_lstat__existing = NULL;
}

/* --------------------------------------------------------------------------------------------- */

static void
teardown (void)
{
    g_free (symlink_box__existing);
    g_free (symlink_box__new);

    dir_list_free_list (&current_panel->dir);
    vfs_path_free (current_panel->cwd_vpath, TRUE);
    MC_PTR_FREE (current_panel);

    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

static const struct symlink_ds
{
    link_type_t link_type;
    panel_view_mode_t other_type;
    const char *other_dir;
    const char *fname;
    const char *used_name;
    const char *expected_existing;
    const char *expected_new;
} symlink_ds[] = {
    // the other panel isn't a file list
    { LINK_SYMLINK_RELATIVE, view_info, NULL, "file", NULL, "file", "/parent/dir/link-file" },
    { LINK_SYMLINK_RELATIVE, view_tree, NULL, "file", NULL, "file", "/parent/dir/link-file" },
    { LINK_SYMLINK_RELATIVE, view_quick, NULL, "file", NULL, "file", "/parent/dir/link-file" },
    { LINK_SYMLINK_ABSOLUTE, view_info, NULL, "file", NULL, "/parent/dir/file",
      "/parent/dir/link-file" },
    { LINK_SYMLINK_RELATIVE, view_info, NULL, "file", "/parent/dir/link-file", "file",
      "/parent/dir/link2-file" },
    { LINK_SYMLINK_RELATIVE, view_info, NULL, "sub/file", NULL, "file",
      "/parent/dir/sub/link-file" },  // panelized
    { LINK_SYMLINK_RELATIVE, view_info, NULL, "..", NULL, "parent", "/parent" },
    // the other panel is a file list
    { LINK_SYMLINK_ABSOLUTE, view_listing, "/parent/other", "file", NULL, "/parent/dir/file",
      "/parent/other/file" },
};

/* --------------------------------------------------------------------------------------------- */

START_PARAMETRIZED_TEST (test_symlink_suggestion, symlink_ds)
{
    WPanel other = { 0 };

    if (data->other_dir != NULL)
    {
        other.cwd_vpath = vfs_path_from_str (data->other_dir);
        get_other_panel__return_value = &other;
    }

    get_other_type__return_value = data->other_type;
    mc_lstat__existing = data->used_name;
    current_panel->dir.list[0].fname = g_string_new (data->fname);

    link_cmd (data->link_type);

    mctest_assert_str_eq (symlink_box__existing, data->expected_existing);
    mctest_assert_str_eq (symlink_box__new, data->expected_new);

    vfs_path_free (other.cwd_vpath, TRUE);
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
    mctest_add_parameterized_test (tc_core, test_symlink_suggestion, symlink_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
