/*
   src/filemanager - tests for the copy and move operations on the marked files
   of a panel

   Copyright (C) 2026-2027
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

#include <errno.h>
#include <ftw.h>
#include <sys/stat.h>

#include <glib/gstdio.h>

#include "lib/file-entry.h"
#include "lib/search.h"
#include "lib/strutil.h"
#include "lib/util.h"
#include "lib/vfs/vfs.h"
#include "lib/widget.h"

#include "src/vfs/local/local.c"

#include "src/filemanager/file.h"
#include "src/filemanager/filegui.h"
#include "src/filemanager/layout.h"
#include "src/filemanager/panel.h"
#include "src/setup.h"

MC_TESTABLE FileProgressStatus move_file_file (const WPanel *panel, file_op_context_t *ctx,
                                               const char *s, const char *d);
MC_TESTABLE FileProgressStatus process_marked_files (WPanel *panel, file_op_context_t *ctx,
                                                     const char *dest);

/* --------------------------------------------------------------------------------------------- */
/* mocked user interface                                                                         */
/* --------------------------------------------------------------------------------------------- */

/* @ThenReturnValue: answer to the "File exists" query for the file with this name, or for all */
static const char *query_replace__name;
static FileProgressStatus query_replace__return_value;
static int query_replace__call_count;

/* @Mock */
FileProgressStatus
file_progress_real_query_replace (file_op_context_t *ctx, enum OperationMode mode, const char *src,
                                  struct stat *src_stat, const char *dst, struct stat *dst_stat)
{
    (void) ctx;
    (void) mode;
    (void) src_stat;
    (void) dst;
    (void) dst_stat;

    query_replace__call_count++;

    if (query_replace__name == NULL || strcmp (x_basename (src), query_replace__name) == 0)
        return query_replace__return_value;

    return FILE_CONT;
}

/* --------------------------------------------------------------------------------------------- */

/* @ThenReturnValue: state of the buttons of the progress dialog */
static FileProgressStatus check_buttons__return_value;

/* @Mock */
FileProgressStatus
file_progress_check_buttons (file_op_context_t *ctx)
{
    (void) ctx;

    return check_buttons__return_value;
}

/* --------------------------------------------------------------------------------------------- */

/* @ThenReturnValue: index of the button selected in each successive error dialog */
static int query_dialog__return_values[4];
static int query_dialog__call_count;

/* @Mock */
int
query_dialog (const char *header, const char *text, int flags, int count, ...)
{
    (void) header;
    (void) text;
    (void) flags;
    (void) count;

    ck_assert_int_lt (query_dialog__call_count, (int) G_N_ELEMENTS (query_dialog__return_values));

    return query_dialog__return_values[query_dialog__call_count++];
}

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
mc_refresh (void)
{
}

/* --------------------------------------------------------------------------------------------- */
/* fault injection into the local file system                                                    */
/* --------------------------------------------------------------------------------------------- */

static int rename__errno;      // if not 0: every rename fails with this error
static int unlink__errno;      // if not 0: every unlink fails with this error
static int lstat__fail_count;  // number of the next lstat calls that fail with ENOENT
static int write__fail_count;  // number of the next write calls that fail with EIO

static int
test_rename (const vfs_path_t *vpath1, const vfs_path_t *vpath2)
{
    if (rename__errno == 0)
        return local_rename (vpath1, vpath2);

    errno = rename__errno;
    return (-1);
}

static int
test_unlink (const vfs_path_t *vpath)
{
    if (unlink__errno == 0)
        return local_unlink (vpath);

    errno = unlink__errno;
    return (-1);
}

static int
test_lstat (const vfs_path_t *vpath, struct stat *buf)
{
    if (lstat__fail_count == 0)
        return local_lstat (vpath, buf);

    lstat__fail_count--;
    errno = ENOENT;
    return (-1);
}

static ssize_t
test_write (void *data, const char *buf, size_t nbyte)
{
    if (write__fail_count == 0)
        return local_write (data, buf, nbyte);

    write__fail_count--;
    errno = EIO;
    return (-1);
}

/* --------------------------------------------------------------------------------------------- */
/* fixture                                                                                       */
/* --------------------------------------------------------------------------------------------- */

// indexes of the buttons of the error dialog, see real_do_file_error()
#define ERROR_IGNORE 0
#define ERROR_RETRY  2
#define ERROR_ABORT  3
// index of the button of the "Incomplete file was retrieved" dialog, see copy_file_file()
#define INCOMPLETE_DELETE 0

static char *base_dir, *src_dir, *dst_dir, *dest;
static WPanel *panel;
static file_op_context_t *ctx;

static char *
src_path (const char *name)
{
    return g_build_filename (src_dir, name, (char *) NULL);
}

static char *
dst_path (const char *name)
{
    return g_build_filename (dst_dir, name, (char *) NULL);
}

