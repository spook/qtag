# qtag

Quick photo tagger for Linux: view a photo, toggle or type tags, move on.
Built for tagging 100k photos fast, with mouse and keyboard together.
Tags are stored inside the photos (embedded XMP `dc:subject`); there is no database.

Status: in daily use (JPEG only). The version history is below.

## Build and run

Debian / Ubuntu package names:

| Needed for | Packages |
|---|---|
| building | `build-essential pkg-config libgtk-3-dev libjpeg-turbo8-dev libgstreamer1.0-dev` |
| running | `libgtk-3-0 libjpeg-turbo8` (pulled in by the above), and `libjpeg-turbo-progs` (`jpegtran`, used by the rotate buttons and keys); for videos `gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav gstreamer1.0-gtk3`, for WebP images `webp-pixbuf-loader` |
| `make test` | `perl` (`prove`, in a default install), `libimage-exiftool-perl` (`exiftool`), `groff-base` (the man page checks); tests skip what is missing |
| working on the source | `clang-format` and `perl`: `make tidy` formats the sources (strings split after each embedded newline, one variable per declaration, clang-format with your `~/.clang-format`, numeric initializers right-aligned); `xvfb` if you want to try the window without a display |

    sudo apt install build-essential pkg-config libgtk-3-dev libjpeg-turbo8-dev libgstreamer1.0-dev libjpeg-turbo-progs
    sudo apt install gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav gstreamer1.0-gtk3   # video frames and playback
    sudo apt install webp-pixbuf-loader                                                                         # WebP images
    sudo apt install libimage-exiftool-perl groff-base      # only for make test

`make deb` builds `build/qtag_VERSION_ARCH.deb` (needs `dpkg-dev fakeroot`); its `Depends` are worked out from the binary by `dpkg-shlibdeps`, so `sudo apt install ./build/qtag_*.deb` pulls the libraries in, with `libjpeg-turbo-progs` and the GStreamer video plugins as recommended packages.

`make rpm` builds `build/rpm/RPMS/ARCH/qtag-VERSION-1.ARCH.rpm` from `packaging/qtag.spec` (needs `rpmbuild`). The one spec serves Fedora / RHEL and openSUSE (it tests `suse_version` for the package names); build on the system you are building for. Not yet built or tried on either.
    make
    make test

    ./qtag [DIR | photo.jpg]     # recursive; a photo starts on that photo
    ./qtag --no-recurse [DIR]    # only the files in DIR itself (-n)
    ./qtag --help                # all options; man -l doc/qtag.1 for everything

Deleting moves photos to the desktop Trash through GIO, so it needs no extra package on a normal desktop.

## Keys and mouse
| Action | Keys / mouse |
|---|---|
| next / previous | Right, Space, n / Left, Backspace, b; Next/Prev buttons; mouse back/forward buttons |
| next / previous, even while typing | PgDn / PgUp |
| jump 10, first, last | Down/Up, Home, End |
| toggle a recent tag | 1 to 9, 0: a key stays with its tag (or click the button) |
| toggle a suggested tag | Alt+1 to Alt+9, Alt+0 (or click the button) |
| add tags | `/`, `t`, Tab or Enter focuses the box. Typing completes from known tags (rest selected; Enter takes it, Delete drops it, so a brand-new tag is never forced). Commas add several: `a, b, c` |
| fix / rename a tag everywhere | right-click the tag (chip or suggestion) > Edit; runs in the background for all photos |
| remove a tag | click its chip |
| copy previous photo's tags | p |
| next untagged photo | u |
| zoom | mouse wheel (about the pointer); + / -; f fit; z 1:1; double-click toggles fit / 1:1 |
| pan | MB2 (or left) drag |
| quit (saves) | q, Ctrl+Q |

Tags are matched ignoring case, and cleaned up on entry (trimmed, spaces collapsed, leading or trailing `/ \\ | , ; : #` removed). A tag matching a known one takes that tag's spelling.

Edits are saved when you leave the photo (and on quit), by atomically rewriting the
file with a new XMP `dc:subject`; mtime and permissions are kept.

## Hierarchy, details, layout (v0.4)

- A slash makes a hierarchy: `Critters/Dogs/Rex`. In the add box, Tab accepts the suggested
  completion one part at a time. Tags are grouped under their first part in both the photo's
  tags and the suggestions; click a group header to collapse or expand it.
