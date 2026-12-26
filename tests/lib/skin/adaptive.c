/*
   lib/skin - tests for adaptive skins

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

#define TEST_SUITE_NAME "/lib/skin"

#include "tests/mctest.h"

#include <math.h>
#include <string.h>

#include "lib/skin.h"
#include "lib/strutil.h"  // str_init_strings
#include "lib/tty/color.h"
#include "lib/tty/palette.h"

#include "src/vfs/local/local.h"  // vfs_init_localfs

/* --------------------------------------------------------------------------------------------- */

extern GHashTable *mc_tty_color__hashtable;
extern gboolean use_colors;

#define AUTO_SKIN SKINS_DIR "/auto.ini"
#define DARK_SKIN SKINS_DIR "/dark.ini"

/* @CapturedValue */
static const tty_palette_t *tty_query_palette__result;
static gboolean tty_use_truecolors__result;
static gboolean tty_use_256colors__result;

#define KONSOLE_ANSI                                                                               \
    { 0x000000, 0xB21818, 0x18B218, 0xB26818, 0x1818B2, 0xB218B2, 0x18B2B2, 0xB2B2B2 }
#define SOLARIZED_ANSI                                                                             \
    { 0x073642, 0xDC322F, 0x859900, 0xB58900, 0x268BD2, 0xD33682, 0x2AA198, 0xEEE8D5 }
#define NO_ANSI     { -1, -1, -1, -1, -1, -1, -1, -1 }
#define ALL_ANSI(c) { c, c, c, c, c, c, c, c }

/* @DataSource("palettes_ds") */
static const struct palettes_ds
{
    const char *description;
    tty_palette_t palette;
} palettes_ds[] = {
    {
        "Catppuccin Mocha",
        { 0xCDD6F4,
          0x1E1E2E,
          { 0x45475A, 0xF38BA8, 0xA6E3A1, 0xF9E2AF, 0x89B4FA, 0xF5C2E7, 0x94E2D5, 0xA6ADC8 } },
    },
    {
        "Catppuccin Latte",
        { 0x4C4F69,
          0xEFF1F5,
          { 0x5C5F77, 0xD20F39, 0x40A02B, 0xDF8E1D, 0x1E66F5, 0xEA76CB, 0x179299, 0xACB0BE } },
    },
    // Konsole reports these ANSI colors whatever the color scheme is
    { "Catppuccin Mocha in Konsole", { 0xCDD6F4, 0x1E1E2E, KONSOLE_ANSI } },
    { "Catppuccin Latte in Konsole", { 0x4C4F69, 0xEFF1F5, KONSOLE_ANSI } },
    { "Solarized Dark", { 0x839496, 0x002B36, SOLARIZED_ANSI } },
    { "Solarized Light", { 0x657B83, 0xFDF6E3, SOLARIZED_ANSI } },
    { "White on gray", { 0xFFFFFF, 0x777777, KONSOLE_ANSI } },
    { "Black on white, no ANSI colors", { 0x000000, 0xFFFFFF, NO_ANSI } },
    { "White on black, no ANSI colors", { 0xFFFFFF, 0x000000, NO_ANSI } },
    { "Everything is white", { 0xFFFFFF, 0xFFFFFF, ALL_ANSI (0xFFFFFF) } },
};

/* --------------------------------------------------------------------------------------------- */

/* @Mock */
gboolean
tty_query_palette (tty_palette_t *palette)
{
    if (tty_query_palette__result == NULL)
        return FALSE;

    *palette = *tty_query_palette__result;
    return TRUE;
}

/* @Mock */
gboolean
tty_use_truecolors (GError **error)
{
    (void) error;

    return tty_use_truecolors__result;
}

/* @Mock */
gboolean
tty_use_256colors (GError **error)
{
    (void) error;

    return tty_use_256colors__result;
}

/* --------------------------------------------------------------------------------------------- */

/* @Before */
static void
setup (void)
{
    mc_global.share_data_dir = (char *) TEST_SHARE_DIR;
    mc_global.sysconfig_dir = (char *) TEST_SHARE_DIR;
    mc_global.tty.disable_colors = FALSE;
    use_colors = TRUE;
    tty_use_truecolors__result = TRUE;
    tty_use_256colors__result = TRUE;
    tty_query_palette__result = &palettes_ds[0].palette;

    str_init_strings (NULL);
    vfs_init ();
    vfs_init_localfs ();
    tty_color_role_to_pair = g_new (int, COLOR_MAP_SIZE);
    mc_tty_color__hashtable = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
}

/* @After */
static void
teardown (void)
{
    mc_skin_deinit ();
    g_hash_table_destroy (mc_tty_color__hashtable);
    g_free (tty_color_role_to_pair);
    vfs_shut ();
    str_uninit_strings ();
}

/* --------------------------------------------------------------------------------------------- */

static void
load_auto_skin (void)
{
    GError *error = NULL;

    mctest_assert_true (mc_skin_init (AUTO_SKIN, &error));
    mctest_assert_null (error);
}

/* --------------------------------------------------------------------------------------------- */