static void
make_file (const char *dir, const char *name, const char *content)
{
    char *path;

    path = g_build_filename (dir, name, (char *) NULL);
    ck_assert (g_file_set_contents (path, content, -1, NULL));
    g_free (path);
}

static void
assert_file (const char *dir, const char *name, const char *expected_content)
{
    char *path;
    char *content = NULL;

    path = g_build_filename (dir, name, (char *) NULL);

    if (expected_content == NULL)
        ck_assert_msg (!g_file_test (path, G_FILE_TEST_EXISTS), "%s must not exist", path);
    else
    {
        ck_assert_msg (g_file_get_contents (path, &content, NULL, NULL), "%s must exist", path);
        mctest_assert_str_eq (content, expected_content);
        g_free (content);
    }

    g_free (path);
}

/* Add the existing file of the source directory to the panel as the marked one */
static void
panel_add_marked (const char *name)
{
    file_entry_t *fe = &panel->dir.list[panel->dir.len++];
    char *path;

    path = src_path (name);
    ck_assert_int_eq (lstat (path, &fe->st), 0);
    g_free (path);

    fe->fname = g_string_new (name);
    fe->f.marked = 1;
    panel->marked++;
    if (S_ISDIR (fe->st.st_mode))
        panel->dirs_marked++;
    else
        panel->total += (uintmax_t) fe->st.st_size;
}

static void
context_new (FileOperation operation)
{
    ctx = file_op_context_new (operation);
    // the same values as file_mask_dialog() sets for the "*" source mask and a directory target
    ctx->search_handle = mc_search_new ("*", NULL);
    ctx->search_handle->is_case_sensitive = TRUE;
    ctx->search_handle->search_type = MC_SEARCH_T_GLOB;
    ctx->dest_mask = g_strdup ("\\0");
    ctx->preserve = FALSE;
    ctx->preserve_uidgid = FALSE;
    ctx->umask_kill = 0777;
}

static void
setup (void)
{
    str_init_strings (NULL);

    vfs_init ();
    vfs_init_localfs ();
    vfs_setup_work_dir ();
    mc_global.vfs.file_cloning = FALSE;

    vfs_local_ops->rename = test_rename;
    vfs_local_ops->unlink = test_unlink;
    vfs_local_ops->lstat = test_lstat;
    vfs_local_ops->write = test_write;

    rename__errno = 0;
    unlink__errno = 0;
    lstat__fail_count = 0;
    write__fail_count = 0;

    query_replace__name = NULL;
    query_replace__return_value = FILE_CONT;
    query_replace__call_count = 0;
    check_buttons__return_value = FILE_CONT;
    query_dialog__call_count = 0;

    confirm_overwrite = TRUE;
    verbose = FALSE;
    nice_rotating_dash = FALSE;  // no screen

    base_dir = g_dir_make_tmp ("mc-file-XXXXXX", NULL);
    ck_assert (base_dir != NULL);
    src_dir = g_build_filename (base_dir, "src", (char *) NULL);
    dst_dir = g_build_filename (base_dir, "dst", (char *) NULL);
    dest = g_strconcat (dst_dir, PATH_SEP_STR, (char *) NULL);
    ck_assert_int_eq (g_mkdir (src_dir, 0700), 0);
    ck_assert_int_eq (g_mkdir (dst_dir, 0700), 0);

    panel = g_new0 (WPanel, 1);
    panel->cwd_vpath = vfs_path_from_str (src_dir);
    panel->dir.size = DIR_LIST_MIN_SIZE;
    panel->dir.list = g_new0 (file_entry_t, panel->dir.size);

    ctx = NULL;
}

static int
remove_cb (const char *path, const struct stat *sb, int typeflag, struct FTW *ftwbuf)
{
    (void) sb;
    (void) typeflag;
    (void) ftwbuf;

    return remove (path);
}