- `c` (or the button) cycles 1, 2 or 3 tag columns. The divider between image and tag panes
  is draggable.
- Suggestion buttons show a check mark when the photo already has that tag.
- DETAILS pane: `d` edits the date (YYYY, YYYY-MM or YYYY-MM-DD, optional time; saved as XMP
  photoshop:DateCreated), `m` edits the comment (XMP dc:description). The camera (EXIF) date
  is shown read-only. Both save when you leave the photo.
- Above the image: file name, a copy button and a `path` toggle (copy gives the full path
  when shown, else the file name). Prev/Next sit below the image.
- `qtag --split-commas DIR` rewrites tags such as "Dogs, cats" as separate tags.

## Grid and set editing (v0.5)

- `g` (or the "grid" button) toggles a thumbnail grid in the image pane. Wheel scrolls;
  Ctrl+wheel, `+`/`-` or the slider changes the thumbnail size. Thumbnails load in the
  background, nearest the screen first. `e` (or "tags") shows or hides the tag panel.
- Click selects one photo; Shift-click selects a range; Ctrl-click (or Space) adds or removes
  one. Arrows move, Shift+arrows extend, Ctrl+A selects all, Esc collapses a set to one photo.
- Double-click a photo outside the set (or Enter on a single selection): back to the single
  view. Double-click a photo inside a set of 2+, or press Enter: the tag panel edits the
  whole set.
- Set editing never replaces tags, it only adds or removes what you click:
  - `✕` chip / `✓` suggestion = every selected photo has it; click removes it from all.
  - `+ (3/7)` chip / `◐` suggestion = only some have it; click adds it to the rest.
  - The add box adds to every selected photo. Right-click: Edit everywhere, Add to all,
    Remove from all.
  - Comment editing is off while a set is selected. The Date box sets the date of every selected photo, see v0.25.
- Editing a parent tag (right-click a tag or a group header > Edit) renames it and every tag
  beneath it in the hierarchy, in every photo.

## Panels, trash, tag undo (v0.6)

- The tag panel collapses to a thin strip with a pull-tab (the dots) on the divider; click the
  tab, or press `e`, to collapse or expand. Drag the divider to resize. The Details pane sits
  under the tags pane with its own draggable divider.
- With nothing selected in the grid the panels dim ("Select one or more images"); with a set
  the name bar reads "N images selected".
- Above the tags: Clear all, Undo (brings back what Clear all removed) and Reset (tags as they
  were when the photo was first shown). Both forget when you move to another photo.
- Delete (button or Del key, with a confirmation) moves the photo, or every selected photo, to
  the Trash. Restore (N) puts back everything deleted during this run. Deleting waits until
  the startup tag scan has finished. Trash needs a trash folder on the photo's disk.

## Keyboard focus, zoom (v0.7)

- In Add Tags: Tab accepts a suggested completion one part at a time; with none on offer it
  adds what is typed and moves focus to the buttons. Shift+Tab leaves the box backwards.
  Tab and Shift+Tab then walk Clear all / Undo / Reset, the tag chips, group headers and
  suggestion buttons, Date and Comment. Enter or Space clicks the focused button; Esc returns
  to the image. The box is emptied when you move to another image.
- The zoom button beside the counter shows the zoom as a percentage of the fitted view (100% =
  whole image in the window). Click it to reset to 100%.
- Both dividers are wide, draggable handles. Comments show one `|`-separated part per line.

## v0.8

- The title bar shows the version. Renaming a tag redraws the tags on screen immediately and
  again when the background rename finishes.
- The Details pane has its own pull-tab on the stacked divider; click it to collapse or expand.
- Restore runs in the background and looks the files up directly in the home Trash; if it takes
  over half a second a "Restoring..." box appears until it is done.

## Tag cache
A background scan (lowest CPU and I/O priority) reads every photo's tags to build the tag list and counts.
The list is also kept as plain text, one tag per line, sorted on write, in `DIR/qtag-tags.txt` (or `--cache FILE`;
`--no-cache` to disable). It is only a speed-up: it is read in any order and rebuilt by the scan. Photos stay the single source of truth.

Quitting while a tag edit is still running asks: "Wait for finish" or "Close now".

