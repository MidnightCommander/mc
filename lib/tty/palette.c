/*
   Query the colors of the terminal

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

/** \file palette.c
 *  \brief Source: query the colors of the terminal
 */

#include <config.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "lib/global.h"

#include "tty.h"
#include "palette.h"

/*** global variables ****************************************************************************/

/*** file scope macro definitions ****************************************************************/

/* A late reply would be taken for key presses, so allow for slow remote connections.
   A terminal that replies at all does it in one round trip. */
#define REPLY_TIMEOUT   G_USEC_PER_SEC
#define REPLY_MAX_BYTES 16384

/*** file scope type declarations ****************************************************************/

/*** forward declarations (file scope functions) *************************************************/

/*** file scope variables ************************************************************************/

/* --------------------------------------------------------------------------------------------- */
/*** file scope functions ************************************************************************/
/* --------------------------------------------------------------------------------------------- */

/* Find the reply to the primary device attributes request: CSI ? digits and semicolons c */
static gboolean
has_device_attributes (const char *reply)
{
    while ((reply = strstr (reply, ESC_STR "[?")) != NULL)
    {
        reply += 3;
        reply += strspn (reply, "0123456789;");
        if (*reply == 'c')
            return TRUE;
    }

    return FALSE;
}

/* --------------------------------------------------------------------------------------------- */

/* Send the requests and collect everything up to the last reply */
static GString *
exchange (void)
{
    GString *reply;
    const gint64 deadline = g_get_monotonic_time () + REPLY_TIMEOUT;

    printf (ESC_STR "]10;?" ESC_STR "\\" ESC_STR "]11;?" ESC_STR "\\");
    for (int i = 0; i < TTY_PALETTE_ANSI_COLORS; i++)
        printf (ESC_STR "]4;%d;?" ESC_STR "\\", i);
    /* Terminals ignore unknown OSC requests but do reply to this one, and they reply in order.
       So there is no need to wait for the timeout if colors are not reported. */
    printf (ESC_STR "[c");
    fflush (stdout);

    reply = g_string_new (NULL);

    while (!has_device_attributes (reply->str))
    {
        const gint64 remaining = deadline - g_get_monotonic_time ();
        struct timeval timeout;
        fd_set read_set;
        char buf[BUF_1K];
        ssize_t count;

        if (remaining <= 0 || reply->len > REPLY_MAX_BYTES)
            goto fail;

        timeout.tv_sec = remaining / G_USEC_PER_SEC;
        timeout.tv_usec = remaining % G_USEC_PER_SEC;
        FD_ZERO (&read_set);
        FD_SET (STDIN_FILENO, &read_set);

        count = select (STDIN_FILENO + 1, &read_set, NULL, NULL, &timeout);
        if (count > 0)
        {
            count = read (STDIN_FILENO, buf, sizeof (buf));
            if (count == 0)
                goto fail;
        }
        if (count > 0)
            g_string_append_len (reply, buf, count);
        else if (count == -1 && errno != EINTR && errno != EAGAIN)
            goto fail;
    }

    return reply;

fail:
    g_string_free (reply, TRUE);
    return NULL;
}

/* --------------------------------------------------------------------------------------------- */

/* Parse "rgb:R/G/B" with 1 to 4 hex digits per channel. Return -1 on failure. */
static int
parse_color (const char *str)
{
    int color = 0;

    if (strncmp (str, "rgb:", 4) == 0)
        str += 4;
    else if (strncmp (str, "rgba:", 5) == 0)
        str += 5;
    else
        return -1;

    for (int i = 0; i < 3; i++)
    {
        int value = 0, max = 0;

        if (i != 0 && *str++ != '/')
            return -1;

        for (; g_ascii_isxdigit (*str); str++)
        {
            if (max == 0xFFFF)
                return -1;
            value = value * 16 + g_ascii_xdigit_value (*str);
            max = max * 16 + 15;
        }

        if (max == 0)
            return -1;
        color = (color << 8) | ((value * 255 + max / 2) / max);
    }

    return color;
}

/* --------------------------------------------------------------------------------------------- */

static gboolean
parse_reply (const char *reply, tty_palette_t *palette)
{
    palette->fg = -1;
    palette->bg = -1;
    for (int i = 0; i < TTY_PALETTE_ANSI_COLORS; i++)
        palette->ansi[i] = -1;

    while ((reply = strstr (reply, ESC_STR "]")) != NULL)
    {
        reply += 2;

        if (strncmp (reply, "10;", 3) == 0)
            palette->fg = parse_color (reply + 3);
        else if (strncmp (reply, "11;", 3) == 0)
            palette->bg = parse_color (reply + 3);
        else if (strncmp (reply, "4;", 2) == 0 && reply[2] >= '0'
                 && reply[2] < '0' + TTY_PALETTE_ANSI_COLORS && reply[3] == ';')
            palette->ansi[reply[2] - '0'] = parse_color (reply + 4);
    }

    return palette->fg != -1 && palette->bg != -1;
}

/* --------------------------------------------------------------------------------------------- */
/*** public functions ****************************************************************************/
/* --------------------------------------------------------------------------------------------- */

/**
 * Ask the terminal for its default text and background colors and the 8 basic ANSI colors.
 *
 * Must be called after tty_init(), because replies are read from stdin in raw mode, and while
 * no other input is expected: keys pressed before the reply arrives are lost.
 *
 * Some terminals (e.g. Konsole 26.12) report ANSI colors other than those they draw with. Only
 * the default colors can be relied on.
 *
 * @param palette where to store the colors
 *
 * @return TRUE if at least both default colors are known, FALSE otherwise
 */
gboolean
tty_query_palette (tty_palette_t *palette)
{
    // don't wait again for a terminal that doesn't reply
    static gboolean is_silent = FALSE;

    GString *reply;
    gboolean ret;

    if (is_silent || !mc_global.tty.xterm_flag || !isatty (STDIN_FILENO) || !isatty (STDOUT_FILENO))
        return FALSE;

    reply = exchange ();
    if (reply == NULL)
    {
        is_silent = TRUE;
        return FALSE;
    }

    ret = parse_reply (reply->str, palette);
    g_string_free (reply, TRUE);

    return ret;
}

/* --------------------------------------------------------------------------------------------- */