static void
teardown (void)
{
    if (ctx != NULL)
    {
        g_free (ctx->dest_mask);
        file_op_context_destroy (ctx);
    }

    for (int i = 0; i < panel->dir.len; i++)
        g_string_free (panel->dir.list[i].fname, TRUE);
    g_free (panel->dir.list);
    vfs_path_free (panel->cwd_vpath, TRUE);
    g_free (panel);

    ck_assert_int_eq (nftw (base_dir, remove_cb, 8, FTW_DEPTH | FTW_PHYS), 0);

    g_free (dest);
    g_free (dst_dir);
    g_free (src_dir);
    g_free (base_dir);

    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */
/* process_marked_files(): the mark must stay on each file that was not processed                */
/* --------------------------------------------------------------------------------------------- */

static const struct test_skip_overwrite_ds
{
    FileOperation operation;
    int rename_errno;
} test_skip_overwrite_ds[] = {
    { OP_COPY, 0 },
    { OP_MOVE, 0 },      // rename()
    { OP_MOVE, EXDEV },  // copy + delete
};

/* Ticket #4782: answer "No" to the overwrite query for one of the marked files */
START_PARAMETRIZED_TEST (test_skip_overwrite, test_skip_overwrite_ds)
{
    // given
    const gboolean is_move = data->operation == OP_MOVE;

    make_file (src_dir, "a.txt", "a-src");
    make_file (src_dir, "b.txt", "b-src");
    make_file (src_dir, "c.txt", "c-src");
    make_file (dst_dir, "b.txt", "b-dst");
    panel_add_marked ("a.txt");
    panel_add_marked ("b.txt");
    panel_add_marked ("c.txt");
    context_new (data->operation);
    rename__errno = data->rename_errno;
    query_replace__name = "b.txt";
    query_replace__return_value = FILE_SKIP;

    // when
    const FileProgressStatus status = process_marked_files (panel, ctx, dest);

    // then
    ck_assert_int_eq (status, FILE_CONT);
    ck_assert_int_eq (query_replace__call_count, 1);
    assert_file (src_dir, "a.txt", is_move ? NULL : "a-src");
    assert_file (src_dir, "b.txt", "b-src");
    assert_file (src_dir, "c.txt", is_move ? NULL : "c-src");
    assert_file (dst_dir, "a.txt", "a-src");
    assert_file (dst_dir, "b.txt", "b-dst");
    assert_file (dst_dir, "c.txt", "c-src");
    ck_assert_int_eq (panel->dir.list[0].f.marked, 0);
    ck_assert_int_eq (panel->dir.list[1].f.marked, 1);
    ck_assert_int_eq (panel->dir.list[2].f.marked, 0);
    ck_assert_int_eq (panel->marked, 1);
    ck_assert_int_eq ((int) panel->total, 5);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

/* Answer "Abort" to the overwrite query: the operation stops, all the marks stay */
START_PARAMETRIZED_TEST (test_abort_overwrite, test_skip_overwrite_ds)
{
    // given
    make_file (src_dir, "a.txt", "a-src");
    make_file (src_dir, "b.txt", "b-src");
    make_file (dst_dir, "a.txt", "a-dst");
    panel_add_marked ("a.txt");
    panel_add_marked ("b.txt");
    context_new (data->operation);
    rename__errno = data->rename_errno;
    query_replace__return_value = FILE_ABORT;

    // when
    const FileProgressStatus status = process_marked_files (panel, ctx, dest);

    // then
    ck_assert_int_eq (status, FILE_ABORT);
    ck_assert_int_eq (query_replace__call_count, 1);
    assert_file (src_dir, "a.txt", "a-src");
    assert_file (src_dir, "b.txt", "b-src");
    assert_file (dst_dir, "a.txt", "a-dst");
    assert_file (dst_dir, "b.txt", NULL);
    ck_assert_int_eq (panel->marked, 2);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

/* The source file cannot be removed after the copy, answer "Ignore": the mark stays */
START_TEST (test_move_cannot_remove_source)
{
    // given
    make_file (src_dir, "a.txt", "a-src");
    make_file (src_dir, "b.txt", "b-src");
    panel_add_marked ("a.txt");
    panel_add_marked ("b.txt");
    context_new (OP_MOVE);
    rename__errno = EXDEV;
    unlink__errno = EACCES;
    query_dialog__return_values[0] = ERROR_IGNORE;
    query_dialog__return_values[1] = ERROR_IGNORE;

    // when
    const FileProgressStatus status = process_marked_files (panel, ctx, dest);

    // then
    ck_assert_int_eq (status, FILE_IGNORE);
    ck_assert_int_eq (query_dialog__call_count, 2);
    assert_file (src_dir, "a.txt", "a-src");
    assert_file (src_dir, "b.txt", "b-src");
    assert_file (dst_dir, "a.txt", "a-src");
    assert_file (dst_dir, "b.txt", "b-src");
    ck_assert_int_eq (panel->marked, 2);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

static const FileOperation test_write_error_ds[] = {
    OP_COPY,
    OP_MOVE,
};

/* A write to the target file fails, answer "Ignore": the source file and its mark must stay */
START_TEST (test_write_error)
{
    // given
    make_file (src_dir, "a.txt", "a-src");
    panel_add_marked ("a.txt");
    context_new (test_write_error_ds[_i]);
    rename__errno = EXDEV;
    write__fail_count = 1;
    query_dialog__return_values[0] = ERROR_IGNORE;
    query_dialog__return_values[1] = INCOMPLETE_DELETE;

    // when
    const FileProgressStatus status = process_marked_files (panel, ctx, dest);

    // then
    ck_assert_int_eq (status, FILE_IGNORE);
    ck_assert_int_eq (query_dialog__call_count, 2);
    assert_file (src_dir, "a.txt", "a-src");
    assert_file (dst_dir, "a.txt", NULL);
    ck_assert_int_eq (panel->marked, 1);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */
/* move_file_file()                                                                              */
/* --------------------------------------------------------------------------------------------- */

static const struct test_move_file_status_ds
{
    const char *name;
    // given
    gboolean dst_is_dir;  // create the target as a directory
    gboolean dst_exists;  // create the target as a file
    int rename_errno;
    int lstat_fail_count;
    int query_dialog_answer;
    FileProgressStatus query_replace_answer;
    FileProgressStatus buttons;
    // then
    FileProgressStatus expected_status;
    gboolean expected_moved;
} test_move_file_status_ds[] = {
    { "rename", FALSE, FALSE, 0, 0, 0, FILE_CONT, FILE_CONT, FILE_CONT, TRUE },
    { "copy + delete", FALSE, FALSE, EXDEV, 0, 0, FILE_CONT, FILE_CONT, FILE_CONT, TRUE },
    { "overwrite: yes", FALSE, TRUE, 0, 0, 0, FILE_CONT, FILE_CONT, FILE_CONT, TRUE },
    { "overwrite: no", FALSE, TRUE, 0, 0, 0, FILE_SKIP, FILE_CONT, FILE_SKIP, FALSE },
    { "overwrite: no, then Abort button", FALSE, TRUE, 0, 0, 0, FILE_SKIP, FILE_ABORT, FILE_ABORT,
      FALSE },
    { "overwrite: abort", FALSE, TRUE, 0, 0, 0, FILE_ABORT, FILE_CONT, FILE_ABORT, FALSE },
    { "target is a directory", TRUE, FALSE, 0, 0, 0, FILE_CONT, FILE_CONT, FILE_SKIP, FALSE },
    { "cannot stat source: ignore", FALSE, FALSE, 0, 1, ERROR_IGNORE, FILE_CONT, FILE_CONT,
      FILE_IGNORE, FALSE },
    { "cannot stat source: abort", FALSE, FALSE, 0, 1, ERROR_ABORT, FILE_CONT, FILE_CONT,
      FILE_ABORT, FALSE },
    { "cannot stat source: retry, then rename", FALSE, FALSE, 0, 1, ERROR_RETRY, FILE_CONT,
      FILE_CONT, FILE_CONT, TRUE },
    { "cannot stat source: retry, then copy + delete", FALSE, FALSE, EXDEV, 1, ERROR_RETRY,
      FILE_CONT, FILE_CONT, FILE_CONT, TRUE },
};

START_PARAMETRIZED_TEST (test_move_file_status, test_move_file_status_ds)
{
    // given
    char *s, *d;

    make_file (src_dir, "a.txt", "a-src");
    s = src_path ("a.txt");
    d = dst_path ("a.txt");
    if (data->dst_is_dir)
        ck_assert_int_eq (g_mkdir (d, 0700), 0);
    else if (data->dst_exists)
        make_file (dst_dir, "a.txt", "a-dst");
    context_new (OP_MOVE);
    rename__errno = data->rename_errno;
    lstat__fail_count = data->lstat_fail_count;
    query_dialog__return_values[0] = data->query_dialog_answer;
    query_replace__return_value = data->query_replace_answer;
    check_buttons__return_value = data->buttons;

    // when
    const FileProgressStatus status = move_file_file (NULL, ctx, s, d);

    // then
    ck_assert_msg (status == data->expected_status, "%s: status is %d, must be %d", data->name,
                   (int) status, (int) data->expected_status);
    // the progress must not get more bytes than the size of the file
    ck_assert_msg (ctx->total_progress_bytes <= 5, "%s: progress is %ju bytes", data->name,
                   ctx->total_progress_bytes);
    if (data->expected_moved)
    {
        assert_file (src_dir, "a.txt", NULL);
        assert_file (dst_dir, "a.txt", "a-src");
    }
    else
    {
        assert_file (src_dir, "a.txt", "a-src");
        if (data->dst_exists)
            assert_file (dst_dir, "a.txt", "a-dst");
        else if (!data->dst_is_dir)
            assert_file (dst_dir, "a.txt", NULL);
    }

    g_free (d);
    g_free (s);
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
    mctest_add_parameterized_test (tc_core, test_skip_overwrite, test_skip_overwrite_ds);
    mctest_add_parameterized_test (tc_core, test_abort_overwrite, test_skip_overwrite_ds);
    tcase_add_test (tc_core, test_move_cannot_remove_source);
    mctest_add_parameterized_test (tc_core, test_write_error, test_write_error_ds);
    mctest_add_parameterized_test (tc_core, test_move_file_status, test_move_file_status_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
