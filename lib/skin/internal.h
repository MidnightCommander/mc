#ifndef MC__SKIN_INTERNAL_H
#define MC__SKIN_INTERNAL_H

#include "lib/global.h"
#include "lib/skin.h"

/*** typedefs(not structures) and defined constants **********************************************/

/*** enums ***************************************************************************************/

/*** structures declarations (and typedefs of structures)*****************************************/

/*** global variables defined in .c file *********************************************************/

/*** declarations of public functions ************************************************************/

gboolean mc_skin_ini_file_load (mc_skin_t *mc_skin);
gboolean mc_skin_ini_file_parse (mc_skin_t *mc_skin);
void mc_skin_set_hardcoded_skin (mc_skin_t *mc_skin);

gboolean mc_skin_ini_file_parse_colors (mc_skin_t *mc_skin);
gboolean mc_skin_color_parse_ini_file (mc_skin_t *mc_skin);

gboolean mc_skin_adaptive_init (mc_skin_t *mc_skin);
void mc_skin_adaptive_correct_color (tty_color_pair_t *color);

void mc_skin_hardcoded_ugly_lines (mc_skin_t *mc_skin);
void mc_skin_hardcoded_space_lines (mc_skin_t *mc_skin);
void mc_skin_hardcoded_blackwhite_colors (mc_skin_t *mc_skin);

/*** inline functions ****************************************************************************/

#endif
