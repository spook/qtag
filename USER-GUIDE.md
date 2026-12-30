# qtag User's Guide

This guide is in three parts.

- **[Part 1: Using qtag](#part-1-using-qtag)** is for everyone. It explains what qtag is, what it can do, and how to
  use it from the desktop.
- **[Part 2: qtag on the command line](#part-2-qtag-on-the-command-line)** is for people comfortable in a terminal:
  options, batch jobs, and the configuration file.
- **[Part 3: A tagging strategy](#part-3-a-tagging-strategy)** suggests how to organise your tags, and a way to work
  through a large library.

---

# Part 1: Using qtag

## What qtag is

qtag is a program for **looking at your photos and labelling them with tags**, quickly. A tag is a word or short
phrase that describes a photo: who is in it (`People/Grandma`), where it was taken (`Places/Lake Tahoe`), what it
shows (`Animals/Dogs/Rex`), or what it was (`Events/Holidays/Christmas/1987`). Once your photos are tagged, you can find
every photo of Grandma, or every Christmas, in a moment.

qtag is built for large collections: tens of thousands of photos, one after another. You look at a photo, give it its
tags with a few keystrokes or clicks, and move on to the next.

Some things worth knowing from the start:

- **Your tags are stored inside your photos**, not in a separate database. If you copy a photo to another computer, or
  open it in another photo program such as digiKam or Lightroom, the tags go with it. There is nothing to back up
  separately and nothing to lose.
- **qtag can keep your collection tidy.** It can name and file each photo by the date it was taken, for example
  `2019/0511/20190511-125331-img.jpg` for a photo from May 11th, 2019. You stay in control of when this happens.
- **qtag is careful.** Deleting a photo moves it to the desktop Trash, and you can bring it back. Changes are saved
  one at a time, in the background, so a photo is never left half written.

## What qtag can do

- **Show your photos one at a time**, large, with zoom and pan.
- **Show a grid of thumbnails**, grouped by the day each photo was taken, so you can see and work on many at once.
- **Tag photos fast**: type part of a tag and pick from the list, press a number key for a tag you used recently, or
  click a suggested tag.
- **Tag many photos at once**: select a group in the grid and add or remove a tag on all of them.
- **Organise tags in levels**, such as `People/Smith/John`, so related tags stay together.
- **Find photos** by tag, by "has no tags yet", by photo or video, and by whether you liked them.
- **Mark favourites and rejects** with a star: like, dislike, or neither.
- **Record when a photo was taken**, including rough dates for old prints ("about 1950", "the 1950s", "1950 to 1960").
  Typing `Jun 5th 53` or `1/2/26` works.
- **Add a comment** to a photo, a sentence or two about it.
- **Name and file photos by date**, automatically when you change a date, or for a whole collection at once.
- **Bring photos in** by dragging them onto the window: qtag copies them into your collection and files them by date.
- **Send photos out** by dragging them to a folder, an email or a chat.
- **Rotate photos** a quarter turn without losing any quality.
- **Fix faded or off-colour photos** with one key, and compare before and after before you keep it.
- **Play videos** and show raw camera files, alongside your photos.
- **Delete safely** to the Trash, with a Restore button.
- **Just look**, in a view-only mode where nothing can be changed.
- **Remember where you were**: the last photo, whether you were in the grid, and your thumbnail size.

qtag shows JPEG photos; PNG, TIFF, BMP, GIF, WebP, HEIC, HEIF and AVIF images; raw files from most cameras (CR2, NEF, DNG, ARW and
others); and videos (MP4, MOV, AVI, MKV, WebM, MPG and more).

## Your photo library

qtag works on a **library**: one folder that holds your photos, in as many folders inside it as you like. For example,
`Photos/library` in your home folder.

When you start qtag from the menu, it looks for your photos in the usual places, in this order, and opens the first
one that has any: `Pictures/library`, `Pictures`, `Photos/library`, `Photos`, `Pics/library`, `Pics`, then a few more
such as `DCIM` and `Dropbox/Camera Uploads`. If your photos are somewhere else, see
[Choosing which folders qtag opens](#choosing-which-folders-qtag-opens) in Part 2, or ask whoever looks after your
computer to set it up.

qtag also keeps a small file named `qtag-index.csv` in the library folder. It is a list of what qtag has already
read, so it starts quickly next time. Leave it there. If you delete it, nothing is lost: qtag reads all the photos
again.

## Starting qtag

- **From the menu:** open your desktop's application menu and choose **Graphics > qtag** (it may also be listed under
  *Photography*). qtag opens your library.
- **From a file manager:** right-click a photo or a folder and choose **Open With > qtag**. qtag opens that photo or
  that folder, inside the library it belongs to.

The first time, qtag reads every photo to learn its tags and dates. You can start working straight away; the status
bar at the bottom shows how far it has got. Later starts are much faster.

To close qtag, press `q` or close the window. Your changes are saved first.

## A tour of the window

The window has two halves. You can drag the bar between them, and collapse the right half with `e` to give the photo
the whole window.

**The left half** shows the photo, or the grid of thumbnails.

- Along the top: the photo's file name, a **path** button that shows its full location, a copy button, and the
  **grid** button.
- Along the bottom: which photo you are on (for example `12 / 3407`), the zoom, **Prev** and **Next**, **Restore**
  and **Delete**.

**The right half** is for tags and details, from top to bottom:

- **TAGS ON THIS PHOTO**: the tags the photo has, as small labels ("chips"). Click one to remove it. **Clear all**,
  **Undo** and **Reset** are at the top right.
- **ADD TAGS**: the box where you type a tag.
- **RECENT**: buttons for the tags you used most recently, numbered 1 to 9 and 0.
- **SUGGESTED**: other tags you might want, on Alt+1 to Alt+0.
- **DETAILS**: the rotate buttons, the star, the **Date** box and two checkboxes about file names, and below them a
  box for a comment.
- At the very bottom, a reminder of the main keys.

**The status bar** at the bottom of the window tells you what just happened, how many tags you have, and whether qtag
is busy saving (`queue: 3`).

## Moving between photos

| To go to | Press | Or |
|---|---|---|
| the next photo | Space, Right arrow or `n` | the **Next** button, or your mouse's forward button |
| the previous photo | Backspace, Left arrow or `b` | the **Prev** button, or your mouse's back button |
| 10 photos on or back | Down / Up arrow | |
| the first or last photo | Home / End | |
| the next photo with no tags | `u` | |

While you are typing in a box, the arrow keys move the text cursor. **Page Down** and **Page Up** always go to the next
and previous photo, even while typing.

**Zooming:** turn the mouse wheel over the photo to zoom in on that spot. `+` and `-` zoom, `f` fits the photo to the
window, `z` shows it at full size, and double-clicking switches between the two. When zoomed in, drag the photo to
move around it.

## Tagging a photo

**Typing a tag.** Click in the **ADD TAGS** box, or press `t`, `/` or Enter. Start typing. A list of matching tags you
have already used drops down, the best match highlighted. Press **Enter** to add it, or click the one you want.

- To add a **new tag** that is not in the list, type it in full and press **Shift+Enter**.
- To add **several tags at once**, separate them with commas: `beach, sunset, Places/Maui`.
- **Tab** completes the highlighted tag one level at a time, handy for long tags.
- Capital letters do not matter: typing `rex` finds `Animals/Dogs/Rex`. A tag you already have keeps its spelling.

**Tags in levels.** Use a slash to put a tag inside another: `Animals/Dogs/Rex`, `People/Smith/Jane`. On the right,
tags are grouped by their first level, and you can fold a group away by clicking its heading.

**The number keys.** The **RECENT** row holds the tags you used last. Press `1` to `9` or `0` to add or remove that
tag on this photo. A tag keeps its number while it stays in the row, so your fingers learn where things are.
**Alt+1** to **Alt+0** do the same for the **SUGGESTED** tags.

**Copying tags.** Press `p` to give this photo all the tags of the previous one. Ideal for a run of photos from the
same day.

**Removing a tag.** Click its chip under TAGS ON THIS PHOTO. **Clear all** removes every tag; **Undo** brings back what
Clear all removed; **Reset** puts the photo's tags back as they were when you arrived at it.

**Renaming a tag everywhere.** Right-click a tag (a chip, a suggestion or a group heading) and choose **Edit**. Fix
a misspelling, or move a tag to a new place (`Dogs` to `Animals/Dogs`), and qtag changes it in every photo that has
it, in the background.

**Saving.** You never need to save. Tags are written to the photo when you move to another photo, and when you quit.

## The grid

Press `g`, or click **grid**, to see thumbnails. Press `g` again, double-click a thumbnail, or press Enter to go back to
one photo at a time.

**Order.** The button at the bottom cycles through **by date ↑** (oldest first), **by date ↓** (newest first) and
**by file** (name order); `s` does the same. By date, each day has a heading with the date and how many photos it
has, such as "2026-10-05 Sat · 12 photos". While you scroll through a long day, its heading stays at the top. Photos
with no date come last.

**Size.** Drag the slider at the bottom, press `+` or `-`, or hold Ctrl and turn the wheel. qtag remembers the size.

**Selecting.**

| To | Do |
|---|---|
| select one photo | click it |
| select a run of photos | click the first, then Shift-click the last |
| add or remove one photo from the selection | Ctrl-click it, or move to it and press Space |
| select everything shown | Ctrl+A |
| go back to just one photo | Esc |

Arrow keys move around; Shift with an arrow key extends the selection.

## Tagging many photos at once

Select several photos in the grid. The right half now speaks for the whole selection:

- A tag typed in **ADD TAGS**, or chosen with a number key, is **added to every selected photo**. Nobody's other tags
  are touched.
- A chip marked **✕** is on every selected photo: click it to remove it from all of them.
- A chip marked like **+ (3/7)** is on only some of them (3 of the 7): click it to add it to the rest.
- In the suggestions, **✓** means all of them have it and **◐** means some do.
- The star, the rotate buttons and the Date box also apply to every selected photo.
- The comment box applies too, but it **appends**: a line above it says so. Type the text; it is added when you leave
  the box (Tab, Esc or a click elsewhere), move to other photos (Prev, Next, a click in the grid) or quit. A photo with a comment keeps it and gains ` |`, a new line and your text; a photo
  without one gets your text as its comment.

The change runs in the background. You can keep working while it does.

## Finding photos: the filter bar

In the grid, the bar above the thumbnails narrows down what is shown.

- **By tag:** type a tag (or a whole group, such as `People`) in the filter box and press Enter. It becomes a chip.
  Add more tags the same way. **match all** shows photos that have every one of them; click it to switch to
  **match any** (`a`).
- **untagged** (`u`): only photos with no tags at all. A good way to see what is left to do.
- **stills + videos** (`v`): switches between everything, photos only, and videos only.
- **any rating** (`H`): switches between all photos, liked, disliked, and all but disliked.
- **Clear** (`x`): show everything again.

The filter does not change while you work, so a photo you just tagged does not vanish from under you. Click **↻** (or
press `r`) to apply the filter again.

## Hidden photos

To keep a photo out of sight, click one of the **Hide** buttons in the Details pane. Each stands for a reason, and
puts on a tag that says so:

| Button | Tag | For |
|---|---|---|
| trashcan | `Hide/PoorQuality` | blurred, dark, a shot of the floor |
| two photos | `Hide/Duplicate` | one of many shots of the same thing, a second scan, a smaller copy |
| ID card | `Hide/PersonalData` | papers, account numbers, addresses |
| blushing face | `Hide/Embarrassing` | what somebody would rather not have shown |
| briefcase | `Hide/Business` | work: business papers, designs, pictures of a job |
| crossed-out person | `Hide/OffTopic` | not family: a receipt, an inventory shot, a view that means something only to you |
| closed eye | `Hide` | another reason, or none given |

A photo has one reason at a time: another button replaces it, and the same button again takes it off. In the grid the
buttons work on every selected photo. A blue button is the reason the photo (or every selected photo) is hidden for; an
orange one is the reason for only some of them.

Once the tag is saved, the photo is gone from the grid and from Next and Prev. In the grid that is as soon as a
selection has been tagged; for a single photo it is when you move off it.

The **hidden** button at the top right (Ctrl+H) shows hidden photos too, among the others, and hides them again. qtag
remembers the choice for next time. While they are not shown, the filter bar says how many there are.

Otherwise these are ordinary tags: you can type them, and any other `Hide/...` hides a photo too, as do the older
`Hidden` and `Hidden/...`. Nothing is deleted or moved: to bring a photo back, show the hidden photos and take the tag
off. To see only the hidden ones, show them and filter on `Hide`, or on one reason.

A `View/...` tag, such as `View/Kin`, does not hide a photo in qtag. It says who else may see the photo, for programs
that show a library to several people.

Hiding is not deleting, and it is not protection either: the file is where it was, and any other program
shows it.

## The star: likes and dislikes

In the Details pane, beside the date, is a star.

- A grey outline: not rated.
- A gold star: liked. Press `h`.
- A green sick face: disliked. Press `y`.

Press the same key again, or click the star, to change it. Liked and disliked photos show the mark on their
thumbnail too, and disliked ones are faded. Use the filter's rating button to see only your favourites, or to gather
the rejects and delete them in one go. Other photo programs see a like as four stars and a dislike as "rejected".

We recommend to not overuse this Like star.  We presume that if you have the photo in your library,
then you already like it somewhat -- otherwise why have it?  (And the "yuck" icon is to help you prune 
your library to get rid of the bad ones).  So, use it sparingly - just the really liked photos.  

Other photo tagging apps give you 0 thru 5 stars.  We kept it simple on purpose.  


## Dates and comments

**The Date box** in the Details pane holds the date the photo was taken. The camera's own date, if it recorded one, is
shown just above it for comparison. Press `d` to jump to the Date box, type a date, and press Enter. qtag shows the
date in a standard form so you can see how it was read. To the right, above the two checkboxes, are the photo's
**Pixel Size** (for a video, its **Resolution**) and **File Size** (in kB, MB or GB); with several photos selected they are dimmed and empty.

You can type dates the way you would write them:

| you type | qtag reads it as |
|---|---|
| `1/2/26` | January 2nd, 2026 (month first, as in the US) |
| `13/1/26` | January 13th, 2026 (13 cannot be a month, so day first) |
| `Mar 13 61`, `Jun 5th 53` | March 13th, 1961; June 5th, 1953 |
| `5 Jun 1987`, `June 5, 1987` | June 5th, 1987 |
| `June 1987`, `6/87` | June 1987, day unknown |
| `1987` | 1987, month and day unknown |
| `1/2/26 3:45pm` | January 2nd, 2026, 3:45 in the afternoon |

A two-digit year is this century if it is not in the future, otherwise last century: in 2026, `26` is 2026 and `53`
is 1953. If qtag cannot be sure what you meant (`1/2` with no year, or `2/30/26`), it says so and saves nothing.

**Rough dates.** Old prints rarely have an exact date. You can say how sure you are:

| you type | meaning |
|---|---|
| `about 1950`, `circa 1950`, `c. 1950`, `~1950` | around 1950 |
| `1950s`, `50s` | some time in the 1950s |
| `early 1950s`, `mid 1950s`, `late 1950s` | the early, middle or late part of the decade |
| `1950 to 1960`, `between 1950 and 1960` | some time in that span |
| `Mar 1950 to Jun 1951` | some time between those months |

The Date box keeps exactly what you said. File names and folders only ever use the earliest plain date (`1950`), so
they stay simple.

**Setting the date of many photos.** Select them in the grid, type a date in the Date box, and press Enter. Only the
parts you type are changed: typing `2007` changes each photo's year but keeps its month and day; typing `2007-06`
changes the year and month but keeps each day. Typing `2007-00-00` leaves just the year, clearing month and day.

**The comment box** under the Date is for a sentence or two about the photo. Press `m` to jump to it.

## File names and folders that follow the date

qtag can name and file each photo by its date. With the standard settings, a photo from May 11th, 2019 is kept as:

    2019/0511/20190511-125331-img.jpg
    year/monthday/date-number-name.jpg

Photos with no date go in a folder named `undated`; a photo known only to 1979 goes in `1979/1979-undated`.

**When you change a date.** The two checkboxes under the Date box, **keep filename in sync with date** and **keep
directory path in sync with date**, decide what happens. With both ticked (the standard), changing a photo's date
renames it and moves it to the right folder. Untick either to leave names or folders alone. qtag remembers your
choice.

**Tidying the whole library.** Photos that were already in your library before keep their old names until you ask.
In the grid, click **Tools**, then **Check**. qtag checks every photo and lists each one that is not where it belongs,
with the name it would get. On a big library this takes a moment; a count shows how far it is, the rest of qtag
keeps working, and **Stop** gives up. Tick the ones you want, and click **Fix**. qtag asks once more, then renames and moves them in the
background. There is no undo for this, so look over the list first.

**Photos with no date of their own.** Many photos, scans especially, carry no date inside them, but their file
name or folder has one: `2019/0511/20190511-img.jpg`, or a phone's `IMG_20190511_125331.jpg`. The Check lists each
such photo as **set date**, and Fix writes the date from its name into its Date field, so it sorts and groups under
the right day in the grid. Only as much of the date as the name shows is used: a photo in `1979/1979-undated` gets
just 1979. A photo that also needs moving is moved and dated in one go. A photo in a folder that is not a date, such as
`misc/web/20191113-155008-crazy-capsules.jpg`, is dated from its file name and moved to `2019/1113/`. A screenshot
named `20230518-183537-screenshot.png`, as Ubuntu writes them, also gets its time, 18:35:37. Untick any whose name holds some other date,
such as the day it was scanned.

Photos are left alone, and shown as such in the list, when:

- the date in the name disagrees with the photo's own date (a *conflict*: you decide which is right; see below);
- the name qtag wants is already taken by another photo;
- the photo is in a folder you have told qtag to leave alone (see [The naming pattern](#the-naming-pattern) in
  Part 2).

**Wrong extensions.** A file whose extension does not match what is really inside it, such as a PNG picture named
`.jpg`, is listed as **fix** with "extension (it is a PNG file)", and Fix gives it the right one. Spellings such as
`.JPEG` become `.jpg` the same way. Camera raw files (`.nef`, `.dng` and the like) are left as they are.

**Date conflicts.** Click a conflict's box to choose which date is right. Once: **use tag date** (a tick), and the
photo moves to the name and folder of the date inside it. Twice: **use name date** (a dash), and the date from its
name goes into its Date field instead, with a time only when the name surely has one (such as a screenshot's
`20230518-183537-screenshot.png`); it moves only if its folder does not already match. A third click leaves it alone
again. **Would become** shows where each will go. To set many at once, select them (right-click offers **Select
all**), right-click, and pick the choice.

**Converting other image types.** The Tools window has a box, **Also convert stills**. Ticked, it converts photos in
formats you do not want to keep (with the standard settings, anything that is not JPEG, such as PNG, TIFF or BMP) to
JPEG, keeping their tags and dates. Animated GIFs, raw camera files and videos are never converted. The originals go
to the Trash.

## Bringing photos in

Drag photos, or whole folders, from your file manager onto the qtag window, and let go. qtag **copies** them into your
library and files each one by its date, just as above. Hold **Shift** as you let go to **move** them instead, so the
originals are removed once the copies are safely in place.

- A photo's date comes from the photo itself (the camera's date, or one you set), or else from a date in its file
  name, such as `IMG_20190511_125331.jpg`. A photo with neither goes into the `undated` folder under its own name.
- A file with no extension, or the wrong one, is still recognised as a photo or video by its contents and given the
  right extension. (Inside a dropped folder, only files with a proper photo or video extension are taken.)
- Nothing is ever overwritten. If a different photo already has the name, the new one gets `-2`, `-3` and so on. If an
  identical photo is already there, it is skipped.
- Optionally, **de-duplicate by picture** (see below).
- When it is done, the new photos are selected, ready for you to tag, and the single-photo view shows the first of
  them.
- If nothing could be brought in, or something went wrong, a message pops up for a few seconds.

**De-duplicating on import.** The check above only catches a file with the same name and the same bytes. To also catch
the same picture under another name, in another folder, or with different tags, put this in your `qtag.cfg`:

    [import]
    dedupe = yes
    prefer = existing

qtag then compares the pictures themselves, ignoring tags (for a JPEG, its image data; EXIF, XMP and comments are not
part of the picture). A photo whose picture is already in the library is **not brought in**. Its tags, comment, date
and rating are **merged into the photo already there**, which keeps its name and place:

- Tags it lacks are added (your synonym and rewrite rules apply to them).
- The comment gains the new text after ` | `, unless it has that text already.
- A date or rating only one of the two has is taken.
- If both have one and they differ, `prefer` decides: `existing` (the default) keeps the library's, `new` takes the
  imported copy's. A date changed this way does not rename the photo: run Tools Check (or `--fix-paths`) to move it.
- When moving (Shift, or `--move`), the original goes to the Trash once it has been merged. Copies repeated within the one
  import are found too.

The first import with this on reads each library photo once; the results are kept in `qtag-content.csv` in the
library's top folder (a cache, safe to delete), so later imports are quick. On the command line, `--dedupe[=PREFER]`
turns it on for a run, `--no-dedupe` turns it off, and `--dry-run` shows what an import would do without changing
anything.

## Sending photos out

Drag a photo out of qtag and drop it on a folder, an email you are writing, a chat window or an upload page. The file
is **copied**; your original stays where it is, with its tags.

- **One photo:** drag the photo itself while it fits in the window. When you are zoomed in, a plain drag moves around
  the photo, so hold **Ctrl** while dragging to take the file.
- **In the grid:** drag any thumbnail. If you have selected several photos, the whole selection goes.

## Deleting and restoring

Press **Delete** (or click the **Delete** button) to move the photo, or every selected photo, to the desktop Trash.
qtag asks first. Photos waiting to go show a red cross.

**Restore** puts back everything deleted since you started qtag. After you quit, you can still get them back from the
desktop Trash.

## Rotating and fixing photos

**Rotate.** The two arrow buttons beside the star, or the `[` and `]` keys, turn a photo a quarter turn left or
right. The picture loses no quality. In the grid, every selected photo is turned. This needs the `jpegtran` program,
which the qtag package recommends. It works on JPEG photos only.

**Fix.** Press `l` (or the Fix button) on a faded scan or a photo with a colour cast. qtag stretches the colours so the
darkest part becomes black and the brightest white, and shows you the result.

- **Accept** (Enter) keeps it.
- **Reject** (Esc, or just moving on) throws it away.
- **Compare** (`l`) flips between before and after.

When you accept, the original goes to the Trash, so **Restore** undoes it. Fix works on JPEG photos only.

## Videos and raw files

A video shows a frame from about a second in, with a play sign. Press `v` or click it to play it with sound, with a
play/pause button and a slider. Raw camera files show the preview picture the camera stored inside them. You tag,
date, rate and delete videos and raw files just like photos. Their tags are kept in a small companion file beside them
(for example `clip.mp4.xmp`), which qtag keeps with the video when it is moved, copied or deleted.

## When qtag is busy

Renaming a tag everywhere, tagging a selection, changing dates, rotating, moving and deleting all wait their turn in a
**queue** and run one at a time in the background. The status bar shows `queue: N`. Click it, or press `o`, to see
what is running and what is waiting, and to cancel waiting jobs.

If you quit while the queue is busy, qtag waits until it is done and then closes. **Don't quit** takes you back;
**Quit now** finishes the job in hand and drops the rest.

## View-only mode

If you want to browse photos without any chance of changing them, for example on a shared computer, qtag can run in
**read-only** mode. Everything that would change something is greyed out, and the title bar says *(read-only)*. See
[Read-only mode](#read-only-mode) in Part 2 to set it up.

## Tips

- Work by day in the grid: select a day's photos, give them the shared tags (place, event) at once, then go through
  them one by one for the people.
- Use **untagged** in the filter, or `u` in the single view, to find what is left.
- Press `p` to copy the last photo's tags, then remove the one or two that do not apply.
- Number keys are faster than typing: your most-used tags quickly settle on the same keys.
- Put people under `People/`, places under `Places/`, and so on. The filter accepts a whole group, so `People` finds
  every photo with anyone in it.
  [Part 3](#part-3-a-tagging-strategy) has a full scheme.

## Keys at a glance

| Action | Keys |
|---|---|
| next / previous photo | Space, Right, `n` / Backspace, Left, `b` |
| next / previous, even while typing | Page Down / Page Up |
| jump 10, first, last | Down / Up, Home, End |
| next untagged photo | `u` |
| type a tag | `t`, `/`, Tab or Enter |
| add a new tag exactly as typed | Shift+Enter |
| recent tag on or off | `1` to `9`, `0` |
| suggested tag on or off | Alt+`1` to Alt+`0` |
| copy the previous photo's tags | `p` |
| date / comment | `d` / `m` |
| like / dislike | `h` / `y` |
| rotate left / right | `[` / `]` |
| fix colours | `l` |
| play a video | `v` |
| zoom in / out, fit, full size | `+` / `-`, `f`, `z` |
| grid on or off | `g` |
| grid order | `s` |
| show or leave out hidden photos | Ctrl+H |
| select all / one | Ctrl+A / Esc |
| filter: match all or any, untagged, stills or videos, rating, clear, re-apply | `a`, `u`, `v`, `H`, `x`, `r` |
| hide or show the right half | `e` |
| show the queue | `o` |
| delete to Trash | Delete |
| back to the photo from a box | Esc |
| quit | `q`, Ctrl+Q |

---

# Part 2: qtag on the command line

This part assumes you are comfortable in a terminal and editing a text configuration file. The man pages, `man qtag`
and `man qtag.cfg`, are the complete reference; this is the practical tour.

## Running qtag

    qtag [OPTION]... [DIR | PHOTO]...

- `qtag` alone opens the first `[places]` folder that holds photos or videos, else the current directory.
- `qtag DIR` opens a folder and everything below it. `-n` / `--no-recurse` shows only the folder itself.
- `qtag PHOTO...` shows just those photos (`qtag wedding-*.jpg`). A single photo opens in the single view.
- `qtag .` browses the current directory.

Any number of folders and photos can be named, but they must all belong to **one library**. qtag looks upward from
them for the library's top folder: a `[places]` folder, else the highest folder where the naming pattern fits, else
one holding `qtag-index.csv` or `qtag.cfg`. That folder holds the index file and anchors the naming pattern. Arguments
from two libraries are refused.

| Option | Effect |
|---|---|
| `-n`, `--no-recurse` | only the photos in DIR itself |
| `-r`, `--read-only` | view only; nothing is written |
| `-k FILE`, `--cache=FILE` | keep the index in FILE instead of `LIBRARY/qtag-index.csv` |
| `--no-cache` | no index file at all |
| `--no-state` | do not remember the last photo and view |
| `-c FILE`, `--config=FILE` | read the configuration from FILE |
| `--no-policy` | do not enforce the tagging policy this session |
| `-h`, `--help`; `--version` | help, version |

## Read-only mode

`qtag -r` is a fast viewer: browse, use the grid, sort and filter, read tags, dates and comments. Nothing is written:
no tags, dates, comments or ratings, no rotate or fix, no Trash, no index file (an existing one is still read, so run
once without `-r` to build it) and no default `qtag.cfg`. The write paths refuse in the code as well as in the controls.

For a read-only menu entry, copy `/usr/share/applications/qtag.desktop` to `~/.local/share/applications/qtag-view.desktop`,
and change `Name=` and `Exec=qtag -r %F`.

## Batch modes

These run without a window, print plain text, and exit with status 1 when something needs attention, so they fit
scripts and cron jobs.

| Command | Does |
|---|---|
| `qtag --check [DIR]` | Reports tags that break the policy, tags holding several comma-separated tags, untidy tags, duplicate tags, and tags spelled in different case on different photos. Reads every photo. |
| `qtag --check-paths [DIR]` | Reports photos whose name or folder does not match their date, and what each would become, and photos with no date of their own whose path has one. |
| `qtag --fix-paths [DIR]` | Renames and moves those photos, and writes the path's date into the Date field of the ones with none. Plain cases only: conflicts and taken names are left and reported. Keeps the index up to date. |
| `qtag --fix-paths --convert [DIR]` | Also converts still formats that are not allowed (see [Formats](#formats)). |
| `qtag --import=PATH... [--move] [--dedupe[=existing\|new]] [--dry-run] [DIR]` | Copies (or moves) photos and folders into the library, filed by the naming pattern; one line per photo. `--import` can be given several times. `--dedupe` merges a photo whose picture is already in the library into it instead; `--dry-run` only says what would happen. |
| `qtag --reindex[=auto\|all] [DIR]` | Brings the index file up to date. `auto` (the default) reads only changed photos; `all` reads everything. The `=` is required. |
| `qtag --split-commas [DIR]` | Rewrites tags such as `Dogs, cats` as separate tags. |
| `qtag --test-only=WHAT [ARGS]` | Prints what qtag worked out and changes nothing. `ARGS`: the library, index file and photos the arguments came to. `NAMES`: how each path reads, and what would happen to it. `CONFIG`: every config section as interpreted, defaults filled in. `TAGS`: each photo's tags and rating. |

`--check-paths` and `--fix-paths` read dates from the index when it is current, so a 50,000-photo library checks in
about a second.

Example `--check` output:

    2008/wedding-235.jpg: "People": a group on its own; needs a tag under it (People/...)
    spelled 2 ways: "barn" (6), "Barn" (1); rename the others to "barn"
    checked 121 photos: 18 problems in 15 photos

**Exit status:** 0 OK; 1 no photos, a file could not be read, the configuration is wrong, or a checking mode found
problems; 2 the command line is wrong.

## The configuration file

qtag reads `qtag.cfg` from the library's top folder if there is one (so a library can carry its own rules), else
`~/.config/qtag/qtag.cfg`, which is created with commented defaults on first run. `-c FILE` picks another. It is an INI
file; section and key names ignore case; `#` starts a comment.

A mistake in the file does not stop the window: qtag says what is wrong and offers **Quit** or **Continue**, carrying
on without the broken section. The batch modes stop with exit status 1. `qtag --test-only=CONFIG` shows how the file
was read.

### Tagging policy

```ini
[groups]
# Tags that only group others: a photo gets People/Jane Doe, never plain People.
People =
Animals =
Events =
Events/Holidays =
Places =

[synonyms]
# other name = the name written; anything under it moves along (Critters/Dogs -> Animals/Dogs)
Critters = Animals

[rewrite]
# typed tag = the tag stored instead; YYYY becomes the photo's year (left out if it has no date)
Events/Christmas = Events/Holidays/Christmas/YYYY
```

- **Groups.** Adding a group tag on its own is refused: typing `People` and Enter leaves `People/` in the box for you
  to finish. Photos that already carry a bare group tag keep it, drawn amber with a dashed border until you fix it.
- **Synonyms** apply to tags you add and rename to, not to the grid filter.
- **Rewrites** turn a typed tag, or anything under it, into another: `Events/Christmas/Morning` becomes
  `Events/Holidays/Christmas/2026/Morning`. The most specific rule wins. On a selection, the year comes from each
  photo's own date. Rewrites apply when a tag is added, not to tags already on photos.
- Order: synonyms, then rewrites, then the group check.
- `--no-policy` switches all of this off for one session.

### The naming pattern

```ini
[naming]
pattern = %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}
undated-string = undated
```

- **Tokens:** `%Y %m %d %H %M %S` as in strftime, plus `{serial}` (digits right after the date, such as a camera's
  number), `{slug}` (the rest of the name) and `{ext}`. Time tokens need separators (`%H:%M:%S`), so an undelimited
  `125331` is a serial, except in a known name: `YYYYMMDD-HHMMSS-screenshot.ext` (Ubuntu's screenshots) is
  read with its time.
- **Missing parts** drop out with their separator: `1979/1979-undated/197908-scan-01.jpg`, `undated/scan-01.jpg`.
- **Day folders** instead of month-day: `pattern = %Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}`.
- An **empty pattern** switches naming off: nothing is renamed, and imports keep their names in the library's top
  folder.
- The pattern also **reads names back**, so a name qtag wrote always reads back exactly; a name it cannot read is
  never renamed or moved. A **smart reader** handles names it did not write (in any other folder, the file name
  alone is read, and a dated photo moves to its date folder): the first number in the file name is a date only when it makes sense (year 1500 to 2200, a real month
  and day), then a separated time, then a serial. `IMG_20190511_125331.JPG` becomes
  `2019/0511/20190511-125331-img.jpg`.
- **Which date wins:** the Date field, else the EXIF date (or the sidecar's); a date in the path that agrees and is
  more precise is used; with none, the path's own date. A path date that disagrees is a conflict and is left alone. A
  typed date always wins.
- `ext-style = canonical` writes `.jpg`, `.mpg`, `.tif` in lower case.
- `slug-case = lower | upper | title | keep`. Case-only renames work on file systems that ignore case.
- `leave-alone = misc, scans/*` lists folders (or globs) never renamed, moved or converted.

### Formats

```ini
[naming]
preferred-format = jpg
allowed-formats = jpg, png
jpeg-quality = 92
heif-jpeg-quality = 97
always-convert = heic, avif
```

With `--convert` (or **Also convert stills** in Tools), stills not in `allowed-formats` are converted to
`preferred-format`. The default allows only `jpg`, so add `png` to keep PNGs. Converting to JPEG puts every XMP field
from the sidecar, and any EXIF, inside the file. Converting to PNG or TIFF is lossless, keeps transparency, and keeps
the sidecar. Originals and their sidecars go to the Trash. JPEGs are never converted (`jpg` must stay allowed), nor
are animated GIFs and WebPs, raw files or videos.

**HEIC and AVIF (iPhone and Android photos).** These are converted to JPEG whenever qtag files them: when you import
or drop them, and when Tools Check / Fix looks at a library that has them (no `--convert` needed). The JPEG keeps the
date taken, the GPS position, the camera details and the colour profile, is turned upright, and is saved at
`heif-jpeg-quality` (default 97: close to the original's look, but a file two or three times the size of the HEIC;
lower it to save space). The original is left alone when you copy, and goes to the Trash when you move. Importing the same HEIC
twice does not make a second copy. To keep them as they are instead, with their tags in a sidecar file, put this in
the config:

```ini
[naming]
always-convert =
```

Showing them needs the HEIF loader: `heif-gdk-pixbuf` (Debian, Ubuntu). A large HEIC takes a second or two to open at full size.

### Choosing which folders qtag opens

```ini
[places]
~/Photos/library =
/mnt/nas/photos =
```

One folder per line, with nothing after the `=`, in the order to try. The first that holds a photo or video is opened
when qtag is started without a folder (including from the menu). `~` is your home folder; a relative path is under it.
`[places]` is read only from `~/.config/qtag/qtag.cfg` or `-c FILE`, never from a library's own `qtag.cfg`.

## Files qtag keeps

| File | What it is |
|---|---|
| `LIBRARY/qtag-index.csv` | The index: one line per photo, `path,size,changed,date,rating,type,tag,...`; `type` is what the file really is (`jpg`, `png`, `mp4`, `-` for unknown), so checking extensions needs no file reads. A photo whose size and change time still match is not reopened at start-up; an index from before 1.5.0 is kept, and each line's type is filled in by the next scan. Plain CSV, safe to read; delete it to force a full re-read. |
| `~/.config/qtag/qtag.cfg` | The configuration (above). |
| `~/.local/state/qtag/state.ini` | Per library, the last photo and whether the grid was showing; for all libraries, the thumbnail size and the two date sync boxes. Not written with `-r` or `--no-state`. Honours `$XDG_STATE_HOME`. |
| `PHOTO.xmp` | The sidecar holding tags for videos, raw files and non-JPEG images, named the digiKam / exiftool way (`clip.mp4.xmp`). |

Where tags are stored: XMP `dc:subject`, with `lr:hierarchicalSubject` kept in step. The date is XMP
`photoshop:DateCreated` (the camera's EXIF date is never changed), the comment `dc:description`, the star `xmp:Rating`
(liked is 4, disliked is -1; 4 or 5 stars from another program count as liked, 1 to 3 are shown as neither and left
alone).

## Signals and quitting

SIGHUP, SIGINT and SIGTERM act like **Quit now**: the running operation finishes, the rest of the queue is dropped,
and what happens is printed to stdout. A second signal exits at once. Writes are atomic, so no photo is left half
written.

## Troubleshooting

- **A drop or drag does nothing:** run `QTAG_DND_DEBUG=1 qtag` from a terminal and watch stderr.
- **Rotate says it cannot:** install `libjpeg-turbo-progs` for `jpegtran`.
- **Videos show no picture:** install the GStreamer plugins listed in the [README](README.md#requirements).
- **WebP images do not show:** install `webp-pixbuf-loader`.
- **HEIC or AVIF photos do not show:** install `heif-gdk-pixbuf` (Debian, Ubuntu; `heif-pixbuf-loader` on Fedora).
- **Something looks wrong with names or the config:** `qtag --test-only=NAMES` and `--test-only=CONFIG` show what
  qtag worked out, without changing anything.

---

# Part 3: A tagging strategy

qtag lets you tag any way you like. This part describes one way that has held up on a library of over 50,000
photos: a century of family pictures, with travel, work and projects around the house mixed in. Take what suits you.

## The idea in brief

- **Every tag lives under a group.** A handful of top-level groups (People, Family, Places, Events, Animals, Things,
  Biz, Archive, TODO) hold everything else. The filter takes a whole group, so `Places` finds every photo with a place on it,
  and the right-hand panel folds each group away.
- **Go from general to specific.** `Places/US/CA/San Francisco`, not `San Francisco`. The levels cost nothing to
  type (Tab completes them, and the drop-down finds `francisco` anywhere in the tag), and they let you stop at whichever
  level you want when filtering.
- **Don't tag what qtag already knows.** The date is in the file and the folders, so years are not tags (with one
  exception, below). Likes are the star, not a `favourites` tag.
- **Tag what you know now; queue what you don't.** A `TODO` tag marks a photo to come back to, instead of stopping
  to research it.

## The groups

| Group | What goes under it | Examples |
|---|---|---|
| `People` | one tag per person, full name | `People/Jane Doe`, `People/Sam Moreno` |
| `Family` | each person's ID in your family tree (GEDCOM) | `Family/I0003`, `Family/I0017` |
| `Places` | where it was taken, country down to the spot | `Places/US/CA/San Francisco/Golden Gate Park`, `Places/Ireland/Clare/Doolin` |
| `Events` | what was happening, by kind and then which one | `Events/Weddings/Jane & Sam Doe`, `Events/Holidays/Christmas/1987` |
| `Animals` | kinds of animal; a pet by name under its kind | `Animals/Dogs/Rex`, `Animals/Bears` |
| `Things` | photos kept as a record of things | `Things/Inventory`, `Things/For Sale`, `Things/Tractors` |
| `Biz` | photos that belong to a business you run or work for | `Biz/Acme Hardware` |
| `Archive` | pictures kept for what is written on them, or for a while; not for looking at | `Archive/Checks`, `Archive/Receipts`, `Archive/Manuals` |
| `TODO` | work still to do on the photo | `TODO/Identify People`, `TODO/Fix Dates` |

Declare them as groups in the config file (see [Tagging policy](#tagging-policy)), so a bare `People` cannot creep
in. A starting config is at the end of this part.

## People and families

**People** get their full name, as you would say it: `People/Jane Doe`. First and last name keep two Janes apart, and
the drop-down finds her from either name. Use the name a woman was known by when the photo was taken if you like, but
pick one rule and keep it: one person, one tag. If you learn you have two tags for one person, right-click one and
**Edit** it to the other; qtag merges them across the library.

**Family** tags tie photos to your family tree. If you keep one in a genealogy program, it almost certainly uses
GEDCOM (most do, and all can export it), and every person in it has an ID such as `I0003`. Tag each relative's
photos with that ID under `Family`, alongside their name: `People/Jane Doe` and `Family/I0003`. Then:

- The ID never changes, though names do: a maiden name, a married name, a nickname, a misspelling fixed later.
- Two relatives with the same name are never confused.
- Your tree and your photos line up: type an ID from the tree into the filter to see that person's photos, and a
  script can gather each person's photos for a family book or a website.

Give the ID only to relatives who are in the tree; friends and others get just their `People` tag. In practice most
family photos carry both: the names you read, and the IDs that tie them to the tree.

**Faces you can't name** get `TODO/Identify People`, alongside whatever People and Event tags you do know. Later,
filter on it with a relative who knows, and fill in the names.

## Places

**The full path, country first.** `Places/<country>/<state or region>/<town>/<spot>`, as deep as you know:

- `Places/US/CA/San Francisco/Golden Gate Park`
- `Places/US/FL/Daytona Beach`
- `Places/Ireland/Clare/Doolin`

Use the postal abbreviation for a US state (`CA`, `FL`): it is short and unambiguous. For other countries use the
county or region people there would use. Stop at the town when the spot does not matter.

**A short tag for places you go to often.** Alongside the full path, give a place you photograph a lot its own tag
right under `Places`: `Places/Grandma's House`, `Places/The Lake Cabin`. It is quick to type, it settles on a number
key, and the filter finds it in one word. Some places (a family property, a favourite park) collect thousands of
photos this way.

**Tag places a day at a time.** In the grid, select the day's photos and add the place once: every photo gets it.

## Events

Events go `Events/<kind>/<which one>`:

| Kind | Which one | Examples |
|---|---|---|
| a one-off | its name | `Events/Weddings/Jane & Sam Doe`, `Events/Storms/Hurricane Andrew` |
| a project | the project | `Events/Construction/Barn`, `Events/Construction/Kitchen Remodel` |
| something yearly | the year | `Events/Birthdays/2011`, `Events/Holidays/Christmas/1987` |

**Holidays** are a group of their own (`Events/Holidays`), and are the one place a year belongs in a tag: "Christmas
1987" is how people remember them. Let a rewrite rule add the year for you, so you type `Events/Christmas` and qtag
stores `Events/Holidays/Christmas/1987`, from each photo's own date. Add rules for the other holidays you photograph.

**Building projects** are worth tagging as events. Before-and-after photos are nice, but the photos taken during the
work are the useful ones: where the pipes and wires went before the wall was closed, how the footings were laid.
`Events/Construction/Utilities` is a tag you will be glad of.

**Weather and disasters** (`Events/Storms`, `Events/Wind Damage`, `Events/Wildfires`) get their own kinds too. Those photos are records, for
insurance and for remembering what was lost.

## Animals and things

- **Animals:** the kind (`Animals/Cows`, `Animals/Bears`, `Animals/Deer`), and for a pet its name under its kind
  (`Animals/Dogs/Rex`). Wildlife seldom needs more than the kind.
- **Things** are photos taken to keep a record rather than a memory: `Things/Inventory` (for insurance),
  `Things/For Sale`, `Things/Tractors`, `Things/Art`, `Things/Site Surveys`. Name the category by what you will look
  for later.
- **Biz** holds photos that belong to a business: one tag per business, `Biz/Acme Hardware`. It keeps them apart from
  the family's, and makes it easy to hand a whole set over when the business needs them.

## Archive: pictures that are not for the album

A phone is also a notebook: a check photographed before it is mailed, a receipt, a serial number, a page of a manual.
Such pictures belong in the library, or they get lost, but nobody wants to meet them among the family's. Put them under
`Archive`, by what they are:

| Tag | What it is for |
|---|---|
| `Archive/Checks` | checks and other payments, until they are entered in the books |
| `Archive/Receipts` | receipts and bills |
| `Archive/Documents` | letters, deeds, certificates, medical papers |
| `Archive/Manuals` | manuals, labels, model and serial numbers |

- **One question decides:** would anybody ever leaf through it for its own sake? If not, it is `Archive`. A tractor for the
  insurance is `Things/Inventory`; the bill for the tractor is `Archive/Receipts`.
- **`Archive` wins.** Programs that show the library to other people leave these pictures out, whatever else is tagged on
  them. So do not put it on an old letter or certificate that the family should see: that is `Things/Documents`.
- **Tag them when you bring them in.** Without any tag, no program can tell a check from a picnic.
- **Clear it out.** Filter on `Archive/Checks` now and then, and delete what has served its purpose.

## TODO: a work queue in tags

Tags under `TODO` are not about the photo; they are notes to yourself.

| Tag | Means |
|---|---|
| `TODO/Identify People` | someone in it needs a name |
| `TODO/Identify Animals` | the same, for animals |
| `TODO/Fix Dates` | the date is missing or wrong |
| `TODO/Needs Review` | come back to it: tags to check, a better copy to find, a decision to make |

Add them freely while you tag quickly, then work through one at a time: type `TODO/Identify People` in the filter,
and remove the tag from each photo as you finish it. Watching the count fall is satisfying. Keep the list short and
the names fixed (one `TODO/Fix Dates`, not that plus `TODO/Fix Date`); `qtag --check` points out near misses.

## Dates

Dates are not tags. Fill in the **Date** box instead (approximate dates such as `~1950`, `195X` or `1950-1960` are
fine for old prints), and let **Check** file the photo into the right folder. A date you are unsure of gets
`TODO/Fix Dates`.

## A way to work

1. **Bring the photos in** with `qtag --import` or by dropping them on the window (see [Bringing photos in](#bringing-photos-in)).
   They land in folders by date.
2. **In the grid, a day at a time:** select the day's photos and add what they share: the place and the event.
3. **One photo at a time:** add the people and their Family IDs, anything particular to that photo. Press `p` to copy
   the previous photo's tags and take off what does not apply; the number keys hold your recent tags.
4. **Don't stop to look things up.** Add a `TODO` tag and move on.
5. **Later sessions:** filter on a `TODO` tag, or on **untagged**, and clear them down.
6. **Now and then,** run `qtag --check` to catch misspellings, a tag spelled two ways, or tags that slipped in with
   commas in them, and fix them with right-click **Edit**.

## A config to start from

```ini
[groups]
People =
Family =
Places =
Events =
Events/Holidays =
Animals =
Things =
Biz =
Archive =
TODO =

[synonyms]
Critters = Animals
Pets = Animals

[rewrite]
Events/Christmas = Events/Holidays/Christmas/YYYY
Events/Halloween = Events/Holidays/Halloween/YYYY
Events/Easter = Events/Holidays/Easter/YYYY
Events/Thanksgiving = Events/Holidays/Thanksgiving/YYYY
```