## Layout
    src/   C sources (xmp, jpeg, cache, scan, vocab, ui, main)
    doc/   design notes
    t/     tests (Perl + a C round-trip helper; `make test`)

## v0.9: leaf matching and drop-down in Add Tags

Typing matches known tags by their last part (the leaf), not only from the start of the path.
Levels, best first: exact tag, whole leaf (`2026`), leaf starts with, a later word in the leaf
starts with (`doe`), path starts with (`Peo`), anywhere in the path. Within a level the most
used tag comes first, so the order is repeatable. Up to 10 matches show in a drop-down under the box.

- One best match is highlighted: Enter adds it, Tab writes its full path into the box first.
- Several tied matches (`2026` under two events): nothing is highlighted and Enter adds nothing;
  pick with Up/Down or a click.
- Shift+Enter adds exactly what is typed (a new tag). Esc closes the list; Esc again leaves the box.
- Inline fill (Tab one part at a time) now fills only what all path-start matches share.
- A new `A/B/Leaf` whose leaf exists under another path is flagged in the hint line.

## v0.9.1: tag counter in the status bar

The right of the status bar shows the number of distinct tags in use: "N tags so far…" beside the
indexing progress while the startup scan runs, then "N photos indexed · M tags cached" when it is
done. It refreshes every 250 ms, so adding a new tag or removing a tag's last use changes it.

## License

MIT. See [LICENSE](LICENSE).

## v0.10: rotate the photo file

Two buttons (↺ ↻) left of the Prev/Next row in single view, or `[` and `]`, turn the photo 90°
left or right. This rewrites the file: the pixels are rotated losslessly with `jpegtran`
(package libjpeg-turbo-progs), all metadata is kept, and an EXIF orientation is applied to the pixels
and reset to 1. Width or height that is not a whole 8/16 px block loses its odd edge strip (a few
pixels, `-trim`), so repeated turns can shave a few more. Atomic, keeps mode and mtime.
Not available in the grid.

## v0.10.1: thumbnails read ahead

The grid no longer waits until a thumbnail scrolls into view. Whenever the grid is shown, a background
read-ahead decodes up to six screens above and below the visible rows (fewer if they would not fit in
half of the 256 MB thumbnail cache), nearest first, so they are usually ready before you scroll to them.
Scrolling far or jumping past the read-ahead range still loads on demand.

## v0.11: browse one directory, group the grid by date

`--no-recurse` (`-n`) browses only the JPEGs in DIR itself, not its subdirectories. The tag cache
`qtag-tags.txt` then holds only the tags of that directory.

In the grid, the **by date** button (or the `s` key) groups the thumbnails by photo date: one divider
line per day ("2026-10-05 Sat  ·  12 photos"), that day's photos below it, oldest first; photos with
the same date keep file order, and photos with no date go last under "No date". A photo's date is the
Date field set in qtag (XMP `photoshop:DateCreated`, which may be just a year or a month: those get a
divider of their own, "1985" or "1985-06"), else the camera's EXIF date taken. The dates are read in the
background the first time you switch it on (status bar: "reading dates N / M"; the grid regroups when
done), then kept until qtag quits. Arrow keys, Home/End, Page Up/Down and Shift-selection follow the
order shown; the single-photo view and Prev/Next stay in file order. Switch it off again to get file order.

## v0.12: grid filter by tag; by date is the default

The grid now opens grouped by date (the **by date** button or `s` switches to file order). Until the first
index scan is done the grid is in file order; it regroups when indexing finishes.

The index scan now reads each photo's tags and date in the same pass and keeps them in memory, so the grid
can be filtered without reading files. The **Filter** bar above the grid:

- Type a tag in the filter box (`f` in the grid) and press Enter; it becomes a chip. It uses the same drop-down
  as Add Tags, plus whole groups: `People` matches `People` and every `People/...` tag. Case is ignored.
- Several chips: **match all** (default) or **match any** (`a`). **untagged** (`u`) matches photos with no tags.
- **stills + videos / stills only / videos only** (`v` cycles): which kinds of file are shown. It combines with the
  tags (videos tagged `Holidays`), and **Clear** resets it.
- Click a chip's × (or Backspace in the empty box) to remove it; **Clear** (`x`) shows everything again.
- "212 of 100000 shown" beside it. Arrow keys, Ctrl+A and set editing work on the photos shown.
- The filter is worked out when you change it, not after every edit, so photos do not vanish while you tag
  them; **↻** (`r`) applies it again. Photos not indexed yet do not match; the filter is reapplied when
  indexing finishes.
