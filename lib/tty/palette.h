
/** \file palette.h
 *  \brief Header: query the colors of the terminal
 */

#ifndef MC__TTY_PALETTE_H
#define MC__TTY_PALETTE_H

#include "lib/global.h"

/*** typedefs(not structures) and defined constants **********************************************/

#define TTY_PALETTE_ANSI_COLORS 8

/*** enums ***************************************************************************************/

/*** structures declarations (and typedefs of structures) ****************************************/

/* Colors are 0xRRGGBB */
typedef struct
{
    int fg;                             // default text color
    int bg;                             // default background color
    int ansi[TTY_PALETTE_ANSI_COLORS];  // -1 if not reported
} tty_palette_t;

/*** global variables defined in .c file *********************************************************/

/*** declarations of public functions ************************************************************/

gboolean tty_query_palette (tty_palette_t *palette);

/*** inline functions ****************************************************************************/

#endif
