/*
   Skins engine.
   Adapt a skin to the colors of the terminal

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

#include <config.h>

#include "internal.h"

#include "lib/tty/color.h"
#include "lib/tty/palette.h"

/*** global variables ****************************************************************************/

/*** file scope macro definitions ****************************************************************/

/* Conversion of an sRGB channel (0..1) to linear light, as defined by IEC 61966-2-1:
   c / 12.92 for dark colors (up to 0.04045), ((c + 0.055) / 1.055) ^ 2.4 for the other ones */
#define SRGB_LINEAR_LIMIT 0.04045
#define SRGB_LINEAR_SLOPE 12.92
#define SRGB_OFFSET       0.055

/* Relative luminance is the sum of the linear channels weighted by how bright they look
   to the human eye. These are the coefficients of the sRGB primaries (ITU-R BT.709). */
#define LUMINANCE_RED   0.2126
#define LUMINANCE_GREEN 0.7152
#define LUMINANCE_BLUE  0.0722

/* WCAG 2 defines the contrast ratio as (L1 + 0.05) / (L2 + 0.05), where L1 is the luminance of
   the lighter color and L2 is that of the darker one. The constant stands for the ambient light
   reflected by the screen. See https://www.w3.org/TR/WCAG22/#dfn-contrast-ratio */
#define CONTRAST_FLARE 0.05

/* Contrast ratio required by WCAG 2 (level AA) for normal text */
#define MIN_CONTRAST 4.5
/* Accent colors are also used as background, they must be distinct from that of the terminal */
#define MIN_ACCENT_CONTRAST 3.0

/* Number of steps in which a color is shifted towards a readable one */
#define MIX_STEPS 20

/* Layout of the 256-color palette: 16 ANSI colors, a 6x6x6 color cube, 24 shades of gray */
#define COLOR_CUBE_START   16
#define COLOR_CUBE_SIZE    6
#define COLOR_GRAY_START   232
#define COLOR_PALETTE_SIZE 256

#define COLOR_RGB_BLACK    0x000000
#define COLOR_RGB_WHITE    0xFFFFFF

#define RED(c)             (((c) >> 16) & 0xFF)
#define GREEN(c)           (((c) >> 8) & 0xFF)
#define BLUE(c)            ((c) & 0xFF)

/*** file scope type declarations ****************************************************************/

/*** forward declarations (file scope functions) *************************************************/

/*** file scope variables ************************************************************************/

/* Colors of the terminal the current skin is adapted to */
static tty_palette_t palette;
static gboolean use_truecolors;

/* Used instead of colors that the terminal does not report */
static const int standard_ansi[TTY_PALETTE_ANSI_COLORS] = {
    0x000000, 0xCD3131, 0x0DBC79, 0xE5E510, 0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5,
};

/* --------------------------------------------------------------------------------------------- */
/*** file scope functions ************************************************************************/
/* --------------------------------------------------------------------------------------------- */

/* Convert an sRGB channel (0..255) to linear light (0..1) */
static double
linear (int channel)
{
    double c = channel / 255.0;
    double root = 1.0;

    if (c <= SRGB_LINEAR_LIMIT)
        return c / SRGB_LINEAR_SLOPE;

    /* c^2.4 is c^2 multiplied by the fifth root of c^2. Find the root by Newton's method
       in order not to depend on libm just for this. 12 iterations are enough for any channel. */
    c = (c + SRGB_OFFSET) / (1.0 + SRGB_OFFSET);
    c *= c;
    for (int i = 0; i < 12; i++)
        root -= (root - c / (root * root * root * root)) / 5.0;

    return c * root;
}

/* --------------------------------------------------------------------------------------------- */

/* Relative luminance: 0 for black, 1 for white */
static double
luminance (int color)
{
    return LUMINANCE_RED * linear (RED (color)) + LUMINANCE_GREEN * linear (GREEN (color))
        + LUMINANCE_BLUE * linear (BLUE (color));
}

/* --------------------------------------------------------------------------------------------- */

/* Contrast ratio: from 1 for equal colors to 21 for black and white */
static double
contrast (int color1, int color2)
{
    const double l1 = luminance (color1);
    const double l2 = luminance (color2);

    return (MAX (l1, l2) + CONTRAST_FLARE) / (MIN (l1, l2) + CONTRAST_FLARE);
}

/* --------------------------------------------------------------------------------------------- */

static int
mix_channel (int from, int to, int percent)
{
    return (from * (100 - percent) + to * percent + 50) / 100;
}

/* --------------------------------------------------------------------------------------------- */

/* Blend two colors: 0 percent is the first one, 100 percent is the second one */
static int
mix (int from, int to, int percent)
{
    return (mix_channel (RED (from), RED (to), percent) << 16)
        | (mix_channel (GREEN (from), GREEN (to), percent) << 8)
        | mix_channel (BLUE (from), BLUE (to), percent);
}

/* --------------------------------------------------------------------------------------------- */

/* RGB value of a color from the 256-color palette, except the first 16 ones: those are
   terminal-dependent */
static int
rgb_from_index (int idx)
{
    // the same values as in xterm
    static const int levels[COLOR_CUBE_SIZE] = { 0, 95, 135, 175, 215, 255 };

    if (idx >= COLOR_GRAY_START)
    {
        const int gray = 8 + (idx - COLOR_GRAY_START) * 10;

        return (gray << 16) | (gray << 8) | gray;
    }

    idx -= COLOR_CUBE_START;
    return (levels[idx / (COLOR_CUBE_SIZE * COLOR_CUBE_SIZE)] << 16)
        | (levels[idx / COLOR_CUBE_SIZE % COLOR_CUBE_SIZE] << 8) | levels[idx % COLOR_CUBE_SIZE];
}

