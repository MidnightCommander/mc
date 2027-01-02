/*
   src/editor - tests for edit_save_file()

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

#define TEST_SUITE_NAME "/src/editor"

#include "tests/mctest.h"

#include "src/vfs/local/local.h"

/* --------------------------------------------------------------------------------------------- */
/* mocked functions */
/* --------------------------------------------------------------------------------------------- */

static int mock_ferror (FILE *stream);
static int mock_fclose (FILE *stream);

// route the ferror() and fclose() calls of the editor through the mocks
#undef ferror
#define ferror(stream) mock_ferror (stream)
#define fclose(stream) mock_fclose (stream)
#include "src/editor/editcmd.c"
#undef ferror
#undef fclose

// whether an earlier write has failed
static gboolean mock_ferror__error;

/* @Mock */
static int
mock_ferror (FILE *stream)
{
    return mock_ferror__error ? 1 : ferror (stream);
}

// whether the rest of the buffer cannot be written
static gboolean mock_fclose__error;

/* @Mock */
static int
mock_fclose (FILE *stream)
{
    const int result = fclose (stream);

    return mock_fclose__error ? EOF : result;
}

/* --------------------------------------------------------------------------------------------- */

static WEdit *test_edit;
static vfs_path_t *file_vpath;

/* --------------------------------------------------------------------------------------------- */

static void
setup (void)
{
    char *filename;
    int fd;

    str_init_strings (NULL);
    vfs_init ();
    vfs_init_localfs ();
    vfs_setup_work_dir ();

    fd = g_file_open_tmp ("mctest-XXXXXX", &filename, NULL);
    ck_assert_int_ne (fd, -1);
    close (fd);
    file_vpath = vfs_path_from_str (filename);
    g_free (filename);

    test_edit = g_new0 (WEdit, 1);
    test_edit->stat1.st_uid = getuid ();
    test_edit->stat1.st_gid = getgid ();
    test_edit->stat1.st_mode = S_IRUSR | S_IWUSR;
    edit_buffer_init (&test_edit->buffer, 0);
    edit_buffer_insert (&test_edit->buffer, 'a');
    edit_buffer_insert (&test_edit->buffer, '\n');
}

/* --------------------------------------------------------------------------------------------- */

static void
teardown (void)
{
    edit_buffer_clean (&test_edit->buffer);
    MC_PTR_FREE (test_edit);

    mc_unlink (file_vpath);
    vfs_path_free (file_vpath, TRUE);

    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

static const struct save_error_ds
{
    LineBreaks lb;
    gboolean ferror_error;
    gboolean fclose_error;
    int expected;
} save_error_ds[] = {
    { LB_UNIX, FALSE, FALSE, 1 },  // no error
    { LB_UNIX, FALSE, TRUE, 0 },   // error in fclose()
    { LB_WIN, FALSE, TRUE, 0 },    //
    { LB_MAC, FALSE, TRUE, 0 },    //
    { LB_UNIX, TRUE, FALSE, 0 },   // error in an earlier write
};

/* --------------------------------------------------------------------------------------------- */

START_PARAMETRIZED_TEST (test_save_error_with_changed_line_breaks, save_error_ds)
{
    // given
    test_edit->lb = data->lb;
    mock_ferror__error = data->ferror_error;
    mock_fclose__error = data->fclose_error;

    // when
    const int saved = edit_save_file (test_edit, file_vpath);

    // then
    ck_assert_int_eq (saved, data->expected);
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
    mctest_add_parameterized_test (tc_core, test_save_error_with_changed_line_breaks,
                                   save_error_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
