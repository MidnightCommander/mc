/*
   src/file_history - tests for file_history

   Copyright (C) 2025-2026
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

#define TEST_SUITE_NAME "/src/file_history"

#include "tests/mctest.h"

#include "src/file_history.c"

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_file_history_parse_entry)
{
    GList *file_list = NULL;

    const char *mock_entries[] = {
        "/home/codespace/tmp/foo\n", "\n", "bar quux 2;0;5\n", "ba\\nz 1;0;5\n", "",
    };
    const size_t entries_count = G_N_ELEMENTS (mock_entries);

    for (size_t i = 0; i < entries_count; i++)
        file_history_parse_entry (mock_entries[i], &file_list);

    ck_assert_uint_eq (g_list_length (file_list), 2);

    const file_history_data_t *e1 = g_list_nth_data (file_list, 0);
    const file_history_data_t *e2 = g_list_nth_data (file_list, 1);

    ck_assert_str_eq (e1->file_name, "ba\nz");
    ck_assert_str_eq (e2->file_name, "bar quux");

    g_list_free_full (file_list, file_history_free_item);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_file_history_write_entry)
{
    const file_history_data_t fhd = {
        .file_name = g_strdup ("ba\nz"),
        .file_pos = g_strdup ("1;0;5"),
    };

    GString *s = g_string_new ("");
    file_history_write_entry (&fhd, s);

    ck_assert_str_eq (s->str, "ba\\nz 1;0;5");

    g_string_free (s, TRUE);
}
END_TEST
/* --------------------------------------------------------------------------------------------- */

START_TEST (test_parse_entry_empty_name)
{
    GList *file_list = NULL;

    file_history_parse_entry (" 1;0;5\n", &file_list);
    ck_assert_ptr_null (file_list);
}
END_TEST
/* --------------------------------------------------------------------------------------------- */

/* @DataSource("parse_entry_edge_ds") */
static const struct parse_entry_edge_ds
{
    const char *entry;
    const char *expected_name;
    const char *expected_pos;
} parse_entry_edge_ds[] = {
    {
        "ba\\n 1;0;5\n",
        "ba\n",
        "1;0;5",
    },
    {
        "foo ",
        "foo",
        "",
    },
    {
        "foo 1;0;5",
        "foo",
        "1;0;5",
    },
    {
        "foo 1;0;5\r\n",
        "foo",
        "1;0;5",
    },
};

/* @Test(dataSource = "parse_entry_edge_ds") */
START_PARAMETRIZED_TEST (test_parse_entry_edge, parse_entry_edge_ds)
{
    // given
    GList *file_list = NULL;

    // when
    file_history_parse_entry (data->entry, &file_list);

    // then
    ck_assert_uint_eq (g_list_length (file_list), 1);
    const file_history_data_t *e = file_list->data;
    ck_assert_str_eq (e->file_name, data->expected_name);
    ck_assert_str_eq (e->file_pos, data->expected_pos);
    g_list_free_full (file_list, file_history_free_item);
}
END_PARAMETRIZED_TEST
/* --------------------------------------------------------------------------------------------- */

int
main (void)
{
    TCase *tc_core;

    tc_core = tcase_create ("Core");

    // Add new tests here: ***************
    tcase_add_test (tc_core, test_file_history_parse_entry);
    tcase_add_test (tc_core, test_parse_entry_empty_name);
    mctest_add_parameterized_test (tc_core, test_parse_entry_edge, parse_entry_edge_ds);
    tcase_add_test (tc_core, test_file_history_write_entry);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
