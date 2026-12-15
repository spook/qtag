# qtag

Quick photo tagger for Linux: view a photo, toggle or type tags, move on.
Built for tagging 100,000 photos fast, with mouse and keyboard together.
Tags are stored inside the photos (embedded XMP `dc:subject`, or a sidecar `.xmp` file beside videos, raw files and
other images); there is no database.

qtag is written in plain C with GTK 3, is licensed under the MIT license ([LICENSE](LICENSE)), and comes with man
pages: `qtag(1)` and `qtag.cfg(5)` (`man -l doc/qtag.1`).

## Features

- **Tags in the files.** JPEG tags are embedded XMP `dc:subject`, written atomically with modification time and
  permissions kept. Videos, raw files and other images (PNG, TIFF, BMP, GIF, WebP) get a sidecar named the digiKam
  and exiftool way (`clip.mp4.xmp`); an existing sidecar's other content is kept. Lightroom/digiKam's
  `lr:hierarchicalSubject` is kept in step, so the two lists never disagree.
- **Fast tagging.** Type with a drop-down that matches the last part of a tag first; hierarchy with slashes
  (`Critters/Dogs/Rex`); a RECENT row whose keys (1 to 9, 0) stay with their tags; SUGGESTED tags on Alt+1 to
  Alt+0; copy the previous photo's tags (`p`); jump to the next untagged photo (`u`).
- **Grid with set editing.** A thumbnail grid grouped by date, with selection by click, range, Ctrl, keyboard or
  Ctrl+A. Tags are added to or removed from the whole selection (never replaced), as a queued background job. The
  thumbnail size is remembered.
- **Grid filter.** By tag (several, match all or any, groups included), untagged, stills or videos, and rating.
- **Drag in and out.** Drop photos or folders on the window to copy them into the library, filed by their date under
  the naming pattern (Shift: move); drag photos out to a file manager, mail or chat.
- **Tagging policy** (`qtag.cfg`): group tags that need a subtag, synonyms, rewrite rules with the photo's year;
  `qtag --check` reports every tag that breaks it.
- **The heart.** Like or dislike a photo (or every selected photo) with `h` and `y` or the heart button, stored as
  the standard `xmp:Rating` so other programs read it; filter on it; clear out the disliked ones with Delete.
- **Dates.** Edit a photo's date and comment in the Details pane. The Date box reads ISO dates and everyday ones:
  `1/2/26` (month first; `13/1/26` is day first), `Mar 13 61`, `Jun 5th 53`, `5 Jun 1987`, `June 1987`, with a time
  if you like. With several photos selected the Date box sets
  the date of all of them: the parts you type replace theirs, the parts you leave out stay (`2007-06` keeps each
  day, `2007-00-00` leaves just the year).
- **File names and folders follow the date.** One pattern (`[naming]`, default
  `%Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}`) says where a photo belongs; changing a date renames and moves the photo
  and its sidecar. A smart reader understands names it did not write (`IMG_20190511_125331.JPG`). Tools in the grid
  and the command line check and fix a whole library, and can convert other still formats to JPEG, PNG or TIFF.
- **Rotate and fix.** Lossless 90 degree rotation of the JPEG file (`[` `]`, or buttons that work on the whole
  selection in the grid); levels and white balance with a preview you accept or reject.
- **Videos and raw files.** A frame with a play sign in the photo view and the grid; `v` plays the video with its
  sound; raw files show their embedded preview.
- **Safe and quick.** Edits, renames and deletes run one at a time in a background queue with a progress window;
  Delete moves to the desktop Trash and Restore puts things back; quitting with work queued waits for it; signals
  finish the current operation. An index file makes later starts skip unchanged photos. A read-only mode (`-r`)
  writes nothing at all.
- **Drag and drop out.** Drag the photo, or in the grid a thumbnail or the whole selection, onto a file manager, a mail
  or chat window or any program that takes files: the files are copied, with their sidecars.
