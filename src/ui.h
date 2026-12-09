/* ui.h: the qtag main window. */
#ifndef QTAG_UI_H
#define QTAG_UI_H

#include "naming.h"
#include "policy.h"
#include "scan.h"

/* Run the GTK main loop over pl (photos in the library at root: all of them when whole, else the ones asked for),
 * starting at index start;
 * cache_path is the index file (NULL for none); policy (NULL: not enforced) was read from policy_path.
 * naming: the file naming pattern (NULL: its config was wrong); cfg_warning: config problems to show at start.
 * start_grid: begin in the grid; save_state: remember the last photo and view as they change (not in read-only).
 * Returns exit code. */
int ui_run(PhotoList*  pl,
           long        start,
           const char* cache_path,
           const char* root,
           int         whole,
           Policy*     policy,
           const char* policy_path,
           Naming*     naming,
           const char* cfg_warning,
           int         read_only,
           int         start_grid,
           int         save_state);

#endif
