# Windows 7 visual audit

## Current Explorer layout

The screenshots and findings below describe an earlier build. The command bar
now offers Organize, Share with, New and New folder. Cut, Copy, Paste, Rename
and Delete remain in Organize and the context menus. The right side holds
Sort by, the view selector, Preview pane and Help. Details pane is available
under Organize → Layout. Computer also has a direct Open Control Panel command.

Back and Forward share the navigation row with the history dropdown. The
parent breadcrumb, Alt+Up and Go → Up one level take the place of the Up disc.
The four navigation groups use their themed icons and regular labels as in
the Win7Nux Computer screenshot. The tab strip, transitions and pin behaviour
are unchanged.

Explorer uses the configured XDG paths for special folders and prefers
`inode-directory` for plain folders. The initial icon may be replaced by a
custom icon or the folder-with-papers artwork once the background check
completes. Properties now prints a sub-kilobyte size just once.

## Original findings

A look at the current build with fresh eyes, screenshot by screenshot.
The captures in `screenshots/audit/` were rendered from this tree
(offscreen, so the title bar is black and there is no window decoration;
caption buttons and glass were judged from real desktop captures).
Each item names what is on screen now, what Windows 7 does, and where
the fix lives. Ordered by how visible the difference is, not by effort.

## P0 — the first things you see

### The command bar is a Windows 10/11 bar (audit-folder.png)

Cut, Copy, Paste, Rename, Share and Delete sit as icon-only buttons next
to New. Windows 7's Explorer has none of them there: its command bar is
Organize, New folder, Views and Share with — text buttons, flattened
into the glass strip, actions living in Organize and right-click. The
icons (grey edit-cut/edit-copy glyphs) are also the only monochrome KDE
icons in an otherwise Win7 window, so they stand out twice.

Fix: drop the icon row from `MainWindow::buildCommandBar` (the actions
stay in Organize and the context menu, where they already are), and let
New be the Win7 pair — New folder as its own text button beside the New
menu. Effort: small.

### Back/Forward/Up buttons (audit-folder.png)

Three circles in a row: two flat equal circles, then a blue "up" disc.
Windows 7 dropped the Up button entirely (Alt+Up, or the parent crumb),
its Back is one large glossy blue-gradient disc (~29px) with the smaller
Forward (~23px) overlapping its lower right, both fading to ghosts when
disabled. Ours reads as a browser toolbar, and the small blue diamond
between Forward and Up (the history dropdown) floats where nothing in
Win7 floats.

Fix: remove the Up disc from the nav bar (`buildNavigationBar`, the
`upButton` by `m_actUp`), restyle Back/Forward in `src/aero/buttons.cpp`
to the Win7 sizes/positions/gradients. Effort: small (removal), medium
(artwork).

### The details list speaks KIO, not Windows (audit-home.png)

Three tells in one view:

- The date column is headed **Date**, not Win7's **Date modified** —
  that string comes from KDirModel's header through our proxy.
- Dates print `12/7/26 6:01 PM` — two-digit year. Win7 prints
  `12/7/2026 6:01 PM`.