- **Remembers.** The last photo and view of each library, the thumbnail size and the date sync boxes.
- **Batch use.** `--check`, `--check-paths`, `--fix-paths`, `--convert`, `--reindex`, `--split-commas`,
  `--test-only`: no window, plain text output, exit status 1 when something needs attention.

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
| pan the zoomed photo | MB2 (or left) drag |
| drag the photo out to a file manager or other program | left drag while it fits the window; Ctrl + left drag when zoomed in (in the grid: drag any thumbnail) |
| quit (saves) | q, Ctrl+Q |

Tags are matched ignoring case, and cleaned up on entry (trimmed, spaces collapsed, leading or trailing `/ \\ | , ; : #` removed). A tag matching a known one takes that tag's spelling.

Edits are saved when you leave the photo (and on quit), by atomically rewriting the
file with a new XMP `dc:subject`; mtime and permissions are kept.

## Using qtag

### Browsing and the window

- Any number of files and folders can be named: `qtag wedding-*.jpg` shows just those photos. qtag looks up from
  them for the library's top folder (where the `[naming]` pattern fits, else a `[places]` folder, else one holding
  `qtag-index.csv` or `qtag.cfg`); that folder holds the index file and anchors the naming pattern. Arguments from
  two libraries are refused. A photo named on the command line opens in the single view.
- Without arguments qtag opens the first of `~/Pictures/library`, `~/Pictures`, `~/Photos/library`, `~/Photos`,
  `~/Pics/library`, `~/Pics` and nine more (`[places]` in `qtag.cfg`) that has photos or videos, else the current
  directory. `qtag .` browses the current directory. `--no-recurse` (`-n`) shows only the files in the folder itself.
- The window can be as narrow as 640 px; the bars wrap and the suggestion columns follow the panel width. Both
  dividers (image / tags and tags / details) drag, and each collapses to a pull-tab (`e` hides the tag panel).
- The top right shows the library's full path (hover for whether the session shows all of it); the **path**
  button above the photo shows the photo's full path instead and hides the library's to leave room.
- The title bar shows the version; the status bar shows the indexing progress, the tag count and the queue.

### Tags

- Tags are matched ignoring case, and cleaned up on entry; a tag matching a known one takes that tag's spelling.
- Typing matches known tags by level, best first: exact tag, whole leaf, leaf starts with, a later word in the leaf,
  path starts with, anywhere in the path; within a level the most used tag comes first. One best match is
  highlighted (Enter adds it, Tab writes its full path); tied matches add nothing until you pick one with Up/Down or
  a click; Shift+Enter adds exactly what is typed. Tab completes one part at a time.
- Tab and Shift+Tab walk Clear all / Undo / Reset, the chips, group headers, suggestions, Date and Comment; Enter or
  Space clicks the focused button; Esc returns to the image. Text typed but not entered is added when you move on;
  if it cannot be added as it stands, qtag stays and says why.
- Tags are grouped under their first part, with collapsible group headers. **Clear all**, **Undo** and **Reset**
  bring back what you removed or the tags as first shown.
- Right-click a tag or a group header > Edit renames it, and everything under it, in every photo (a background job
  that touches only the photos the index says carry it).
- `qtag --split-commas DIR` rewrites tags such as "Dogs, cats" as separate tags.

### The grid

- `g` toggles the grid; Ctrl+wheel, `+` / `-` or the slider sizes the thumbnails (and is remembered). Thumbnails load
  in the background, nearest the screen first, and are read ahead up to six screens each way.
- **by date ↑ / ↓ / by filename** (`s` cycles) groups the thumbnails under one divider per day ("2026-10-05 Sat · 12 photos"), oldest first (↑) or newest first (↓), or shows file order;
  years and months known only partly get dividers of their own; photos with no date go last.
- Click selects, Shift-click a range, Ctrl-click or Space adds or removes, arrows move, Shift+arrows extend,
  Ctrl+A selects all, Esc collapses to one photo. Double-click (or Enter) opens a photo, or edits a set.
