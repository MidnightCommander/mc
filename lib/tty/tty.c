/*
   Interface to the terminal controlling library.

   Copyright (C) 2005-2026
   Free Software Foundation, Inc.

   Written by:
   Roland Illig <roland.illig@gmx.de>, 2005.
   Andrew Borodin <aborodin@vmail.ru>, 2009.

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

/** \file tty.c
 *  \brief Source: %interface to the terminal controlling library
 */

#include <config.h>

#include <errno.h>
#include <fcntl.h>  // open()
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>  // memset()

#ifdef HAVE_SYS_SELECT_H
#include <sys/select.h>
#else
#include <sys/time.h>
#include <sys/types.h>
#endif
#include <unistd.h>  // exit()

#ifdef HAVE_SYS_IOCTL_H
#include <sys/ioctl.h>
#endif

/* In some systems (like Solaris 11.4 SPARC), TIOCSWINSZ is defined in termios.h */
#include <termios.h>

#include "lib/global.h"
#include "lib/strutil.h"
#include "lib/util.h"

#include "tty.h"
#include "tty-internal.h"
#include "color-internal.h"
#include "color.h"  // tty_set_normal_attrs()
#include "mouse.h"  // use_mouse_p
#include "win.h"

/*** global variables ****************************************************************************/

mc_tty_char_t mc_tty_frm[MC_TTY_FRM_MAX];

/*** file scope macro definitions ****************************************************************/

/*** file scope type declarations ****************************************************************/

/*** forward declarations (file scope functions) *************************************************/

/*** file scope variables ************************************************************************/

static SIG_ATOMIC_VOLATILE_T got_interrupt = 0;

/* --------------------------------------------------------------------------------------------- */
/*** file scope functions ************************************************************************/
/* --------------------------------------------------------------------------------------------- */

static void
sigintr_handler (int signo)
{
    (void) &signo;
    got_interrupt = 1;
}

/* --------------------------------------------------------------------------------------------- */
/*** public functions ****************************************************************************/
/* --------------------------------------------------------------------------------------------- */

/**
 * Check terminal type. If $TERM is not set or value is empty, mc finishes with EXIT_FAILURE.
 *
 * @param force_xterm Set forced the XTerm type
 *
 * @return true if @param force_xterm is true or value of $TERM is one of following:
 *         alacritty*
 *         contour*
 *         dtterm
 *         Eterm
 *         foot*
 *         konsole*
 *         rxvt*
 *         screen*
 *         term*
 *         tmux*
 */
gboolean
tty_check_xterm_compat (const gboolean force_xterm)
{
    static const char *xterm_compatible_terminals[] = {
        "alacritty",  //
        "contour",    //
        "dtterm",     //
        "Eterm",      //
        "foot",       //
        "konsole",    //
        "rxvt",       //
        "screen",     //
        "tmux",       //
        "xterm",      //
        NULL,
    };

    const char *termvalue = getenv ("TERM");
    if (termvalue == NULL || *termvalue == '\0')
    {
        fputs (_ ("The TERM environment variable is unset!\n"), stderr);
        my_exit (EXIT_FAILURE);
        // my_exit() must terminate this function. Required for test_tty_check_term_unset().
        return FALSE;
    }

    if (force_xterm)
        return TRUE;

    for (const char **p = xterm_compatible_terminals; *p != NULL; p++)
        if (strncmp (termvalue, *p, strlen (*p)) == 0)
            return TRUE;

    return FALSE;
}

/* --------------------------------------------------------------------------------------------- */
/**
 * Make sure that the standard input is a terminal.
 *
 * MC does not read data from stdin, but it needs stdin to be the terminal: the ncurses backend
 * and the subshell read keyboard input from it, and the S-Lang backend saves the initial
 * terminal modes from it.
 * If stdin is not a terminal (e.g. redirected via "mc < /dev/null" or
 * "find ... | xargs mcedit"), attach it to the controlling terminal, like "xargs -o" does.
 * Like S-Lang, fall back to stderr if there is no controlling terminal, but only if keyboard
 * input can be read from it.
 *
 * @return TRUE if stdin is a terminal now, FALSE otherwise
 */
gboolean
tty_stdin_to_terminal (void)
{
    int fd;

    if (isatty (STDIN_FILENO))
        return TRUE;

    fd = open ("/dev/tty", O_RDWR);
    if (fd == -1 && isatty (STDERR_FILENO)
        && (fcntl (STDERR_FILENO, F_GETFL) & O_ACCMODE) != O_WRONLY)
        fd = dup (STDERR_FILENO);
    if (fd == -1)
        return FALSE;

    if (fd != STDIN_FILENO)
    {
        const int ret = dup2 (fd, STDIN_FILENO);

        close (fd);
        if (ret == -1)
            return FALSE;
    }

    return TRUE;
}

