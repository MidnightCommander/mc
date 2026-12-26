/*
   lib - tty function testing

   Copyright (C) 2011-2026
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

#define TEST_SUITE_NAME "/lib"

#include "tests/mctest.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef HAVE_SYS_IOCTL_H
#include <sys/ioctl.h>
#endif
#ifdef HAVE_STROPTS_H
#include <stropts.h>  // I_FIND, I_PUSH
#endif
#include <termios.h>  // tcgetsid()

#include "lib/strutil.h"
#include "lib/util.h"

#include "lib/tty/palette.h"
#include "lib/tty/tty.h"

/* --------------------------------------------------------------------------------------------- */
/* @CapturedValue */
static int my_exit__status__captured;

/* @Mock */
void
my_exit (int status)
{
    my_exit__status__captured = status;
}

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_tty_check_term_unset)
{
    // given
    g_unsetenv ("TERM");

    // when
    tty_check_xterm_compat (FALSE);

    // then
    ck_assert_int_eq (my_exit__status__captured, 1);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_tty_check_term_set_empty)
{
    // given
    g_setenv ("TERM", "", TRUE);

    // when
    tty_check_xterm_compat (FALSE);

    // then
    ck_assert_int_eq (my_exit__status__captured, 1);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

START_TEST (test_tty_check_term_non_xterm)
{
    // given
    g_setenv ("TERM", "gnome-terminal", TRUE);

    // when
    const gboolean actual_result_force_false = tty_check_xterm_compat (FALSE);
    const gboolean actual_result_force_true = tty_check_xterm_compat (TRUE);

    // then
    ck_assert_int_eq (my_exit__status__captured, 0);
    mctest_assert_false (actual_result_force_false);
    mctest_assert_true (actual_result_force_true);
}
END_TEST
/* --------------------------------------------------------------------------------------------- */

START_TEST (test_tty_check_term_xterm_like)
{
    // given
    g_setenv ("TERM", "alacritty-terminal", TRUE);

    // when
    const gboolean actual_result_force_false = tty_check_xterm_compat (FALSE);
    const gboolean actual_result_force_true = tty_check_xterm_compat (TRUE);

    // then
    ck_assert_int_eq (my_exit__status__captured, 0);
    mctest_assert_true (actual_result_force_false);
    mctest_assert_true (actual_result_force_true);
}
END_TEST

/* --------------------------------------------------------------------------------------------- */

/* Open a new pseudo-terminal and return the descriptor of its slave side, which does not become
   the controlling terminal. The master descriptor is stored in @master. */
static int
open_pty_slave (int *master)
{
    int slave;

    *master = posix_openpt (O_RDWR | O_NOCTTY);
    if (*master == -1 || grantpt (*master) != 0 || unlockpt (*master) != 0)
        return -1;

    slave = open (ptsname (*master), O_RDWR | O_NOCTTY);
#if defined(I_FIND) && defined(I_PUSH)
    // System V (e.g. Solaris): the slave is not a terminal until these modules are pushed
    if (slave != -1)
    {
        if (ioctl (slave, I_FIND, "ptem") == 0 && ioctl (slave, I_PUSH, "ptem") == -1)
            return -1;
        if (ioctl (slave, I_FIND, "ldterm") == 0 && ioctl (slave, I_PUSH, "ldterm") == -1)
            return -1;
    }
#endif

    return slave;
}

/* --------------------------------------------------------------------------------------------- */

/* Make the terminal @slave the controlling terminal of the calling process, which must be a
   session leader without one. */
static gboolean
acquire_controlling_terminal (int slave)
{
#ifdef TIOCSCTTY
    // ask for it explicitly, because the slave has been opened with O_NOCTTY
    ioctl (slave, TIOCSCTTY, 0);
#else
    // a session leader that opens a terminal without O_NOCTTY makes it its controlling terminal
    const int fd = open (ttyname (slave), O_RDWR);

    if (fd != -1)
        close (fd);
#endif

    return tcgetsid (slave) == getpid ();
}

/* --------------------------------------------------------------------------------------------- */

static gboolean
same_file (int fd1, int fd2)
{
    struct stat st1, st2;

    return fstat (fd1, &st1) == 0 && fstat (fd2, &st2) == 0 && st1.st_dev == st2.st_dev
        && st1.st_ino == st2.st_ino;
}

/* --------------------------------------------------------------------------------------------- */

/* Check that a key typed on the terminal with the @master side can be read from stdin */
static gboolean
key_reaches_stdin (int master)
{
    char buf[8] = "";

    return write (master, "k\n", 2) == 2 && read (STDIN_FILENO, buf, sizeof (buf)) == 2
        && buf[0] == 'k';
}

/* --------------------------------------------------------------------------------------------- */

typedef enum
{
    STDERR_DEVNULL,
    STDERR_TTY_RW,
    STDERR_TTY_WO,
} stderr_setup_t;

/* Session setups for tty_stdin_to_terminal() tests */
static const struct test_tty_stdin_to_terminal_ds
{
    gboolean stdin_is_tty;
    gboolean has_ctty;
    stderr_setup_t stderr_setup;
    gboolean expected_ok;
} test_tty_stdin_to_terminal_ds[] = {
    // stdin is a terminal, no controlling terminal
    { TRUE, FALSE, STDERR_DEVNULL, TRUE },
    // stdin is /dev/null ("mc < /dev/null"), there is a controlling terminal
    { FALSE, TRUE, STDERR_DEVNULL, TRUE },
    // stdin is /dev/null, no controlling terminal, stderr is a terminal
    { FALSE, FALSE, STDERR_TTY_RW, TRUE },
    // stdin is /dev/null, no controlling terminal, stderr is a write-only terminal
    { FALSE, FALSE, STDERR_TTY_WO, FALSE },
    // stdin and stderr are /dev/null, no controlling terminal
    { FALSE, FALSE, STDERR_DEVNULL, FALSE },
};

/* Run tty_stdin_to_terminal() in a new session prepared according to @setup and return
   0 if the result is as expected, a positive code of the failed check otherwise, or 100 plus
   the number of the signal that killed the session (SIGALRM: the session got stuck). */
static int
run_stdin_to_terminal (const struct test_tty_stdin_to_terminal_ds *setup)
{
    pid_t pid;
    int status;

    pid = fork ();
    if (pid == 0)
    {
        int master, slave, devnull, stderr_fd, saved_stdin;
        gboolean ret;

        // don't hang the test; the SIGALRM handler inherited from Check kills the wrong processes
        signal (SIGALRM, SIG_DFL);
        alarm (3);

        // before setsid(), so that the terminal cannot become the controlling one by accident
        // (on illumos, pushing a STREAMS module in a session leader makes it such, as opening does)
        slave = open_pty_slave (&master);
        devnull = open ("/dev/null", O_RDWR);
        if (slave == -1 || devnull == -1)
            _exit (10);

        if (setsid () == -1)
            _exit (11);

        if (setup->has_ctty && !acquire_controlling_terminal (slave))
            _exit (12);

        if (setup->stderr_setup == STDERR_TTY_RW)
            stderr_fd = slave;
        else if (setup->stderr_setup == STDERR_TTY_WO)
            stderr_fd = open (ptsname (master), O_WRONLY | O_NOCTTY);
        else
            stderr_fd = devnull;

        if (dup2 (setup->stdin_is_tty ? slave : devnull, STDIN_FILENO) == -1
            || dup2 (stderr_fd, STDERR_FILENO) == -1)
            _exit (13);
        saved_stdin = dup (STDIN_FILENO);

        ret = tty_stdin_to_terminal ();

        if (!setup->expected_ok)
            // must fail and leave stdin untouched
            _exit (ret ? 1 : (same_file (STDIN_FILENO, saved_stdin) ? 0 : 2));

        if (!ret)
            _exit (3);
        if (!isatty (STDIN_FILENO))
            _exit (4);
        // stdin must be the pty: the original one, /dev/tty or stderr
        if (!key_reaches_stdin (master))
            _exit (5);
        _exit (0);
    }

    if (pid == -1 || waitpid (pid, &status, 0) != pid)
        return 100;

    return WIFSIGNALED (status) ? 100 + WTERMSIG (status) : WEXITSTATUS (status);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test(dataSource = "test_tty_stdin_to_terminal_ds") */
START_PARAMETRIZED_TEST (test_tty_stdin_to_terminal, test_tty_stdin_to_terminal_ds)
{
    // when
    const int actual_result = run_stdin_to_terminal (data);

    // then
    ck_assert_int_eq (actual_result, 0);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

/* Replies of the terminal and the expected result of tty_query_palette() */
static const struct test_tty_query_palette_ds
{
    const char *reply;
    gboolean xterm_flag;
    gboolean expected_ok;
    int expected_fg;
    int expected_bg;
    int expected_red;
} test_tty_query_palette_ds[] = {
    // both terminators, as sent by Konsole
    {
        "\033]10;rgb:cdcd/d6d6/f4f4\033\\\033]11;rgb:1e1e/1e1e/2e2e\033\\"
        "\033]4;1;rgb:b2b2/1818/1818\007\033[?62;1;4c",
        TRUE,
        TRUE,
        0xCDD6F4,
        0x1E1E2E,
        0xB21818,
    },
    // other channel widths, mixed with a key press and a mouse event, no ANSI colors
    {
        "j\033]10;rgb:f/8/0\007\033[<35;4;5M\033]11;rgba:ff/80/00/ff\007\033[?6c",
        TRUE,
        TRUE,
        0xFF8800,
        0xFF8000,
        -1,
    },
    // malformed ANSI color
    {
        "\033]10;rgb:0/0/0\007\033]11;rgb:f/f/f\007\033]4;1;rgb:12345/0/0\007\033[?6c",
        TRUE,
        TRUE,
        0x000000,
        0xFFFFFF,
        -1,
    },
    // colors are not reported
    { "\033[?1;2;4c", TRUE, FALSE, 0, 0, 0 },
    // background is not reported
    { "\033]10;rgb:0/0/0\007\033[?6c", TRUE, FALSE, 0, 0, 0 },
    // malformed background
    { "\033]10;rgb:0/0/0\007\033]11;rgb:0/0\007\033[?6c", TRUE, FALSE, 0, 0, 0 },
    // not an xterm-like terminal: must not be asked
    { "\033]10;rgb:0/0/0\007\033]11;rgb:f/f/f\007\033[?6c", FALSE, FALSE, 0, 0, 0 },
};

/* Run tty_query_palette() on a terminal that has already replied. Return 0 if the result is
   as expected, a positive code of the failed check otherwise. */
static int
run_query_palette (const struct test_tty_query_palette_ds *setup)
{
    const size_t len = strlen (setup->reply);
    pid_t pid;
    int status;

    pid = fork ();
    if (pid == 0)
    {
        int master, slave;
        struct termios mode;
        tty_palette_t palette;

        signal (SIGALRM, SIG_DFL);
        alarm (3);

        slave = open_pty_slave (&master);
        if (slave == -1 || tcgetattr (slave, &mode) == -1)
            _exit (10);

        // tty_init() does this in mc
        mode.c_iflag &= ~(ICRNL | INLCR | IXON);
        mode.c_lflag &= ~(ICANON | ECHO | ISIG);
        if (tcsetattr (slave, TCSANOW, &mode) == -1)
            _exit (11);

        if (dup2 (slave, STDIN_FILENO) == -1 || dup2 (slave, STDOUT_FILENO) == -1)
            _exit (12);
        if (write (master, setup->reply, len) != (ssize_t) len)
            _exit (13);

        mc_global.tty.xterm_flag = setup->xterm_flag;

        if (tty_query_palette (&palette) != setup->expected_ok)
            _exit (1);
        if (setup->expected_ok)
        {
            if (palette.fg != setup->expected_fg)
                _exit (2);
            if (palette.bg != setup->expected_bg)
                _exit (3);
            if (palette.ansi[1] != setup->expected_red || palette.ansi[2] != -1)
                _exit (4);
        }
        _exit (0);
    }

    if (pid == -1 || waitpid (pid, &status, 0) != pid)
        return 100;

    return WIFSIGNALED (status) ? 100 + WTERMSIG (status) : WEXITSTATUS (status);
}

/* --------------------------------------------------------------------------------------------- */

/* @Test(dataSource = "test_tty_query_palette_ds") */
START_PARAMETRIZED_TEST (test_tty_query_palette, test_tty_query_palette_ds)
{
    // when
    const int actual_result = run_query_palette (data);

    // then
    ck_assert_int_eq (actual_result, 0);
}
END_PARAMETRIZED_TEST

/* --------------------------------------------------------------------------------------------- */

int
main (void)
{
    TCase *tc_core;

    tc_core = tcase_create ("Core");

    // Add new tests here: ***************
    tcase_add_test (tc_core, test_tty_check_term_unset);
    tcase_add_test (tc_core, test_tty_check_term_set_empty);
    tcase_add_test (tc_core, test_tty_check_term_non_xterm);
    tcase_add_test (tc_core, test_tty_check_term_xterm_like);
    mctest_add_parameterized_test (tc_core, test_tty_stdin_to_terminal,
                                   test_tty_stdin_to_terminal_ds);
    mctest_add_parameterized_test (tc_core, test_tty_query_palette, test_tty_query_palette_ds);
    // ***********************************

    return mctest_run_all (tc_core);
}

/* --------------------------------------------------------------------------------------------- */