- Set editing: `✕` chip / `✓` suggestion = every selected photo has the tag, click removes it from all;
  `+ (3/7)` chip / `◐` suggestion = only some do, click adds it to the rest. The add box adds to every selected photo.
  Comment editing is off while a set is selected.
- **Filter bar:** type a tag (or a whole group) and press Enter to make a chip; **match all** or **match any** (`a`);
  **untagged** (`u`); **stills + videos / stills only / videos only** (`v`); **any rating / liked / disliked /
  all but disliked** (`H`); **Clear** (`x`). The filter is worked out when you change it, not after every edit, so
  photos do not vanish while you tag them; **↻** (`r`) applies it again.
- Delete (button or Del, with a confirmation) moves the photo, or every selected photo, to the Trash; **Restore (N)**
  puts back everything deleted during this run. Photos queued for the Trash show a red cross.

### The heart (like / dislike)

- Stored as `xmp:Rating`: liked is 4 stars, disliked is `-1` (the standard "rejected"), neither removes the field. 4
  or 5 stars from another program count as liked; 1 to 3 stars are shown as neither and left alone until you change
  the heart.
- A grey outline heart (not rated), a red heart (liked) or a sick green face (disliked) beside the date in the
  Details pane, on the corner of each thumbnail (disliked photos are faded), and in the filter bar. Click to go
  round; `h` likes, `y` dislikes (again: back to neither). In the grid it applies to every selected photo.

### Dates, names and folders

- The **Date** box in the Details pane (saved as XMP `photoshop:DateCreated`; the camera's EXIF date is shown beside
  it) takes `YYYY`, `YYYY-MM` or `YYYY-MM-DD` with an optional time, approximate dates, decades and ranges (see below), and everyday formats, which Enter turns into the
  ISO form so you see how it was read: `m` edits the comment (`dc:description`).

  | typed | read as |
  |---|---|
  | `1/2/26`, `1/2/2026`, `01/02/26` | 2026-01-02 (US order, month/day/year) |
  | `13/1/26` | 2026-01-13 (a first number above 12 can only be a day: day/month/year) |
  | `6/1987`, `6/87` | 1987-06 |
  | `Mar 13 61`, `Jun 5th 53` | 1961-03-13, 1953-06-05 |
  | `June 5, 1987`, `5 Jun 1987`, `5th of June 1987`, `1987 Jun 5` | 1987-06-05 |
  | `Jun 1987`, `June 87` | 1987-06 |
  | `20260102` | 2026-01-02 |
  | `1/2/26 3:45pm`, `Mar 13 61 14:30:09` | 2026-01-02T15:45, 1961-03-13T14:30:09 |

  A two-digit year up to this year's last two digits is 20yy, above it 19yy (in 2026: 26 is 2026, 53 is 1953). Text
  that is not clearly a date (`1/2`, `Jun 5`, `2/30/26`) is refused and nothing is saved. The man page has the rules.
#### Approximate dates, decades and ranges

A photo can't always be dated exactly, so the Date field can say how sure you are. **The Date field stores the fuzz;
the file and folder names never do.** Keeping the two apart is the point: the Date keeps what you know, and the
names stay plain digits that any file system, sync tool or backup can carry.

| meaning | stored in the Date field (XMP `photoshop:DateCreated`) | used in the file and folder names |
|---|---|---|
| exact day, month, year | `1950-06-05`, `1950-06`, `1950` | the same |
| approximately | `~1950`, `~1950-06` | `1950`, `1950-06` |
| the whole 1950s | `195X` | `1950` |
| early, mid, late 1950s | `195E`, `195M`, `195L` | `1950` (not 1953 or 1957) |
| a range | `1950-1960`, `1950-06-1951-03` | `1950`, `1950-06` (its first date) |
| approximate range | `~1950-1960` | `1950` |

A file's name and folder always follow the **earliest** year, month or day, so a name never contains `~`, `/`, `X`,
`E`, `M` or `L`. The path check counts a path date equal to the start as agreeing with the Date, so nothing is
flagged. The camera's EXIF date is never changed.