- The single-photo view and its Prev/Next still go through all photos in file order.

## v0.12.1: recently used tags

Between Add Tags and Suggested, a **RECENT** row shows the last 16 tags you added (typed, clicked or added to a
set), most recent first. Click one, or press Alt+1 … Alt+9, Alt+0 for the first ten, to toggle it on the photo
(or the selection). The row reorders only when you move to another photo, so it never shifts under the mouse.
It lasts for the session; it is not saved.

## v0.13: index file, operations queue, Fix

**Index file.** `qtag-index.csv` in the browsed directory (or `--cache FILE`) replaces `qtag-tags.txt`
(which can be deleted). One line per photo, plain CSV you can read or edit:

    path,size,changed,date,rating,tag,tag,...
    2019/img 01.jpg,336020,1796521177.791107264,1999-12-25 10:15:28,4,People/Jane Doe,barn

The path is relative to the browsed directory and is quoted only if it contains a comma or a quote;
`changed` is the file's status-change time, which every write changes (even when the modification time
is kept). At startup a photo whose size and change time still match its line is not opened at all; only
new or changed photos are read. The file is saved when indexing finishes and on quit (also after a quit
during indexing, so the next start carries on). With `--no-recurse` the lines for photos in subdirectories
are kept. It is only a cache: delete it and the next start reads every photo again.

**Operations queue.** Tag renames, edits to a selection of photos and deletes are queued and run one at a
time, in order, in the background; they no longer have to wait for indexing or for each other (a delete
waits for indexing to finish before it runs). The status bar shows `queue: N`; click it (or press `o`)
for a window listing what runs (with progress) and what waits, with Cancel for waiting deletes and edits
(a queued rename cannot be cancelled: its new name is already in use). Photos queued for the Trash show a
red cross in the grid and "(queued for the Trash)" above the photo. Quitting with work queued opens a
dialog that waits: qtag quits as soon as the queue is empty; **Don't quit** goes back, **Quit now** lets
the running operation finish and drops the rest. SIGHUP, SIGINT and SIGTERM do the same as Quit now and
print what happens to stdout, for example:

    qtag: caught SIGTERM: finishing the current operation (tags +Qtwo on 121 photos: 115 / 121); 1 queued operation will not be processed

A second signal exits at once (writes are atomic, so no photo is left half-written).

**Fix (`l`, or the Fix button in the single-photo view).** Levels + white balance: each colour channel is
stretched so its darkest 0.5% becomes black and its brightest 0.5% white. That adds contrast to flat or
faded scans and removes colour casts. A photo already at full range is left alone ("nothing to fix").
The preview shows the result: **Accept** (Enter), **Reject** (Esc, or moving to another photo), **Compare**
(`l`, before/after). Accept rewrites the photo (same quantization tables, chroma sampling and progressive
mode as the original, so about the same quality and size; EXIF, XMP, ICC and other metadata kept; a JPEG
comment records what was done; modification time kept) and moves the original to the Trash. **Restore**
undoes it: the fixed version goes to the Trash and the original comes back. Detail that is pure black or
pure white in the scan cannot be brought back by this or any adjustment.

## v0.14: tagging policy (`qtag.cfg`)

A small INI file describes the library's tagging rules. qtag reads `DIR/qtag.cfg` (so a library can carry
its own), else `~/.config/qtag/qtag.cfg`, which is created with the defaults below if it does not exist;
`--config FILE` picks another; `--no-policy` switches enforcement off for the session. A broken file stops
qtag at startup with the reason (fix it, or use `--no-policy`).

```ini
[groups]
# Tags that only group others: a photo gets People/Jane Doe, never plain People.
People =
Animals =
Critters =
Events =
Events/Holidays =
Places =
Things =

[rewrite]
# typed tag = the tag stored instead; YYYY becomes the photo's year (left out if it has no date)
Events/Christmas = Events/Holidays/Christmas/YYYY
```

- **Groups:** adding a group tag on its own is refused: typing `People` and Enter leaves `People/` in the box
  so you type or pick the rest; clicking a bare group suggestion, adding one to a selection, or renaming a
  tag to a bare group says why it was refused. Photos that already carry a bare group tag keep it; its chip
  is drawn amber with a dashed border until you remove it or rename it.
