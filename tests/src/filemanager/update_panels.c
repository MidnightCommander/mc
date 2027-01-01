/*
   src/filemanager - tests for update_panels() function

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

/* The real functions read the static panels[] of layout.c, and layout.o is linked in
   anyway for its other symbols. Redirect the calls in panel.c to the mocks instead. */
#define get_panel_type   get_panel_type__mock
#define get_panel_widget get_panel_widget__mock
#include "src/filemanager/panel.c"

/* --------------------------------------------------------------------------------------------- */

static WPanel file_list;
static int hook__calls;

/* @Mock */
panel_view_mode_t
get_panel_type (int idx)
{
    (void) idx;

    return view_quick;  // update_panels() has no file list to read again
}

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
Widget *
get_panel_widget (int idx)
{
    (void) idx;

    return WIDGET (&file_list);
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
    hook__calls = 0;
    memset (&file_list, 0, sizeof (file_list));
    file_list.is_panelized = TRUE;  // update_panels() does not change the directory
    add_hook (&select_file_hook, count_hook, NULL);
}

/* --------------------------------------------------------------------------------------------- */

static void
teardown (void)
{
    delete_hook (&select_file_hook, count_hook);
}

/* --------------------------------------------------------------------------------------------- */

/* Regression test for #4939: Quick view must be reloaded when the panels are updated. */
START_TEST (test_select_file_hook_runs_if_file_list_has_focus)
{
    WIDGET (&file_list)->state = WST_FOCUSED;

    update_panels (UP_OPTIMIZE, UP_KEEPSEL);

    ck_assert_int_eq (hook__calls, 1);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* Quick view has the focus: keep its position and its unsaved changes. */
START_TEST (test_select_file_hook_does_not_run_if_file_list_has_no_focus)
{
    update_panels (UP_OPTIMIZE, UP_KEEPSEL);

    ck_assert_int_eq (hook__calls, 0);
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
    tcase_add_test (tc_core, test_select_file_hook_runs_if_file_list_has_focus);
    tcase_add_test (tc_core, test_select_file_hook_does_not_run_if_file_list_has_no_focus);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