**Typing.** Be generous; Enter turns it into the stored form so you see how it was read:

| you type | stored |
|---|---|
| `~1950`, `c1950`, `c. 1950`, `ca 1950`, `circa 1950`, `about 1950`, `abt 1950`, `around 1950`, `est 1950` | `~1950` |
| `circa Mar 1950` | `~1950-03` |
| `1950s`, `1950's`, `195X`, `50s`, `'50s` | `195X` |
| `early 1950s`, `early 50s`, `195e`, `195XE` | `195E` |
| `mid-1950s`, `195m` | `195M` |
| `late 1950's`, `195l`, `195t`, `195XL` | `195L` |
| `1950-1960`, `1950 - 1960`, `1950~1960`, `1950/1960`, `1950 to 1960`, `between 1950 and 1960`, `BET 1950 AND 1960` | `1950-1960` |
| `1950-60` | `1950-1960` |
| `Mar 1950 to Jun 1951` | `1950-03-1951-06` |
| `1960-1950` (backwards) | `1950-1960` |

**Dash or month?** The digit count after a dash decides: exactly two digits is a month (then a day), so `1950-06` is
June 1950; four digits is the end of a range, so `1950-1960` and `1950-06-1951-03` are ranges. The only shorthand is
a two-digit end year that cannot be a month (13 to 99) after a bare year: `1950-60` is 1950-1960, `1950-06` is June.
`~` before a date means approximately; between two dates it means a range. `195` alone and `1955s` are refused.

**In the grid** the dates sort by their earliest instant. `195E`, `195M` and `195L` sort into the decade (at 1950,
1953 and 1957, the whole-decade `195X` first) and get their own dividers ("1950s", "late 1950s", "c. 1950"); a range
or an approximate month sits with the exact dates at its start. With several photos selected, a fuzzy date typed
replaces each photo's whole date (a decade or range has no month or day to keep).

- With two or more photos selected, type a date and press Enter, Tab or click elsewhere (with the same photos
  selected) to set it on all of them, as a queued job. What you type replaces only the parts you type:

  | typed | each photo's date becomes |
  |---|---|
  | `2007` | year 2007; its month, day and time stay |
  | `2007-06` | year 2007, month June; its day and time stay |
  | `2007-06-15` | exactly that day (time dropped unless typed) |
  | `2007-06-00` | June 2007, day unknown |
  | `2007-00-00` (or `2007-00`) | the year only |
  | `2007-06-15 08:30` | that day and time |

  The same formats work here (`Jun 87` keeps each photo's day, like `2007-06`); `00` to clear a part only in the ISO form. A kept day that does not exist in the new month (31 kept into June) is left as it was and counted as failed. No tag
  is added or removed. The files are then renamed and moved to match (see below).
- **The naming pattern.** `[naming]` in `qtag.cfg` holds one pattern that says where a photo with a given date belongs:

  ```ini
  [naming]
  pattern = %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}
  undated-string = undated
  ```

  - Tokens: strftime's `%Y %m %d %H %M %S`, plus `{serial}` (digits right after the date, such as a camera's
    number), `{slug}` (the rest of the name) and `{ext}`. Time tokens need a separator (`%H:%M:%S`), so an
    undelimited `125331` is always a serial number. An empty pattern switches this off. A library in day folders
    can keep them with `pattern = %Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}`.
  - Parts the date lacks fall out with one separator; a folder known only to the year is `1979-undated`, one with no
    date `undated`. With the default: `2019/0511/20190511-125331-img.jpg`, `1979/1979-undated/197908-scan-01.jpg`,
    `undated/scan-01.jpg`.
  - The same pattern reads names back, so every name qtag writes reads back exactly; a name it cannot read is
    never renamed or moved. A **smart reader** also understands names the pattern did not write when every folder is
    a date (or `undated`, `YEAR-undated`): the first number in the file name is a date only when it makes sense
    (year 1500 to 2200, a real month and day, `00` for unknown), then a separated time, then a serial number;
    `125331` (year 1253) is a serial. `IMG_20190511_125331.JPG` becomes `2019/0511/20190511-125331-img.jpg`.
  - The date: the Date field, else EXIF (or the sidecar); a date in the path that agrees and is more precise wins;
    with none, the path's own date. A path date that disagrees is a conflict and is left alone. A typed date wins.
  - `ext-style = canonical` writes `.jpg`, `.mpg`, `.tif` in lower case; `slug-case = lower`, `upper`, `title` or
    `keep`; case-only renames work on drives that ignore case. `leave-alone = misc, ...` lists folders (or globs)
    never renamed, moved or converted.
