# qtag

Quick photo tagger for Linux: view a photo, toggle or type tags, move on. Built for tagging 100,000+ photos fast,
with mouse and keyboard together.

Tags live in the photos themselves, as embedded XMP `dc:subject` in JPEGs and a digiKam/exiftool-style sidecar
(`clip.mp4.xmp`) beside videos, raw files and other images. There is no database to lose or migrate: any program that
reads XMP sees the same tags.

qtag is plain C with GTK 3 and GStreamer, MIT licensed ([LICENSE](LICENSE)).

**For usage, refer to the [User's Guide](USER-GUIDE.md).** It covers the window, every feature, and the command
line. The man pages `qtag(1)` and `qtag.cfg(5)` are the full reference.

## Features

- **Tags in the files.** XMP `dc:subject`, written atomically with mtime and permissions kept;
  `lr:hierarchicalSubject` kept in step for Lightroom and digiKam. Sidecars keep any content they already had.
- **Fast tagging.** Type-ahead that matches the last part of a tag first, hierarchical tags (`Animals/Dogs/Rex`),
  a row of recent tags on keys 1 to 0, suggested tags on Alt+1 to Alt+0, copy the previous photo's tags, jump to the
  next untagged photo.
- **Thumbnail grid** grouped by date, with a pinned day heading, multi-select, and tags added to or removed from the
  whole selection as a background job. Filter by tag (all or any), untagged, stills or videos, and rating.
- **Hidden photos.** A photo tagged `Hide/...` (one click says why: poor quality, a duplicate ...) is left out
  until you ask for it with Ctrl+H.
- **Ratings.** Like or dislike, stored as the standard `xmp:Rating`.
- **Dates.** A Date field that reads everyday formats (`1/2/26`, `Jun 5th 53`), approximate dates, decades and
  ranges (`~1950`, `195X`, `1950-1960`), and sets a date on many photos at once.
- **File names and folders follow the date.** One `[naming]` pattern (default
  `%Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}`) files each photo; a smart reader understands camera names it did not write.
  Check, fix and convert a whole library from the grid or the command line.
- **Tagging policy** in `qtag.cfg`: group tags that need a subtag, synonyms, rewrite rules with the photo's year, and
  a `--check` report.
- **Drag and drop.** Drop photos or folders on the window to import and file them (recognised by content, so a
  missing extension is fine). Drag photos out to a file manager, mail or chat.
- **Lossless rotation** (`jpegtran`), one-key levels and white balance with preview.
- **Videos and raw files** shown with a frame or the embedded preview; videos play with sound.
- **Safe.** Writes run one at a time in a background queue; Delete goes to the desktop Trash and Restore brings it
  back; a read-only mode writes nothing at all.
- **Fast starts.** A plain-CSV index file means unchanged photos are not reopened.
- **Batch modes** for scripts: `--check`, `--check-paths`, `--fix-paths`, `--convert`, `--import`, `--reindex`,
  `--split-commas`, `--test-only`.

## Requirements

Debian / Ubuntu package names:

| Needed for | Packages |
|---|---|
| building | `build-essential pkg-config libgtk-3-dev libjpeg-turbo8-dev libgstreamer1.0-dev` |
| running | `libgtk-3-0 libjpeg-turbo8`; `libjpeg-turbo-progs` (`jpegtran`, for rotating); `gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav gstreamer1.0-gtk3` (videos); `webp-pixbuf-loader` (WebP); `heif-gdk-pixbuf` (HEIC, HEIF, AVIF) |
| `make test` | `perl`, `libimage-exiftool-perl`, `groff-base`; tests skip what is missing |
| `make deb` | `dpkg-dev fakeroot` |
| `make rpm` | `rpmbuild` |
| development | `clang-format` (for `make tidy`); `xvfb` to run the window without a display |

```bash
sudo apt install build-essential pkg-config libgtk-3-dev libjpeg-turbo8-dev libgstreamer1.0-dev libjpeg-turbo-progs
sudo apt install gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav gstreamer1.0-gtk3 webp-pixbuf-loader heif-gdk-pixbuf
```

## Building

```bash
make
make test
./qtag --help
```

## Installing

**Debian / Ubuntu package.** `make deb` writes `build/qtag_VERSION_ARCH.deb`. Its dependencies come from
`dpkg-shlibdeps`; `jpegtran`, the GStreamer plugins and the WebP and HEIF loaders are Recommends.

```bash
make deb
sudo apt install ./build/qtag_*.deb
```

**RPM.** `make rpm` writes `build/rpm/RPMS/ARCH/qtag-VERSION-1.ARCH.rpm` from `packaging/qtag.spec`, one spec for
Fedora / RHEL and openSUSE. Build it on the distribution you are installing on. Not yet tried on either.

**From source.** `make install` installs to `/usr/local` (set `PREFIX` and `DESTDIR` as usual): the binary, the menu
entry and icon, and the man pages.

```bash
sudo make install
```

All three install a desktop menu entry (Graphics > qtag) that also offers qtag in a file manager's *Open With* for
photos and videos.

## Quick start

```bash
qtag                     # opens ~/Pictures/library, ~/Pictures, ~/Photos ... whichever has photos
qtag ~/Photos/library    # a library folder, recursively
qtag IMG_1234.jpg        # starts on that photo
qtag -r DIR              # view only, nothing written
```

Then type a tag and press Enter, and move on with Space. `g` switches to the grid. See the
[User's Guide](USER-GUIDE.md).

## Project layout

    cli/        qtag-cli, which reads and writes photos for other programs, without a window
    src/        C sources (ui.c is the window; naming.c, import.c, pathfix.c the filing; xmp.c the metadata)
    doc/        man pages: qtag.1, qtag.cfg.5
    data/       desktop entry and icon
    packaging/  RPM spec
    t/          tests: Perl scripts and C helpers, run by make test
    tools/      make-deb.pl, make-rpm.pl, tidy-c.pl

`make tidy` formats the sources: clang-format with `~/.clang-format`, plus `tools/tidy-c.pl` for what clang-format
cannot do (string literals split after each embedded newline, one variable per declaration, numeric initializers
right-aligned). The version number lives in `src/version.h`, the man pages and `packaging/qtag.spec`.

## For other programs

`qtag-cli` reads and writes tags, dates and comments with no window and no GTK, just as qtag does: see `man qtag-cli`.
kinfolk can use it to write accepted tags into a library.

## Release notes

### 1.11.0 (2026-12-29)
- New: two more reasons to hide a photo, each with its button: `Hide/Business` (work) and `Hide/OffTopic` (not family).

### 1.10.0 (2026-12-29)
- New: a photo is hidden by a tag that says why: `Hide/PoorQuality`, `Hide/Duplicate`, `Hide/PersonalData`,
  `Hide/Embarrassing`, any other `Hide/...`, or plain `Hide`. `Hidden` and `Hidden/...` still hide too.
- New: five **Hide** buttons in the Details pane put these on with one click, on one photo or on all selected ones. A
  photo has one reason at a time: another replaces it, the same one again takes it off.
- `View/...` tags, which say who else may see a photo (for kinfolk), do not hide it here.

### 1.9.0 (2026-12-28)
- New: hidden photos. A photo tagged `Hidden`, or anything under it such as `Hidden/People`, is not shown, in the grid
  or in the single view, and disappears once the tag is written. The **hidden** button (Ctrl+H) shows them; qtag
  remembers the choice. Otherwise it is an ordinary tag.
- Typing `Hidden` and pressing Enter adds just that, even when only tags under it are in use, and it never counts as a
  group that needs a subtag.
- Changed: the rating's icon is a star, gold when liked, instead of a heart. What is saved is the same.

### 1.8.1 (2026-12-27)
- Fixed: `--reindex` emptied the type of every photo in the index. It keeps them now, and fills in the ones that are
  missing.

### 1.8.0 (2026-12-27)
- New: `qtag-cli`, for other programs: `--apply` takes edits on standard input and says what became of each, `--show`
  says what a photo says. It needs GLib only.

### 1.7.2 (2026-12-22)
- The User's Guide has a Part 3: a suggested tagging strategy (groups, people and family-tree IDs, places, events,
  TODO tags as a work queue, a way to work, and a config to start from).

### 1.7.1 (2026-12-22)
- `--move` and Shift-drop no longer delete a source outright: one that is not brought in itself (a duplicate of a photo
  already in the library, one merged into it, or an HEIC/AVIF whose JPEG was made) goes to the Trash, with its sidecar.
  When the Trash cannot take it (a drive without one) it is left where it is and the report says so.
- `--reindex` shows progress on stderr when it takes more than a couple of seconds.

### 1.7.0 (2026-12-22)
- `--import` with a path that does not exist is an error (exit 2), with a hint when it starts with a literal `~`
  (`--import=~/dir`: the shell does not expand it); a named file that is not a photo or video is reported as skipped.
- HEIC, HEIF and AVIF photos (what iPhones and many Android phones now produce) are listed, shown (with
  `heif-gdk-pixbuf`) and tagged in a sidecar, with the date read from their EXIF.
- They are converted to JPEG by default, whenever qtag files them: `qtag --import`, photos dropped on the window, and
  Tools Check / Fix (no `--convert` needed). The JPEG keeps the date taken, GPS position, camera and the colour profile
  (Display P3), is made upright, and is saved at `heif-jpeg-quality` (97). Set `always-convert =` (empty) in the
  `[naming]` section to keep them as they are. `--convert` now also works with `--import`.
- A converted photo is told from one already in the library by its picture, so importing the same HEIC twice does not
  make a second copy (and with `dedupe` on, merges tags as in 1.6.0).
### 1.6.0 (2026-12-22)
- De-duplicating on import. `qtag --import ... --dedupe[=existing|new]`, and `dedupe = yes` in the new `[import]`
  section of the config file (which also applies to photos dropped on the window), look for the imported photo's
  picture (a JPEG's image data, tags and other metadata ignored) among every photo in the library, whatever its name or
  folder. A match is not brought in again: its tags, comment, date and rating are merged into the photo already there
  (tags are added, comments joined with ` | `, a date or rating one copy lacks is taken, and `prefer` says whose wins
  when they differ). With `--move` the original is then moved to the Trash. `--no-dedupe` and `--dry-run` go with it.
  The library's picture hashes are kept in `qtag-content.csv` (a cache).
### 1.5.1 (2026-12-22)
- With several photos selected in the grid, the comment box is no longer disabled: text typed there is appended to the
  comment of every selected photo (after " | " when the photo already has one). It is added when you leave the box, move
  to other photos (Prev, Next, a click in the grid) or quit.

### 1.5.0 (2026-12-16)
- Dropped files are recognised by their contents, so a photo or video with no extension (or a wrong one) is brought
  in with the right extension.
- A drop that brings nothing in, or fails, shows a pop-up that closes itself.
- After a drop, the single-photo view moves to the first new photo.
- The grid's date heading stays pinned at the top while you scroll through a long day.
- A photo with no date of its own whose file name or folder has one is now found by Tools and `--check-paths`;
  Fix and `--fix-paths` write that date (as precise as the path's) into its Date field, moving it too if needed.
  In a folder that is not a date (`misc/web/20191113-…`), the file name's date is read, and the photo moves to its
  date folder.
- Screenshots named `YYYYMMDD-HHMMSS-screenshot.png`, as Ubuntu writes them, are read with their time.
- Tools and `--check-paths` find files whose extension does not match their contents (a PNG named `.jpg`), and Fix
  gives them the right one. The index file gains a `type` column (what each file really is), filled in during the
  background scan, so this needs no extra file reads; an older index is kept and filled in once.
- Tools Check runs in the background, with a progress count and Stop, so the window stays responsive.
- The Details pane shows the photo's Pixel Size (a video's Resolution, from the headers of MP4,
  MOV, 3GP, MKV, WebM, AVI, MPEG, FLV and WMV files) and File Size.
- Tools: a date conflict's box cycles through "use tag date", "use name date" and back to leaving it alone;
  right-click sets many selected rows at once.

### 1.4.1 (2026-12-15)
- The sort button reads "by file" and keeps one width, so the button row no longer wraps.
- *Tags on this photo* gets at least a quarter of the pane height.

### 1.4.0 (2026-12-15)
- Approximate dates, decades and ranges in the Date field (`~1950`, `195X`, `195E/M/L`, `1950-1960`). File and
  folder names use the earliest year or month.

### 1.3.0 (2026-12-15)
- The grid sort button cycles: by date oldest first, newest first, by file name.

### 1.2.0 (2026-12-12)
- Drop photos or folders on the window to copy them into the library, filed by the naming pattern (Shift: move).
- `--import` and `--move` on the command line. `QTAG_DND_DEBUG` traces drags.

### 1.1.0 (2026-12-12)
- Drag photos out of the window (photo view, a thumbnail or the selection) to a file manager or other program.

### 1.0.1 (2026-12-09)
- The Date box reads everyday formats: `1/2/26`, `13/1/26`, `Mar 13 61`, `Jun 5th 53`, `5 Jun 1987`, with a time.

### 1.0.0 (2026-12-09)
First stable release. The 0.x series built up to it:

- **0.25** the Date box sets the date of every selected photo.
- **0.24** rotate in the grid, remembered thumbnail size, `--reindex`.
- **0.23** the heart (like / dislike) as `xmp:Rating`; the library path in the window.
- **0.22** one library from many arguments, smart reading of camera names, still-format conversion.
- **0.21** file names and folders follow the date (`[naming]`).
- **0.20** remembers the last photo and view per library; `make rpm`.
- **0.19** default folders from `[places]`.
- **0.18** videos, raw files and other images with XMP sidecars, video playback; menu entry and icon.
- **0.17** read-only mode.
- **0.16** `--check` report; resizable window down to 640 px.
- **0.15** synonyms, sticky recent-tag keys, Alt+digit suggestions, man pages.
- **0.14** tagging policy in `qtag.cfg`.
- **0.13** index file, background operations queue, levels and white balance fix.
- **0.12** grid tag filter, grid by date, recent tags row.
- **0.11** `--no-recurse`, grid grouped by date.
- **0.10** lossless rotation, thumbnail read-ahead.
- **0.9** type-ahead tag matching, tag counter.
- **0.8** first version: tag editor with grid, hierarchical tags, set editing, details, Trash and Restore.

## License

MIT. See [LICENSE](LICENSE).