/* --------------------------------------------------------------------------------------------- */

extern void
tty_start_interrupt_key (void)
{
    struct sigaction act;

    memset (&act, 0, sizeof (act));
    act.sa_handler = sigintr_handler;
    sigemptyset (&act.sa_mask);
#ifdef SA_RESTART
    act.sa_flags = SA_RESTART;
#endif
    my_sigaction (SIGINT, &act, NULL);
}

/* --------------------------------------------------------------------------------------------- */

extern void
tty_enable_interrupt_key (void)
{
    struct sigaction act;

    memset (&act, 0, sizeof (act));
    act.sa_handler = sigintr_handler;
    sigemptyset (&act.sa_mask);
    my_sigaction (SIGINT, &act, NULL);
    got_interrupt = 0;
}

/* --------------------------------------------------------------------------------------------- */

extern void
tty_disable_interrupt_key (void)
{
    struct sigaction act;

    memset (&act, 0, sizeof (act));
    act.sa_handler = SIG_IGN;
    sigemptyset (&act.sa_mask);
    my_sigaction (SIGINT, &act, NULL);
}

/* --------------------------------------------------------------------------------------------- */

extern gboolean
tty_got_interrupt (void)
{
    gboolean rv;

    rv = (got_interrupt != 0);
    got_interrupt = 0;
    return rv;
}

/* --------------------------------------------------------------------------------------------- */

gboolean
tty_got_winch (void)
{
    fd_set fdset;
    // instant timeout
    struct timeval timeout = { .tv_sec = 0, .tv_usec = 0 };
    int ok;

    FD_ZERO (&fdset);
    FD_SET (sigwinch_pipe[0], &fdset);

    while ((ok = select (sigwinch_pipe[0] + 1, &fdset, NULL, NULL, &timeout)) < 0)
        if (errno != EINTR)
        {
            perror (_ ("Cannot check SIGWINCH pipe"));
            exit (EXIT_FAILURE);
        }

    return (ok != 0 && FD_ISSET (sigwinch_pipe[0], &fdset));
}

/* --------------------------------------------------------------------------------------------- */

gboolean
tty_flush_winch (void)
{
    ssize_t n;
    gboolean ret = FALSE;

    // merge all SIGWINCH events raised to this moment
    do
    {
        char x[16];

        // read multiple events at a time
        n = read (sigwinch_pipe[0], &x, sizeof (x));

        // at least one SIGWINCH came
        if (n > 0)
            ret = TRUE;
    }
    while (n > 0 || (n == -1 && errno == EINTR));

    return ret;
}

/* --------------------------------------------------------------------------------------------- */

void
tty_print_one_hline (gboolean single)
{
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_HORIZ : MC_TTY_FRM_DHORIZ]);
}

/* --------------------------------------------------------------------------------------------- */

void
tty_print_one_vline (gboolean single)
{
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_VERT : MC_TTY_FRM_DVERT]);
}

/* --------------------------------------------------------------------------------------------- */

void
tty_draw_box (int y, int x, int ys, int xs, gboolean single)
{
    int y2, x2;

    if (ys <= 0 || xs <= 0)
        return;

    ys--;
    xs--;

    y2 = y + ys;
    x2 = x + xs;

    tty_draw_vline (y, x, mc_tty_frm[single ? MC_TTY_FRM_VERT : MC_TTY_FRM_DVERT], ys);
    tty_draw_vline (y, x2, mc_tty_frm[single ? MC_TTY_FRM_VERT : MC_TTY_FRM_DVERT], ys);
    tty_draw_hline (y, x, mc_tty_frm[single ? MC_TTY_FRM_HORIZ : MC_TTY_FRM_DHORIZ], xs);
    tty_draw_hline (y2, x, mc_tty_frm[single ? MC_TTY_FRM_HORIZ : MC_TTY_FRM_DHORIZ], xs);
    tty_gotoyx (y, x);
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_LEFTTOP : MC_TTY_FRM_DLEFTTOP]);
    tty_gotoyx (y2, x);
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_LEFTBOTTOM : MC_TTY_FRM_DLEFTBOTTOM]);
    tty_gotoyx (y, x2);
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_RIGHTTOP : MC_TTY_FRM_DRIGHTTOP]);
    tty_gotoyx (y2, x2);
    tty_print_char (mc_tty_frm[single ? MC_TTY_FRM_RIGHTBOTTOM : MC_TTY_FRM_DRIGHTBOTTOM]);
}

