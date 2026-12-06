/* fix.h: one-step photo correction: levels per colour channel, which also balances the white. */
#ifndef QTAG_FIX_H
#define QTAG_FIX_H

#include <glib.h>

/*
 * Build the correction from a picture (packed rows, nch 3 or 4 bytes per pixel, RGB first): for each channel
 * the darkest 0.5% become 0 and the brightest 0.5% become 255, linearly between. Stretching each channel on
 * its own also removes a colour cast (a faded print's yellow, a scanner's blue). A channel that is already
 * nearly full range, or too flat to stretch safely, is left alone. Returns FALSE if nothing would change.
 */
gboolean fix_levels_lut(const guint8* pix, int w, int h, int stride, int nch, guint8 lut[3][256]);

/* Apply the correction in place. */
void fix_apply(guint8* pix, int w, int h, int stride, int nch, const guint8 lut[3][256]);

/*
 * Rewrite the JPEG at path with the correction applied: decoded, corrected and re-encoded with the original's
 * quantization tables, chroma sampling and progressive mode (so about the same quality and size), keeping every
 * APPn and comment marker (EXIF, XMP, ICC...) plus a comment saying what was done (note). Mode and modification
 * time are kept. With trash_original the original goes to the Trash first (it can be restored from there);
 * otherwise it is replaced. Atomic. 0 ok, -1 error (err says why; the original is then untouched).
 */
int fix_file(const char*  path,
             const guint8 lut[3][256],
             const char*  note,
             gboolean     trash_original,
             char*        err,
             size_t       errlen);

#endif