- **Rewrites:** the typed tag, or anything under it, becomes the target (`Events/Christmas/Morning` ->
  `Events/Holidays/Christmas/2026/Morning`); the most specific rule wins; matching ignores case. On a
  selection the year comes from each photo's own date. Rewrites apply when a tag is added, not to tags
  already on photos (rename a tag for that).

## v0.15: synonyms, sticky recent keys, --help, man pages

- **Synonyms:** `qtag.cfg` has a `[synonyms]` section: `Critters = Animals` writes `Animals` (and
  `Critters/Dogs` becomes `Animals/Dogs`) for tags added and renamed to (since 0.17.3 not for the grid filter). `Animals` is a group tag;
  `Critters` is no longer one (it becomes `Animals`, which is). Order: synonyms, then rewrite rules, then the
  group check.
- **Keys swapped:** plain `1`–`9`, `0` toggle the RECENT tags; `Alt+1`–`Alt+0` toggle the SUGGESTED ones.
- **Sticky recent keys:** a tag keeps its key as you go from photo to photo. A new tag gets a free key; only
  when all ten are taken does it take the key of the keyed tag used longest ago. The row shows the keyed tags in
  key order (1 … 9, 0), then any other recent tags, so buttons stay put.
- **`--help`** follows the GNU style (one option per line, `--cache=FILE` as well as `--cache FILE`); unknown
  options and missing arguments are errors (exit 2).
- **Man pages:** `doc/qtag.1` and `doc/qtag.cfg.5` (read them with `man -l doc/qtag.1`). Not installed yet;
  that comes with the package.
- **Typed but not entered:** text left in Add Tags is added when you move on: Prev/Next, PgUp/PgDn, switching
  to or from the grid, or clicking or moving to other photos in the grid (it goes to the photo or selection
  you typed it for). If it cannot be added as it stands (several tags match and none is picked, or it is a
  group on its own), qtag stays where it is and says so, so nothing typed is lost.

## v0.16: qtag --check, a window that shrinks

- **`qtag --check [DIR]`** reports, without changing anything, tags that break the tagging policy (a group on
  its own; a name the policy writes differently, with what it would write), tags holding several tags
  separated by commas, untidy tags, tags on a photo twice, and tags spelled in different case on different
  photos. One line per problem (`path: "tag": problem`), then a summary; exit status 1 when anything was found.
  It reads every photo (not the index), so on a big library it takes as long as a full scan.

      2008/wedding-235.jpg: "People": a group on its own; needs a tag under it (People/…)
      spelled 2 ways: "barn" (6), "Barn" (1); rename the others to "barn"
      checked 121 photos: 18 problems in 15 photos

- **Resizable window:** the window's minimum width went from about 1660 px to about 920 px. Suggestion
  columns follow the panel width (at least 3, more as you widen the panel by dragging its divider); long tag
  names are shortened with "…" when space is tight (the tooltip has the whole name). The key help and the
  comment box wrap, and long status messages are cut short (hover for the whole message). The **columns**
  button and the `c` key are gone.

## v0.16.1: narrower window, focus, short options

- The window can be as narrow as 640 px in both the photo and the grid view: the bottom bar and the grid's filter
  bar wrap onto more rows, the thumbnail slider is shorter, the filter box and buttons have shorter labels, and
  suggestions drop to 2 columns (3 from about 510 px of panel). The old fixed 3-column minimum is gone.
- A click on the window's background (or any label or empty part of a bar) takes keyboard focus out of the date,
  comment and tag boxes and back to the photo or grid, so the single-key shortcuts work again.
- `-k FILE` is short for `--cache=FILE`, `-c FILE` for `--config=FILE` (`-kFILE` works too).
- 0.16.2: clicking into the comment, date, Add Tags or filter box gives it the focus again (0.16.1 took it
  straight back out).
- 0.16.3: the comment box's height is adjustable: drag the divider between it and the key help below it
  (the help scrolls when squeezed). The divider above DETAILS still sets the height of the whole pane.
- 0.16.4: clicking a row in the Add Tags (or filter) drop-down picks it again; since 0.16.1 the click closed
  the list instead.

## v0.17: read-only mode