- Details pane: **keep filename in sync with date** and **keep directory path in sync with date** (on by default,
  remembered) rename and move a photo with its sidecar when its date is changed. Dimmed when the pattern has no
  date in that part.
- Grid **Tools** checks every photo and lists what is not where the pattern says, with what it would become;
  **Fix** renames and moves the ticked ones in the background (asks first; no undo). The same on the command line:
  `qtag --check-paths [DIR]` reports; `qtag --fix-paths [DIR]` moves the plain cases and leaves conflicts and taken
  names alone. Both read dates from the index file when it is current (a 50,000-photo library checks in about a
  second), and `--fix-paths` keeps the index file pointing at the moved photos.
- **Formats:** `preferred-format = jpg | png | tif`, `allowed-formats = jpg, png`, `jpeg-quality = 92`. With
  `--convert` (or the Tools window's *Also convert stills* box) other stills are converted: to JPEG, every XMP field
  from the sidecar and any EXIF go inside; to PNG or TIFF (lossless, transparency kept) the sidecar goes along and a
  TIFF's own EXIF date becomes its Date field. The original and its sidecar go to the Trash. JPEGs are never
  converted (`jpg` must stay allowed), nor are animated GIFs and WebPs, raw files and videos.
- A config file with a mistake does not stop the window: it says what is wrong and offers Quit or Continue, going on
  without the broken part (a bad `[naming]` turns syncing off). The command-line modes stop with exit status 1.

### Dragging photos out

Photos can be dragged out of the window and dropped on a file manager, a mail or chat window, an upload page or any
other program that accepts files. The drop copies the files; the originals stay put. What is dropped carries the tags as
they are shown (anything waiting to be saved is written first). A photo that keeps its tags in a sidecar goes together
with it (`clip.mp4` and `clip.mp4.xmp`). Photos queued for the Trash are left out. It works in read-only mode too.

- **Photo view:** drag the photo while it fits the window. Zoomed in, a plain drag pans, so hold Ctrl and drag to take
  the file. A click on a video's frame, without moving, still plays it.
- **Grid:** drag any thumbnail. With no set selected (nothing, or one photo) only the photo you drag goes. With a set of
  two or more selected, the whole set goes, plus the photo you drag when it is not in the set; the selection is left
  as it was. A plain click without a drag on a photo outside the set still selects just that photo.
- The pointer carries the photo's thumbnail, with the number of photos when there are several. A program that takes
  text (a terminal, an editor) receives the full paths, one per line.

### Dropping photos in

Drop photos or folders from a file manager (or any program that drags files) anywhere on the window to bring them into
the library. They are **copied** and filed where the `[naming]` pattern says: the folder and file name come from the
photo's own date (Date field, else EXIF), else from the date in its name (`IMG_20190511_125331.JPG` becomes
`2019/0511/20190511-125331-img.jpg`), else `undated`. Hold **Shift** while dropping to **move** them instead (the
originals are removed once the copy is in place). With the pattern off, they keep their names and go in the library's
top folder.

- Folders are searched below; only photos and videos are taken. A sidecar goes with its photo.
- Nothing is ever overwritten: a photo with the name of one already there but other contents gets `-2`, `-3` after its
  name; one identical to it is skipped (with Shift, its original is removed as the move asks).