/* --------------------------------------------------------------------------------------------- */

static int
nearest_index (int color)
{
    int best = COLOR_CUBE_START, best_distance = G_MAXINT;

    for (int i = COLOR_CUBE_START; i < COLOR_PALETTE_SIZE; i++)
    {
        const int candidate = rgb_from_index (i);
        const int r = RED (candidate) - RED (color);
        const int g = GREEN (candidate) - GREEN (color);
        const int b = BLUE (candidate) - BLUE (color);
        const int distance = r * r + g * g + b * b;

        if (distance < best_distance)
        {
            best = i;
            best_distance = distance;
        }
    }

    return best;
}

/* --------------------------------------------------------------------------------------------- */

/* The color that the terminal is able to show instead of the requested one */
static int
displayed (int color)
{
    return use_truecolors ? color : rgb_from_index (nearest_index (color));
}

/* --------------------------------------------------------------------------------------------- */

static gchar *
color_name (int color)
{
    return use_truecolors ? g_strdup_printf ("#%06x", (unsigned int) color)
                          : g_strdup_printf ("color%d", nearest_index (color));
}

/* --------------------------------------------------------------------------------------------- */

/* RGB value of a color name, or -1 for ANSI colors, which can look like anything */
static int
rgb_from_name (const char *name, int terminal_default)
{
    const int idx = tty_color_get_index_by_name (name);

    if (idx == -1)
        return terminal_default;
    if ((idx & FLAG_TRUECOLOR) != 0)
        return idx & ~FLAG_TRUECOLOR;
    return idx >= COLOR_CUBE_START ? rgb_from_index (idx) : -1;
}

/* --------------------------------------------------------------------------------------------- */

/* Shift the color towards a readable one until it has the required contrast to the background */
static int
readable (int color, int bg, double min_contrast)
{
    int target;

    if (contrast (displayed (palette.fg), bg) >= min_contrast)
        target = palette.fg;
    else if (contrast (displayed (palette.bg), bg) >= min_contrast)
        target = palette.bg;
    else  // one of these always has a contrast above 4.5
        target = contrast (COLOR_RGB_BLACK, bg) > contrast (COLOR_RGB_WHITE, bg) ? COLOR_RGB_BLACK
                                                                                 : COLOR_RGB_WHITE;

    for (int i = 0; i < MIX_STEPS; i++)
    {
        const int candidate = displayed (mix (color, target, i * 100 / MIX_STEPS));

        if (contrast (candidate, bg) >= min_contrast)
            return candidate;
    }

    return displayed (target);
}

/* --------------------------------------------------------------------------------------------- */

static int
accent (int idx)
{
    const int color = palette.ansi[idx] != -1 ? palette.ansi[idx] : standard_ansi[idx];

    return readable (color, palette.bg, MIN_ACCENT_CONTRAST);
}

/* --------------------------------------------------------------------------------------------- */

static void
set_alias (mc_skin_t *mc_skin, const char *alias, int color)
{
    gchar *name;

    name = color_name (color);
    mc_config_set_string (mc_skin->config, "aliases", alias, name);
    g_free (name);
}

/* --------------------------------------------------------------------------------------------- */
/*** public functions ****************************************************************************/
/* --------------------------------------------------------------------------------------------- */

/**
 * Define color aliases of an adaptive skin according to the colors of the terminal.
 *
 * @return FALSE if the colors are unknown or cannot be displayed
 */
gboolean
mc_skin_adaptive_init (mc_skin_t *mc_skin)
{
    int red, yellow;

    use_truecolors = tty_use_truecolors (NULL);
    if (!use_truecolors && !tty_use_256colors (NULL))
        return FALSE;

    if (!tty_query_palette (&palette))
        return FALSE;

    red = accent (COLOR_RED);
    yellow = accent (COLOR_YELLOW);

    /* The percentages are chosen by eye: backgrounds must be distinct from each other,
       the text on them is corrected later if necessary. */
    set_alias (mc_skin, "text", palette.fg);
    set_alias (mc_skin, "base", palette.bg);
    set_alias (mc_skin, "surface", mix (palette.bg, palette.fg, 14));
    set_alias (mc_skin, "field", mix (palette.bg, palette.fg, 26));
    set_alias (mc_skin, "muted", mix (palette.fg, palette.bg, 35));
    set_alias (mc_skin, "shade", mix (palette.bg, COLOR_RGB_BLACK, 35));
    set_alias (mc_skin, "accent", accent (COLOR_BLUE));
    set_alias (mc_skin, "red", red);
    set_alias (mc_skin, "green", accent (COLOR_GREEN));
    set_alias (mc_skin, "yellow", yellow);
    set_alias (mc_skin, "orange", mix (red, yellow, 50));
    set_alias (mc_skin, "magenta", accent (COLOR_MAGENTA));
    set_alias (mc_skin, "cyan", accent (COLOR_CYAN));

    return TRUE;
}

/* --------------------------------------------------------------------------------------------- */

/**
 * Replace the text color of a pair of an adaptive skin if it is hard to read on its background.
 */
void
mc_skin_adaptive_correct_color (tty_color_pair_t *color)
{
    int fg, bg, corrected;

    // the default colors of the terminal are the choice of the user
    if (tty_color_get_index_by_name (color->fg) == -1
        && tty_color_get_index_by_name (color->bg) == -1)
        return;

    fg = rgb_from_name (color->fg, palette.fg);
    bg = rgb_from_name (color->bg, palette.bg);
    if (fg == -1 || bg == -1)
        return;

    corrected = readable (fg, bg, MIN_CONTRAST);
    if (corrected != fg)
    {
        g_free (color->fg);
        color->fg = color_name (corrected);
    }
}

/* --------------------------------------------------------------------------------------------- */