`qtag -r` (`--read-only`) makes qtag a fast photo and tag viewer. Browse, use the grid, sort it by date, filter
it by tag, read each photo's tags, date and comment. Nothing is written anywhere: no tag, date or comment
change, no rotate or fix, no Trash, no index file (an existing one is still read, so start-up stays quick; run
once without `-r` to build it) and no default `qtag.cfg`. The parts that are only for changing things are
dimmed: Add Tags, RECENT, SUGGESTED, Clear all / Undo / Reset, rotate, Fix, Delete and Restore. The photo's
tags show as plain labels (no ✕), the date and comment boxes can be read and selected but not edited, the
title says "(read-only)", and keys that would change something say so in the status bar instead. Every write
path also refuses in the code, not just in the controls. `-r` cannot be combined with `--split-commas`.
- 0.17.1: thin divider lines in the tag panel, under the photo's own tags and under the Add Tags box, so what is on
  the photo now is clearly separate from what you can add.
- 0.17.2: the divider under the photo's own tags is 4 px thick, so the line between "on the photo" and "add" is
  easy to see.
- 0.17.3: the grid filter no longer maps typed names to synonyms: it filters on what you type.
- 0.17.4: a photo queued for the Trash is greyed out in the photo view (with "Moving to Trash") until the delete
  finishes or you move to another photo.

## v0.18: videos, raw files and sidecars

qtag now shows videos (MP4, MOV, 3GP, AVI, MPG, MKV, WebM, WMV, FLV and others), camera raw files (CR2, NEF,
DNG, ARW and others) and other images (PNG, TIFF, BMP, GIF, WebP) alongside the JPEGs, in the photo view, the
grid, the filter and the index.
- Their tags, comment and date live in an XMP sidecar beside the file, named the digiKam and exiftool way:
  `clip.mp4.xmp` for `clip.mp4`. qtag reads it, writes it atomically, and creates it on the first tag; the file
  itself is never touched. Everything else in an existing sidecar is kept.
- Where the XMP (sidecar or JPEG) also holds Lightroom/digiKam's `lr:hierarchicalSubject` (`People|Jane Doe`),
  it is rewritten to match the tags, so the two lists never disagree.
- A video shows a frame from about a second in, with a ▶ sign (in the grid too). `v` or a click plays it with
  its sound, in place of the photo, with a play/pause button and a seek bar; `v` pauses and carries on. Moving
  to another photo or to the grid stops it.