- It runs in the background queue. When it finishes the new photos are in the list and are the selection, ready to tag.
- Photos dragged out of qtag's own window are ignored; read-only mode refuses drops.
- On the command line: `qtag --import=PATH [--import=PATH]... [--move] [DIR]` does the same without a window and
  prints one line per photo.

### Rotate, fix, videos

- **Rotate** (buttons left of the heart, or `[` and `]`) turns a JPEG 90 degrees left or right by rewriting the file
  losslessly with `jpegtran` (package `libjpeg-turbo-progs`); metadata is kept and an EXIF orientation is applied to
  the pixels and reset to 1. An edge strip that is not a whole 8/16 px block (a few pixels) is trimmed, so repeated
  turns can shave a few more. Atomic, keeps mode and mtime. In the grid it rotates every selected photo in the
  background and the thumbnails show the result.
- **Fix** (`l`, or the button) is levels and white balance: each colour channel is stretched so its darkest 0.5%
  becomes black and its brightest 0.5% white, which adds contrast to flat or faded scans and removes colour casts. A
  preview shows the result: **Accept** (Enter), **Reject** (Esc, or moving on), **Compare** (`l`, before and after).
  Accept rewrites the photo (same quantization tables, chroma sampling and progressive mode; metadata kept; a JPEG
  comment records what was done; mtime kept) and moves the original to the Trash; **Restore** undoes it.
- **Videos** (MP4, MOV, 3GP, AVI, MPG, MKV, WebM, WMV, FLV and others) show a frame from about a second in, with a play
  sign (in the grid too). `v` or a click plays it with sound, with a play/pause button and a seek bar. Raw files (CR2,
  NEF, DNG, ARW and others) show their largest embedded JPEG preview, upright. Delete moves a sidecar to the Trash
  with its file. Rotate and Fix work on JPEGs only. Playback uses GStreamer; frames are decoded into plain memory, so
  a hardware decoder cannot leave a video without a picture.

### The index file, the queue, the state file

- **Index file.** `qtag-index.csv` in the library's top folder (or `-k FILE`; `--no-cache` for none) has one line per
  photo, plain CSV you can read or edit:

      path,size,changed,date,rating,tag,tag,...
      2019/img 01.jpg,336020,1796521177.791107264,1999-12-25 10:15:28,4,People/Jane Doe,barn

  The path is relative to the library; `changed` is the file's status-change time (which every write changes, even
  when the modification time is kept; a sidecar's is included). At startup a photo whose size and change time still
  match its line is not opened at all. A background scan at the lowest CPU and I/O priority reads the rest and builds
  the tag list. The file is saved when indexing finishes and on quit. It is only a cache: delete it and the next
  start reads every photo again. A session on part of a library keeps the lines of the rest.
- **`qtag --reindex[=auto|all]`** brings the file up to date without a window, for batch jobs: `auto` (the default)
  reads only photos that changed, `all` (or `force`) reads every photo again. The value must be attached with `=`.
  It prints a summary and exits 1 if the file cannot be written.
- **Operations queue.** Tag renames, set edits, date changes, rotations, rating changes, moves and deletes run one
  at a time, in order, in the background. The status bar shows `queue: N`; click it (or press `o`) for a window of
  what runs (with progress) and what waits, with Cancel for waiting jobs (a queued rename cannot be cancelled: its new
  name is already in use). Quitting with work queued opens a dialog: qtag quits as soon as the queue is empty;
  **Don't quit** goes back, **Quit now** lets the running operation finish and drops the rest. SIGHUP, SIGINT and
  SIGTERM do the same as Quit now and print what happens to stdout; a second signal exits at once (writes are atomic,
  so no photo is left half-written).
- **State file.** `~/.local/state/qtag/state.ini` (`$XDG_STATE_HOME`) remembers, per library, the last photo and
  whether the grid or the single view was showing, and for every library the thumbnail size and the two date sync
  boxes. Written every few seconds when something changes and on quit; not with `-r` or `--no-state`.

