/*
   Widgets for the Midnight Commander

   Copyright (C) 1994-2026
   Free Software Foundation, Inc.

   Authors:
   Radek Doulik, 1994, 1995
   Miguel de Icaza, 1994, 1995
   Jakub Jelinek, 1995
   Andrej Borsenkow, 1996
   Norbert Warmuth, 1997
   Andrew Borodin <aborodin@vmail.ru>, 2009-2022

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

/** \file gauge.c
 *  \brief Source: WGauge widget (progress indicator)
 */

#include <config.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lib/global.h"

#include "lib/tty/tty.h"
#include "lib/tty/color.h"
#include "lib/skin.h"
#include "lib/widget.h"

/*** global variables ****************************************************************************/

/*** file scope macro definitions ****************************************************************/

/*** file scope type declarations ****************************************************************/

/*** forward declarations (file scope functions) *************************************************/

/*** file scope variables ************************************************************************/

/* --------------------------------------------------------------------------------------------- */
/*** file scope functions ************************************************************************/
/* --------------------------------------------------------------------------------------------- */
/**
 * Show the progress in the terminal's tab, title bar or taskbar, using the ConEmu
 * "OSC 9 ; 4" sequence supported by Windows Terminal, GNOME Terminal (VTE), iTerm2 and others.
 *
 * @param g          gauge
 * @param percentage progress to report, -1 to remove the progress indicator
 */

static void
gauge_report_to_terminal (WGauge *g, int percentage)
{
    if (!g->terminal_progress || g->terminal_percentage == percentage)
        return;

    g->terminal_percentage = percentage;

    if (percentage < 0)
        fprintf (stdout, ESC_STR "]9;4;0" ESC_STR "\\");
    else
        fprintf (stdout, ESC_STR "]9;4;1;%d" ESC_STR "\\", percentage);
    (void) fflush (stdout);
}

/* --------------------------------------------------------------------------------------------- */

static cb_ret_t
gauge_callback (Widget *w, Widget *sender, widget_msg_t msg, int parm, void *data)
{
    WGauge *g = GAUGE (w);
    const int *colors;

    switch (msg)
    {
    case MSG_DRAW:
        colors = widget_get_colors (w);
        widget_gotoyx (w, 0, 0);
        if (!g->shown)
        {
            tty_setcolor (colors[DLG_COLOR_NORMAL]);
            tty_printf ("%*s", w->rect.cols, "");
            gauge_report_to_terminal (g, -1);
        }
        else
        {
            int gauge_len;
            int percentage, columns;
            int eighths = 0;
            int total = g->max;
            int done = g->current;

            if (total <= 0 || done < 0)
            {
                done = 0;
                total = 100;
            }
            if (done > total)
                done = total;
            while (total > 65535)
            {
                total /= 256;
                done /= 256;
            }

            gauge_len = w->rect.cols - 7;  // 7 positions for percentage

            percentage = (200 * done / total + 1) / 2;
            if (mc_global.utf8_display)
            {
                // the last cell of the bar is a block character: 1/8 .. 7/8 of it
                const int e = (16 * gauge_len * done / total + 1) / 2;

                columns = e / 8;
                eighths = e % 8;
            }
            else
                columns = (2 * gauge_len * done / total + 1) / 2;
            tty_print_char ('[');
            if (g->from_left_to_right)
            {
                tty_setcolor (CORE_GAUGE_COLOR);
                tty_printf ("%*s", columns, "");
                if (eighths != 0)
                {
                    // the left part of the cell (U+258F: 1/8 .. U+2589: 7/8) in the bar color
                    tty_setcolor (
                        tty_color_pair_of_backgrounds (CORE_GAUGE_COLOR, colors[DLG_COLOR_NORMAL]));
                    tty_print_anychar (0x2590 - eighths);
                }
                tty_setcolor (colors[DLG_COLOR_NORMAL]);
                tty_printf ("%*s] %3d%%", gauge_len - columns - (eighths != 0 ? 1 : 0), "",
                            percentage);
            }
            else
            {
                tty_setcolor (colors[DLG_COLOR_NORMAL]);
                tty_printf ("%*s", gauge_len - columns - (eighths != 0 ? 1 : 0), "");
                if (eighths != 0)
                {
                    // the right part of the cell in the bar color: the left part is the background
                    tty_setcolor (
                        tty_color_pair_of_backgrounds (colors[DLG_COLOR_NORMAL], CORE_GAUGE_COLOR));
                    tty_print_anychar (0x2590 - (8 - eighths));
                }
                tty_setcolor (CORE_GAUGE_COLOR);
                tty_printf ("%*s", columns, "");
                tty_setcolor (colors[DLG_COLOR_NORMAL]);
                tty_printf ("] %3d%%", percentage);
            }

            gauge_report_to_terminal (g, percentage);
        }
        return MSG_HANDLED;

    case MSG_DESTROY:
        gauge_report_to_terminal (g, -1);
        return widget_default_callback (w, sender, msg, parm, data);

    default:
        return widget_default_callback (w, sender, msg, parm, data);
    }
}

/* --------------------------------------------------------------------------------------------- */
/*** public functions ****************************************************************************/
/* --------------------------------------------------------------------------------------------- */

WGauge *
gauge_new (int y, int x, int cols, gboolean shown, int max, int current,
           gboolean from_left_to_right, gboolean terminal_progress)
{
    WRect r = { y, x, 1, cols };
    WGauge *g;
    Widget *w;

    g = g_new (WGauge, 1);
    w = WIDGET (g);
    widget_init (w, &r, gauge_callback, NULL);

    g->shown = shown;
    if (max == 0)
        max = 1;  // I do not like division by zero :)
    g->max = max;
    g->current = current;
    g->from_left_to_right = from_left_to_right;
    g->terminal_progress = terminal_progress;
    g->terminal_percentage = -1;

    return g;
}

/* --------------------------------------------------------------------------------------------- */

void
gauge_set_value (WGauge *g, int max, int current)
{
    if (g->current == current && g->max == max)
        return;  // Do not flicker

    if (max == 0)
        max = 1;  // I do not like division by zero :)
    g->current = current;
    g->max = max;
    widget_draw (WIDGET (g));
}

/* --------------------------------------------------------------------------------------------- */

void
gauge_show (WGauge *g, gboolean shown)
{
    if (g->shown != shown)
    {
        g->shown = shown;
        widget_draw (WIDGET (g));
    }
}

/* --------------------------------------------------------------------------------------------- */