- Sizes print `1.1 MiB` / `511.0 KiB` (KIO's convertSize). Everywhere else
  in this app — Computer tiles, details pane — sizes already go through
  `Win7Format::byteSize` and read `0.98 TB`. The file list and the
  infotip are the last places still speaking MiB.

Fix all three in `Win7ColumnProxy::data/headerData`: header
"Date modified", date format from the locale short format with `yy`
widened to `yyyy`, Size display through `Win7Format` (sorting keeps
reading the source's sort role, so order is untouched). Effort: small.

### Folder icons: yellow in the list, blue everywhere else (audit-home.png, audit-properties.png)

Folders in the file list are Win7-yellow because the list asks KIO for
`inode-directory`. Almost everywhere else the code asks for `folder`,
which the theme resolves to Breeze's flat blue folder: the details pane's
48px icon, the Properties header icon, scanned subfolders in the
navigation pane, tab icons. One window, two folder colours.

Fix: one helper that asks for `{"inode-directory", "folder"}` in that
order (or set `inode-directory` as the fallback name), applied at the
eight `themeIcon({"folder"})` sites and the details pane. Effort: small.

Beside it: Desktop and Documents rows in the list show a generic white
page where Downloads/Music/Pictures correctly show their special-folder
icons. The XDG folders should take their places-model icons
(`user-desktop`, `folder-documents`, …) in the proxy's decoration role,
the way `Branding` already maps their names. Effort: small.

### Navigation pane group headers wear icons (audit-folder.png)

Favorites has a star, Libraries a little building, Computer a monitor,
Network a globe. In Windows 7 the four group headings are bold text and
nothing else — the icons are the give-away that this pane was restyled
from Dolphin's places panel. The headings are also regular weight;
Win7's are semibold.

Fix: drop the icons in `NavigationPane::addGroup` call sites and set the
header item's font bold. The tiny always-on pin glyphs on pinned rows go
with this: Win7's pane has no pins at all (ours are a Windows 10 import —
keep the behaviour, but draw them only on hover, as already done for
frequent rows). Effort: small.

### Properties tab bar overflows; AM/PM is broken (audit-properties.png)

Five tabs do not fit the fixed 362px dialog: "Previous Versions" is cut
to "Previ…" with a scroll arrow. And the Created line reads
`Thursday, December 10, 2026, 11:48:54 A` — `dateText` strips every `t`
from the locale time format to drop the time zone, which also destroys
the `tt` AM/PM marker.

Fix: widen the dialog (Win7's own Properties is ~400px inside the frame;
the tab strip needs ~390) or shorten the last tab's label, and build the
time format explicitly instead of deleting characters from the locale's.
Effort: small. Also `sizeText` prints "0 bytes (0 bytes)" under 1KB —
Win7 writes the plain figure once.

### Control Panel home: flat icons, wrong glyphs, a hole on the left (audit-controlpanel.png)

The category icons are Breeze's flat set — a grey padlock disc, outline
people, a speech bubble for Clock, Language and Region. Windows 7's are
glossy 48px illustrations, and Clock's is a clock. Two icons are also
semantically wrong whatever the set: Network and Internet is a blue
folder, Hardware and Sound a line-art printer.

The whole category block also starts ~180px in from the window edge —
the page scaffold seems to reserve the sidebar's width on the home page,
which has no sidebar. Win7 starts ~28px in.

Fix: audit `data/control/Categories.cpp` icon names against better theme
glyphs (`clock`/`preferences-system-time` for Clock, `network-workgroup`
for Network, …) as the cheap step; the real step is a small bundled set
of Win7-style 48px category icons in `win7ui.qrc`. And find where the
home scaffold takes its left margin. Effort: medium.

### Computer groups went Windows 11 (audit-computer.png)

The working tree's Computer page shows one "Devices and Drives (6)"
group. Windows 7 — and `docs/windows7.md` in this repo — groups Hard
Disk Drives, Devices with Removable Storage, Portable Devices, Network
Location and Other, each folding. The same pass dropped Uninstall or
change a program and Open Control Panel from the Computer command bar
(three buttons left where Win7 and the committed screenshot show five).

Fix: restore the Win7 sections in `ComputerView::buildSections` and the
two missing command buttons. Effort: medium (the section machinery is
still there).

## P1 — noticeable on a second look

- **Drive icons are washed-out grey slabs**, and not even consistent:
  places-model icons for Solid devices, `drive-harddisk` for the Windows
  drives, a third icon in the details pane. The system drive also carries
  a pencil emblem. Windows 7 uses one white-drive-with-label artwork for
  every hard disk. Bundle that one artwork (48px, plus optical/removable/
  network variants) in `win7ui.qrc` and use it for all of them in
  `ComputerModel`. Effort: medium.
- **Breadcrumb separators** are light single `›`. Win7's are bold `»`.
  One glyph change in the path bar. Effort: trivial.
- **Search box sits a few px higher** than the address bar and a touch
  shorter (audit-folder.png, compare the two boxes' baselines). Align
  heights and bottoms in the nav bar layout. Effort: trivial.
- **"This folder is empty." is black.** Win7 sets it in grey-blue,
  centred. The status label in `FileView::setStatusMessage` gets the
  colour. Effort: trivial.
- **A single tab always shows.** Always-show-tabs is on by default, so
  every window opens with the tab strip — the one part of the window
  Windows 7 visibly does not have. Defaulting it off (the strip appears
  with the second tab) keeps the feature and loses the tell; the tab
  itself also needs its bottom edge to merge into the command bar glass
  instead of floating as a white card. Effort: small.
- **Details pane icon** is the blue folder problem above; its 48px/53px
  geometry already matches the measured Win7 pane.
- **Column separators** in the details header are missing — Win7 draws a
  faint vertical rule between header sections. Aero's listview styling
  may already have a hook; check `src/aero/listview.cpp`. Effort: small.

## P2 — the frame around the window (mostly not this repo)

- **Caption buttons**: close is filled red even unhovered, and all three
  are boxed glyphs. Win7's are borderless, close is the wide one (45px)
  and red only on hover. That is the SMOD decoration's artwork
  (Win7Nux side), not Explorer's — worth fixing there so every window
  agrees.
- **Scrollbars** are the desktop's native thin ones (the app strips
  AeroQt's scrollbar rules on purpose). Win7's are 17px, pale, with arrow
  buttons. Real custom scrollbar painting is the biggest remaining
  surface and the least urgent.
- **Glass tint**: the caption glass follows the wallpaper through SMOD,
  which is right; a Personalization glass-colour picker that drives the
  decoration tint would close the loop Win7 had (aero glass colour in
  Personalization). Desktop-side again.
- **Desktop and tray** (AeroThemePlasma/Win7Nux, for completeness): flat
  blue wallpaper instead of Win7's Img0 aurora, and coloured KDE tray
  icons where Win7's tray is monochrome glyphs.

## Resolved since this audit

Items 3, 5, 6 and the P1 list were fixed after the audit (the audit
screenshots in `screenshots/audit/` are post-fix re-renders):

- **3 — list formats.** Header now "Date modified", years four digits,
  sizes through `Win7Format` in the list, infotip, tiles, preview pane
  and the progress dialog (`DirectoryModel`, `FileView`, `PreviewPane`,
  `FileProgressDialog`).
- **5 — navigation pane.** Group headings lost their icons and gained
  bold text; pin glyphs draw on hover only, pinned rows included.
- **6 — Properties.** Dialog widened to 424px: all five tabs fit and the
  Created line no longer clips its AM/PM. A zero size reads "0 bytes"
  once. (The blue folder in the Properties header of the audit capture
  is an offscreen artifact — with no KDE platform theme loading, Qt
  resolves icons from Breeze while KIO's own loader reads the Windows 7
  Aero theme from kdeglobals; on the real desktop both are the yellow
  folder, as the committed Computer screenshot shows.)
- **P1 — drive icons** now come from one artwork per kind in
  `ComputerModel` (hard disk, flagged system drive, optical), replacing
  the per-device places icons.
- **P1 — breadcrumb** separators are the double chevron » (two
  overlapping arrow pixmaps in `setCrumbTrail`).
- **P1 — search box** is vertically centred with the address bar
  (`AlignVCenter` on the nav row), so the two fields share a baseline.
- **P1 — empty-folder line** is set in the muted palette colour.
- **P1 — tabs** briefly defaulted to hidden with one tab; reverted the
  same day at the user's request — Always show tabs is on by default
  again (Folder Options → View), so the strip is back with one folder.
- **P1 — details pane** folder icon now asks for `inode-directory`
  first, matching the list's folder where the theme provides one.

One P1 item was dropped on re-checking: **column separators**. The
header stylesheet in `src/aero/listview.cpp` already records that Win7
headers have no dividers — the absence in the captures is measured, not
an oversight.

## Already right, briefly

The Computer tiles' geometry, the details pane's 53px layout, the
capacity bars, the yellow notification bar (its close glyph was the red
box in the committed screenshot; the working tree already draws a plain
×), the nav pane's selected-row highlight, and the command bar's glass
strip all measure where Windows 7 puts them. The gaps above are art and
strings, not layout — which is why most of them are small fixes.