static int
get_rgb (const char *name, int terminal_default)
{
    const int idx = tty_color_get_index_by_name (name);

    if (idx == -1)
        return terminal_default;
    if ((idx & FLAG_TRUECOLOR) != 0)
        return idx & ~FLAG_TRUECOLOR;

    // ANSI colors look different in every color scheme
    ck_assert_int_ge (idx, 16);

    if (idx >= 232)
        return (8 + (idx - 232) * 10) * 0x010101;

    const int r = (idx - 16) / 36, g = (idx - 16) / 6 % 6, b = (idx - 16) % 6;

    return ((r != 0 ? 55 + r * 40 : 0) << 16) | ((g != 0 ? 55 + g * 40 : 0) << 8)
        | (b != 0 ? 55 + b * 40 : 0);
}

/* --------------------------------------------------------------------------------------------- */

/* WCAG 2 relative luminance */
static double
luminance (int color)
{
    static const double weights[] = { 0.0722, 0.7152, 0.2126 };
    double sum = 0;

    for (int i = 0; i < 3; i++)
    {
        const double c = ((color >> (8 * i)) & 0xFF) / 255.0;

        sum += weights[i] * (c <= 0.04045 ? c / 12.92 : pow ((c + 0.055) / 1.055, 2.4));
    }

    return sum;
}

/* --------------------------------------------------------------------------------------------- */

static void
check_contrast (const tty_palette_t *palette, const char *description)
{
    GHashTableIter iter;
    gpointer key, value;
    int checked = 0;

    g_hash_table_iter_init (&iter, mc_skin__default.colors);
    while (g_hash_table_iter_next (&iter, &key, &value))
    {
        const tty_color_pair_t *color = (const tty_color_pair_t *) value;

        // this pair is the choice of the user
        if (strcmp (color->fg, "default") == 0 && strcmp (color->bg, "default") == 0)
            continue;

        const double l1 = luminance (get_rgb (color->fg, palette->fg));
        const double l2 = luminance (get_rgb (color->bg, palette->bg));
        const double contrast = (MAX (l1, l2) + 0.05) / (MIN (l1, l2) + 0.05);

        ck_assert_msg (contrast >= 4.499, "%s: contrast of %s (%s on %s) is %.2f", description,
                       (const char *) key, color->fg, color->bg, contrast);
        checked++;
    }

    ck_assert_int_gt (checked, 60);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test(dataSource = "palettes_ds") */
START_PARAMETRIZED_TEST (test_every_pair_is_readable, palettes_ds)
{
    // given
    tty_query_palette__result = &data->palette;

    // when
    load_auto_skin ();

    // then
    check_contrast (&data->palette, data->description);

    // 256 colors
    mc_skin_deinit ();
    tty_use_truecolors__result = FALSE;
    load_auto_skin ();
    check_contrast (&data->palette, data->description);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

static const tty_color_pair_t *
get_pair (const char *name)
{
    return (const tty_color_pair_t *) g_hash_table_lookup (mc_skin__default.colors, name);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_colors_of_the_terminal_are_used)
{
    // when
    load_auto_skin ();

    // then
    mctest_assert_str_eq (get_pair ("core._default_")->bg, "default");
    mctest_assert_str_eq (get_pair ("core.selected")->fg, "#1e1e2e");
    mctest_assert_str_eq (get_pair ("core.selected")->bg, "#89b4fa");
    mctest_assert_str_eq (get_pair ("filehighlight.executable")->fg, "#a6e3a1");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_default_skin_is_used_if_colors_are_unknown)
{
    // given
    tty_query_palette__result = NULL;

    // when
    load_auto_skin ();

    // then
    mctest_assert_false (mc_skin__default.is_adaptive);
    // the choice of the user is kept
    mctest_assert_str_eq (mc_skin__default.name, AUTO_SKIN);
    mctest_assert_str_eq (get_pair ("core._default_")->fg, "default");
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_default_skin_is_used_with_less_than_256_colors)
{
    // given
    tty_use_truecolors__result = FALSE;
    tty_use_256colors__result = FALSE;

    // when
    load_auto_skin ();

    // then
    mctest_assert_false (mc_skin__default.is_adaptive);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* @Test */
START_TEST (test_other_skins_are_not_adapted)
{
    GError *error = NULL;

    // when
    const gboolean actual_result = mc_skin_init (DARK_SKIN, &error);

    // then
    ck_assert_msg (actual_result, "%s", error != NULL ? error->message : "");
    mctest_assert_null (error);
    mctest_assert_false (mc_skin__default.is_adaptive);
    mctest_assert_false (mc_config_has_param (mc_skin__default.config, "aliases", "accent"));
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
    mctest_add_parameterized_test (tc_core, test_every_pair_is_readable, palettes_ds);
    tcase_add_test (tc_core, test_colors_of_the_terminal_are_used);
    tcase_add_test (tc_core, test_default_skin_is_used_if_colors_are_unknown);
    tcase_add_test (tc_core, test_default_skin_is_used_with_less_than_256_colors);
    tcase_add_test (tc_core, test_other_skins_are_not_adapted);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