/* --------------------------------------------------------------------------------------------- */

void
tty_draw_box_shadow (int y, int x, int rows, int cols, int shadow_color)
{
    // draw right shadow
    tty_colorize_area (y + 1, x + cols, rows - 1, 2, shadow_color);
    // draw bottom shadow
    tty_colorize_area (y + rows, x + 2, 1, cols, shadow_color);
}

/* --------------------------------------------------------------------------------------------- */

char *
mc_tty_normalize_from_utf8 (const char *str)
{
    GIConv conv;
    GString *buffer;
    const char *_system_codepage = str_detect_termencoding ();

    if (str_isutf8 (_system_codepage))
        return g_strdup (str);

    conv = g_iconv_open (_system_codepage, "UTF-8");
    if (conv == INVALID_CONV)
        return g_strdup (str);

    buffer = g_string_new ("");

    if (str_convert (conv, str, buffer) == ESTR_FAILURE)
    {
        g_string_free (buffer, TRUE);
        str_close_conv (conv);
        return g_strdup (str);
    }
    str_close_conv (conv);

    return g_string_free (buffer, FALSE);
}

/* --------------------------------------------------------------------------------------------- */

/** Resize given terminal using TIOCSWINSZ, return ioctl() result */
int
tty_resize (int fd)
{
#if defined TIOCSWINSZ
    struct winsize tty_size;

    /* Make sure to copy to the inner terminal all the fields, even the ones we don't care about,
     * including ws_xpixel and ws_ypixel. */
    if (ioctl (STDOUT_FILENO, TIOCGWINSZ, &tty_size) == -1)
        return -1;
    return ioctl (fd, TIOCSWINSZ, &tty_size);
#else
    return 0;
#endif
}

/* --------------------------------------------------------------------------------------------- */

/** Clear screen */
void
tty_clear_screen (void)
{
    tty_set_normal_attrs ();
    tty_fill_region (0, 0, LINES, COLS, ' ');
    tty_refresh ();
}

/* --------------------------------------------------------------------------------------------- */

void
tty_init_xterm_support (gboolean is_xterm)
{
    const char *termvalue;

    termvalue = getenv ("TERM");

    // Check mouse and ca capabilities
    /* terminfo/termcap structures have been already initialized,
       in slang_init() or/and init_curses()  */
    xmouse_seq = tty_tigetstr ("kmous", "Km");
    smcup = tty_tigetstr ("smcup", "ti");
    rmcup = tty_tigetstr ("rmcup", "te");

    if (strcmp (termvalue, "cygwin") == 0)
    {
        is_xterm = TRUE;
        use_mouse_p = MOUSE_DISABLED;
    }

    if (is_xterm)
    {
        // Default to the standard xterm sequence
        if (xmouse_seq == NULL)
            xmouse_seq = ESC_STR "[M";

        // Enable mouse unless explicitly disabled by --nomouse
        if (use_mouse_p != MOUSE_DISABLED)
        {
            if (mc_global.tty.old_mouse)
                use_mouse_p = MOUSE_XTERM_NORMAL_TRACKING;
            else
            {
                // FIXME: this dirty hack to set supported type of tracking the mouse
                const char *color_term = getenv ("COLORTERM");
                if (strncmp (termvalue, "rxvt", 4) == 0
                    || (color_term != NULL && strncmp (color_term, "rxvt", 4) == 0)
                    || strcmp (termvalue, "Eterm") == 0)
                    use_mouse_p = MOUSE_XTERM_NORMAL_TRACKING;
                else
                    use_mouse_p = MOUSE_XTERM_BUTTON_EVENT_TRACKING;
            }
        }
    }

    /* There's only one termcap entry "kmous", typically containing "\E[M" or "\E[<".
     * We need the former in xmouse_seq, the latter in xmouse_extended_seq.
     * See tickets 2956, 3954, and 4063 for details. */
    if (xmouse_seq != NULL)
    {
        if (strcmp (xmouse_seq, ESC_STR "[<") == 0)
        {
            xmouse_seq = ESC_STR "[M";
            ncurses_key_mouse_means_extended = TRUE;
        }

        xmouse_extended_seq = ESC_STR "[<";
    }
}

/* --------------------------------------------------------------------------------------------- */