- A raw file shows its largest embedded JPEG preview, upright; its date taken comes from its own EXIF.
- Delete moves the sidecar to the Trash with its file, and Restore brings both back.
- The index notices sidecar edits made by other programs (a sidecar file's change time is part of the stamp).
- Rotate and Fix work on JPEG photos only.
- Video frames and playback use GStreamer (`gstreamer-1.0` at build time). At run time it needs
  gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-libav and gstreamer1.0-gtk3 (and webp-pixbuf-loader for WebP images); `make deb` recommends them. Frames are
  decoded into plain memory, so a hardware decoder (NVIDIA's) cannot leave a video without a picture.
- 0.18.1: the grid filter has a stills / videos / both choice (`v`), which combines with the tag filter.
- 0.18.2: the deb also recommends gstreamer1.0-plugins-base (playbin, videoconvert) and webp-pixbuf-loader (WebP images).
- 0.18.3: menu entry (Graphics) and icon: `data/qtag.desktop` and `data/qtag.svg`, installed by `make install` and the deb, so qtag shows in the MATE and GNOME (Ubuntu) menus and in "Open with".
- 0.19.0: started without a folder, qtag opens the first of `~/Pictures/library`, `~/Pictures`, `~/Photos/library`, `~/Photos`, `~/Pics/library`, `~/Pics` and nine more (`~/Pictures/Photos`, `~/Documents/Pictures`, `~/Documents/Photos`, `~/DCIM`, `~/Dropbox/Camera Uploads`, `~/Nextcloud/Photos`, `~/Images`, `~/Camera`, `~/Phone`) that has photos or videos (else the current directory). The list is the `[places]` section of `~/.config/qtag/qtag.cfg` (or the `--config` file); without the section the built-in list is used. To browse the current directory, run `qtag .`.
- 0.19.1: nine more default places (listed above), after your six.
- 0.20.0: qtag remembers, per library, the last photo and whether the grid or the single view was showing, in `~/.local/state/qtag/state.ini` (`$XDG_STATE_HOME`). The next start in that folder goes back there; a photo named on the command line opens in the single view. Written every few seconds when it changes and on quit; not with `-r` or `--no-state`.
- 0.20.0 also adds `make rpm` (`packaging/qtag.spec`, `tools/make-rpm.pl`) and installs the man pages with `make install`.

## v0.21: file names and folders follow the date

The new `[naming]` section of `qtag.cfg` holds one pattern that says where a photo with a given date belongs:

```ini
[naming]
pattern = %Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}
undated-string = undated
```

- Tokens: strftime's `%Y %m %d %H %M %S`, plus `{serial}` (digits right after the date, such as a camera's
  number), `{slug}` (the rest of the name) and `{ext}`. Time tokens need a separator (`%H:%M:%S`), so an
  undelimited `125331` is always a serial number. An empty pattern switches this off.
- Parts the date lacks fall out with one separator; a folder known only to the year is `1979-undated`, one
  with no date `undated`. With the default: `2019/20190511/20190511-125331-img.jpg`,
  `1979/1979-undated/197908-scan-01.jpg`, `1979/1979-undated/1979-scan-01.jpg`, `undated/scan-01.jpg`.
- The same pattern reads names back, so every name qtag writes reads back exactly; a name it cannot read
  is never renamed or moved.
- The date: the Date field, else EXIF (or the sidecar); a date in the path that agrees and is more precise wins;
  with none, the path's own date. A path date that disagrees is a conflict and is left alone. A typed date
  always wins.
- Details pane: **keep filename in sync with date** and **keep directory path in sync with date** (on by
  default, remembered) rename and move a photo with its sidecar when its date is changed. Dimmed when the
  pattern has no date in that part.
- Grid: **Tools** checks every photo and lists what is not where the pattern says, with what it would become;
  **Fix** renames and moves the ticked ones in the background (asks first; no undo).
- `qtag --check-paths [DIR]` prints the same report without a window; `qtag --fix-paths [DIR]` moves the plain
  cases and leaves conflicts and taken names alone. Both read dates from the index file when it is current
  (a 50,000-photo library checks in about a second), and `--fix-paths` keeps the index file pointing at the
  moved photos.
- A config file with a mistake no longer stops the window: it says what is wrong and offers Quit or Continue,
  going on without the broken part (a bad `[naming]` turns syncing off; it does not fall back to the built-in
  pattern). The command-line modes still stop with exit status 1.
- Renaming a tag now rewrites only the photos the index says carry it, not every photo in the library.

## v0.22: one library, many arguments; smart reading; formats

- **Arguments:** any number of files and folders, `qtag wedding-*.jpg` shows just those photos. qtag
  looks up from them for the library's top folder (where the `[naming]` pattern fits, else a `[places]`
  folder, else one with `qtag-index.csv` or `qtag.cfg`); that folder holds the index file and anchors the
  pattern, so a session on part of a library keeps names in step too. Arguments from two libraries are
  refused (exit 2). The menu entry passes `%F`, so several photos selected in a file manager open as a set.
- **New default pattern:** `%Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}` (year, then month-day folders).
  To keep day folders, set `pattern = %Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}`.
- **Smart reader:** names the pattern did not write are still read when every folder is a date (or
  `undated`, `YEAR-undated`): the first number in the file name is a date only when it makes sense (year
  1500–2200, a real month and day, `00` for unknown), then a separated time, then a serial number;
  `125331` (year 1253) is a serial, so is `0042`. `IMG_20190511_125331.JPG` becomes
  `2019/0511/20190511-125331-img.jpg`. So Check / Fix can move a library from an older layout.
- **Extensions and case:** `ext-style = canonical` (default) writes `.jpg`, `.mpg`, `.tif` in lower case;
  `slug-case = lower` (default), `upper`, `title` or `keep`. Case-only renames work on drives that ignore case.