### Tagging policy

A small INI file describes the library's tagging rules. qtag reads `DIR/qtag.cfg` (so a library can carry its own),
else `~/.config/qtag/qtag.cfg`, which is created with the defaults if it does not exist; `-c FILE` picks another;
`--no-policy` switches enforcement off for the session.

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

[synonyms]
# Critters = Animals writes Animals (and Critters/Dogs becomes Animals/Dogs) for tags added or renamed to.

[rewrite]
# typed tag = the tag stored instead; YYYY becomes the photo's year (left out if it has no date)
Events/Christmas = Events/Holidays/Christmas/YYYY
```

- **Groups:** adding a group tag on its own is refused: typing `People` and Enter leaves `People/` in the box so you
  type or pick the rest. Photos that already carry a bare group tag keep it; its chip is drawn amber with a dashed
  border until you remove it or rename it.
- **Synonyms** apply to tags added and renamed to, not to the grid filter. Order: synonyms, then rewrite rules, then
  the group check.
- **Rewrites:** the typed tag, or anything under it, becomes the target (`Events/Christmas/Morning` ->
  `Events/Holidays/Christmas/2026/Morning`); the most specific rule wins; matching ignores case. On a selection the
  year comes from each photo's own date. Rewrites apply when a tag is added, not to tags already on photos (rename a
  tag for that).
- **`qtag --check [DIR]`** reports, without changing anything, tags that break the policy, tags holding several tags
  separated by commas, untidy tags, tags on a photo twice, and tags spelled in different case on different photos.
  One line per problem, then a summary; exit status 1 when anything was found. It reads every photo (not the index).

      2008/wedding-235.jpg: "People": a group on its own; needs a tag under it (People/...)
      spelled 2 ways: "barn" (6), "Barn" (1); rename the others to "barn"
      checked 121 photos: 18 problems in 15 photos

### Read-only mode

`qtag -r` makes qtag a fast photo and tag viewer: browse, use the grid, sort and filter it, read tags, dates and
comments. Nothing is written anywhere: no tag, date, comment or rating change, no rotate or fix, no Trash, no index
file (an existing one is still read; run once without `-r` to build it) and no default `qtag.cfg`. What is only for
changing things is dimmed, the title says "(read-only)", and keys that would change something say so in the status
bar. Every write path also refuses in the code, not just in the controls.

### Command line

    qtag [OPTION]... [DIR | PHOTO]...
      -n, --no-recurse      only the photos in DIR itself
      -r, --read-only       view only; nothing is written
      -k, --cache=FILE      keep the photo index in FILE      --no-cache   no index    --no-state   remember nothing
      -c, --config=FILE     read the tagging policy from FILE  --no-policy  do not enforce it
          --check           report tags that break the policy
          --check-paths     report photos whose name or folder does not match their date
          --fix-paths       rename and move those photos        --convert   also convert other still formats
          --import=PATH     copy photos or folders into the library, filed by [naming]   --move  move them in
          --reindex[=auto|all]   bring the index file up to date, no window
          --split-commas    rewrite "Dogs, cats" as separate tags
          --test-only=WHAT  ARGS, NAMES, CONFIG or TAGS: print what qtag worked out, change nothing
      -h, --help            --version

`--test-only` shows what qtag worked out: `ARGS` (the library, index file and photos the arguments came to), `NAMES`
(how each path reads, and what would happen to it), `CONFIG` (every config section as interpreted, defaults filled
in), `TAGS` (each photo's tags, with `[liked]`, `[disliked]` or `[N stars]`). Exit status: 0 if OK; 1 if there are no
photos, a file cannot be read, the policy file is wrong, or a checking mode found problems; 2 if the command line is
wrong.

## Layout

    src/    C sources
    doc/    man pages: qtag.1, qtag.cfg.5
    data/   menu entry and icon
    t/      tests (Perl + C helpers; `make test`)
    tools/  make deb, make rpm, tidy-c.pl
