/* ui.h: the qtag main window. */
#ifndef QTAG_UI_H
#define QTAG_UI_H

#include "scan.h"

/* Run the GTK main loop over pl (the photos under root, recursively or not), starting at index start;
 * cache_path is the index file (NULL for none). Returns exit code. */
int ui_run(PhotoList *pl, long start, const char *cache_path, const char *root, int recurse);

#endif