- **`leave-alone = misc, ...`:** folders (or globs) never renamed, moved or converted.
- **Formats:** `preferred-format = jpg | png | tif`, `allowed-formats = jpg, png`, `jpeg-quality = 92`.
  With `--convert` (or the Tools window's *Also convert stills* box) other stills are converted: to JPEG,
  every XMP field from the sidecar and any EXIF go inside; to PNG or TIFF (lossless, transparency kept) the
  sidecar goes along and a TIFF's own EXIF date becomes its Date field. The original and its sidecar go to
  the Trash. JPEGs are never converted (`jpg` must stay allowed: a lossless JPEG copy is several times bigger
  and no better), nor are animated GIFs and WebPs, raw files and videos. No new libraries: gdk-pixbuf already
  writes PNG and TIFF.
- TIFF images' own EXIF date taken is now read (it was only read for raw files).
- **`--test-only=WHAT`** prints what qtag worked out and exits, changing nothing: `ARGS` (the library,
  index file and photos the arguments came to), `NAMES` (how each path reads: dates, serial, slug,
  extension, and what would happen), `CONFIG` (every config section as interpreted, defaults filled in),
  `TAGS` (each photo's tags).

## v0.23: the heart (like / dislike)

A rating as simple as it gets: liked, disliked, or neither.

- **Stored as `xmp:Rating`**, the standard XMP field that Lightroom, darktable, digiKam, Shotwell and exiftool
  read and write (in the JPEG, or in the sidecar for other files). Liked writes 4 stars, disliked writes `-1`
  (the standard "rejected"), neither removes the field. 4 or 5 stars from another program count as liked, `-1`
  as disliked; 1 to 3 stars are shown as neither and left alone until you change the heart.
- **Button** beside the date in the Details pane: a grey outline heart (not rated), a red heart (liked), a sick
  green face (disliked); click to go round, hover for the explanation. Keys: `h` like, `y` dislike (again: back
  to neither). Drawn with cairo, so it needs no emoji font.
- **Grid:** a heart or face on the corner of each thumbnail (disliked photos are faded). The keys and the
  button apply to all selected photos, as a queued operation. **Shift+H** (or the new button in the filter bar)
  cycles any rating, liked, disliked, all but disliked; it combines with the tag and stills/videos filters.
  To clear out the bad ones: filter on *disliked*, select all, Delete (to the Trash).
- **Index file** gains a `rating` column. An index file from 0.22 or older is ignored and rebuilt, so the first
  start reads every photo once.
- The window's top right shows the library's full path (hover: whether this session shows all of it).
- `--test-only=TAGS` shows `[liked]`, `[disliked]` or `[N stars]` after each photo's tags.

## v0.24: grid rotation, remembered scale, `--reindex`

- **Rotate buttons in the grid:** the two rotate buttons (and the `[` `]` keys) moved up beside the heart in the
  Details pane and now work in the grid too: every selected photo is rotated losslessly, in the background, and
  the thumbnails show the result when it finishes. Other file types are skipped and counted as failures.
- **Thumbnail size remembered:** the grid's size slider is saved in `state.ini` (`grid-size` under `[options]`,
  for every library) and restored at the next start.
- **Full path:** the *full path* button above the photo hides the library's path in the corner to leave room.
- **`--reindex[=auto|all]`:** brings the index file up to date without a window, for batch jobs. `auto` (also
  plain `--reindex`) reads only photos that changed; `all` (or `force`) reads every photo again. The value must be
  attached with `=`. Prints a summary; exit status 1 if the file cannot be written. Not with `-r` or `--no-cache`.

## v0.25: set the date of a whole selection

With two or more photos selected in the grid the Date box is live again (it was dimmed): type a date and press
Enter or Tab (or click elsewhere, as long as the selected photos are the same). It applies to every selected photo as a queued background job, and then renames and moves the photos to
match (the two check boxes, as for one photo). The box keeps its text empty while a set is selected.

What you type replaces only the parts you type; a part you leave out stays as each photo has it (its Date field,
else its camera date):

| typed | each photo's date becomes |
|---|---|
| `2007` | year 2007; its month, day and time stay |
| `2007-06` | year 2007, month June; its day and time stay |
| `2007-06-15` | exactly that day (time dropped unless typed) |
| `2007-06-00` | June 2007, day unknown |
| `2007-00-00` (or `2007-00`) | the year only |
| `2007-06-15 08:30` | that day and time |

A kept day that does not exist in the new month (31 kept into June) is not changed and is counted as failed. The
`TODO/Fix Dates` tag, or any other, is left alone. Comments, tags and ratings are not touched. Photos whose name
does not fit the `[naming]` pattern, or whose new name is taken, keep their name; the status bar says how many.
