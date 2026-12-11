# How this fork matches Windows 7

This fork changes the Computer window, the details pane and the navigation pane
so that they look like Windows 7's. This page lists each change with its source.
Pixel sizes were measured on the 96 DPI Windows 7 screenshots listed under
[Sources](#sources). This repository contains no Windows images.

## Computer window

### Groups

- Drives are grouped in this order: **Hard Disk Drives**, **Devices with
  Removable Storage**, **Network Location**, **Other** [GM][DUM].
- Phones and media players go under **Portable Devices** [SU605733].
  - None of the sources here show where that group sits among the others.
    This fork puts it after removable storage.
- Each heading shows its count, as in "Hard Disk Drives (2)". A group with
  nothing in it is not shown [FX][GM].

### Headings

- A heading has three parts [FX]:
  - a 6×6 triangle in #262626, placed 14 px left of the title;
  - the 11 pt title;
  - a #E2E2E2 rule that starts 7 px after the title.
- Clicking a heading folds its group. The triangle then becomes an outline
  that points right.
- Heading spacing [FX]:
  - The triangle is 10 px from the left edge of the pane.
  - The capitals of the first title are 14 px below the top of the pane.
  - A title's capitals are 21 px above its first tile.
  - A title's capitals are 11 px below the last tile of the group above.

### Tiles

- A tile is 250×52 px on a 254×56 px grid. Tiles start 5 px right of the
  heading's triangle [FX][GM].
- Inside a tile [FX][GM]:
  - The 48 px icon is 4 px in from the left.
  - The text starts 53 px right of the icon's left edge.
  - The name's capitals are 5 px below the top of the tile.
  - The 189×13 capacity bar is 5 px below the name's capitals.
  - The capitals of "X free of Y" are 4 px below the bar.

### Drive names

- A drive is named by its volume label. A drive with no label is named
  "Local Disk" or "Removable Disk" [FX][GM].
- After the name comes the device node, in place of the Windows drive letter:
  "Local Disk (sda2)".
- An optical drive is named by the kind of drive, followed by the disc's label
  if it has one, as in "CD Drive (K:) U3 System". This fork writes
  "DVD RW Drive (sr0)" or "CD Drive (sr0) LABEL" [GM].

### Sizes

- Sizes are written the way Windows writes them [SBS]:
  - binary units, named KB, MB, GB and TB;
  - three significant digits, with the extra digits dropped, not rounded;
  - "bytes" below 1 KB.
- Microsoft's table, which `Win7Format::byteSize` reproduces [SBS]:

  | Bytes | Text |
  | --- | --- |
  | 532 | 532 bytes |
  | 1340 | 1.30 KB |
  | 23506 | 22.9 KB |
  | 2400016 | 2.28 MB |
  | 2400000000 | 2.23 GB |

- A figure that would need four digits moves up a unit. A 1006.9 GiB disk is
  written "0.98 TB".

### Tile contents

- A disc shows its figures and its filesystem, with no bar: "0 bytes free of
  6.31 MB" over "CDFS" [GM].
- A drive with no figures, such as an empty DVD drive, shows only its name
  [DCT].
- Network locations [GM]:
  - A mounted network share is listed like a drive.
  - A location saved as a place is listed as a "File folder". This fork does
    not ask the server for that location's figures.
- The bar turns red when the drive is almost full [DUM]. This fork keeps
  upstream's limit: red at 90% used.

## Details pane

- The pane is 53 px tall. Its 48 px icon is 16 px in from the left, and the
  name is 13 px after the icon.
- With nothing selected in the Computer window, the pane shows the computer's
  name and then these pairs [FX]:
  - **Workgroup** over **Processor**;
  - **Memory**.
- Where the values come from:
  - **Workgroup** is the `workgroup` in the `[global]` section of Samba's
    `smb.conf`. Without one it is WORKGROUP.
  - **Memory** is the installed memory, as on Windows ("4.00 GB" [FX]). This
    fork adds up the online memory blocks, which unlike MemTotal include the
    memory that the firmware and the kernel keep.
- A selected drive shows its name over its type, then these pairs
  [PW][DCT]:
  - **Space used** (a 133×13 bar) over **Space free**;
  - **Total size** over **File system**.
- Windows' last pair, BitLocker status, has nothing to stand for here, so it is
  left out.
- Layout [PW][FX]:
  - The name is black.
  - The type and the labels are #5A6779, with the labels right-aligned.
  - The values are #1E395B, in columns 133 px wide.
  - A label ends 6 px before its value.
  - The next label starts 5 px after a value column.
  - Rows are 18 px apart.

## Navigation pane

- The pane shows four groups [FX][DCT]:
  - **Favorites**: Desktop, Downloads, Recent Places;
  - **Libraries**: Documents, Music, Pictures, Videos;
  - **Computer**: the drives, then the network locations;
  - **Network**.
- KDE's Trash, Recent Files, Modified Today and Modified Yesterday places are
  not shown under Favorites. On Windows 7 the Recycle Bin is on the desktop.
- KDE's Recent Locations place is shown as Recent Places.
- The four libraries are always shown when their folders exist, whether or not
  they are bookmarked. A library hidden in the places panel stays hidden.
- KIO bookmarks the standard folders only when it first writes the places file
  (`user-places.xbel`), and only those that exist then. A Downloads folder made
  later, by a browser for instance, is never bookmarked, so Favorites would lack
  it. Explorer bookmarks the desktop and downloads folders itself the first
  time it finds them missing, after the desktop as in Windows 7. It does this
  once per folder, remembered in `DefaultFavoritesAdded`, so a folder unpinned
  afterwards stays off. The folders themselves come from xdg-user-dirs, which a
  Plasma session runs at login; without it the libraries are not there either.
- Windows 7 has no frequent folders. This fork adds the Quick access list from
  Windows 10 and 11 to Favorites, drawn in the Windows 7 style [FEW][QA3932110]:
  - Pinned folders come first. They are the places from the places panel, so
    file dialogs show them too. Each has a pin on the right of its row.
  - The folders used most come next, at most ten. Staying in a folder for three
    seconds counts as a use, and so does opening a file from it. Each use adds 1
    to the folder's score, and a score halves every week. A folder shows once its
    score reaches about 2, for example after two uses this week.
  - The pin on a row pins or unpins it. It is upright on a pinned folder, and on a
    frequent folder it shows tilted while the pointer is over the row. The pin
    is drawn like Windows 7's jump list pin.
  - The right-click menu has Pin to Favorites, Unpin from Favorites and Remove
    from Favorites. A removed folder stays off the list until the history is
    cleared.
  - The Favorites heading menu has Add current location to Favorites (as on
    Windows 7), Show frequently used folders and Clear frequently used folders.
    Folders dropped on the heading are pinned.
  - Folder Options, General, has a Privacy group like Windows 10's: Show frequently used folders in
    Favorites, and Clear File Explorer history [QA4167519][GH].
  - The list is saved in `~/.local/share/explorer/explorer/frequent-folders.json`.

## Tabs

The tab row sits on the glass above the address bar. With the SMOD decoration,
a window-class exception matching `(^| )explorer$` can hide the title bar and
inner border. Explorer then places the window buttons beside the tabs.

- Ctrl+T opens a new tab on the Computer page and switches to it [TR][W11IO].
- Ctrl+W or Ctrl+F4 closes the tab [TR][SOK]. Closing the last tab closes the
  window. Ctrl+Shift+T reopens the last closed tab. Windows does not have this
  key; Dolphin and browsers do.
- Ctrl+Tab and Ctrl+Page Down go to the next tab, and Ctrl+Shift+Tab and Ctrl+Page Up go
  to the previous one. Ctrl+1 to Ctrl+8 go to that tab, and Ctrl+9 goes to the last
  [TR][SOK].
- Middle-clicking a folder, in the list or in the navigation pane, opens it in a
  tab in the background. So does Open in new tab. Windows 11 also does not
  switch to the new tab [TC4437649][SOK][GR]. Holding Shift while
  middle-clicking opens the tab in front, as in browsers.
- Middle-clicking a tab closes it. Tabs can be dragged to reorder them [GR].
- Dragging a tab along the row reorders it where it lies, without it ever
  coming away. Dragging it out of the row in any direction — up, down or
  past either end — tears it off at once, open tab or not: only the tab
  travels, a picture of the
  tab itself — icon, name and close cross — under the pointer, as a
  browser tab does, and no window is made for it on the way; its state
  rides in the drag. Dropped on another window's tab row it joins that
  window at the marked place, ghost tab and all; dropped back on its own
  row it lands where it was released; dropped anywhere else it opens
  there as a window of its own, at the place it was let go with the
  grabbed point of the tab back under the pointer (set before mapping
  on X11; on Wayland, where clients cannot place themselves and a
  drag's own cursor position is only relative to the window it started
  from — and stops following once the pointer leaves that window — the
  pointer's global place and the window's own corner are asked of KWin
  by script, before the drag and a moment after the button comes up,
  and the new window is moved there by a KWin script just after it
  maps); Esc during the drag puts it back where it was taken from.
  Tabs the drag lays aside glide into their new places, a tab coming
  in grows into its slot, the drop ghost slides to where it would
  land, and a window opened by a drop fades in — all over about a
  tenth of a second, with nothing in motion at rest.
  (Dropping it on a window's body does nothing, as in Windows 11: the row
  is the target.) A window's only tab travels the same way when pulled
  out of the row — its window closes behind it as the tab picture travels,
  and dropping it back over that window brings the window back. Dragged
  sideways it has nowhere to reorder to and stays put; the window is
  moved by its glass and grips instead.
- Middle-dragging a grip moves the window: the tab strip's empty glass and
  the navigation and command bars' empty ground answer a middle press with
  a window move, as a title bar would, while buttons and fields on those
  bars keep their own middle click.
  - Under Wayland a window cannot place itself. The drag carries the window
    (xdg-toplevel-drag), through the drag data Qt reads for QMainWindow's
    dock widgets. KWin places a window carried this way by its frame,
    decoration included, so the point given to it is moved by the decoration's
    size. The default is SMOD's; two drops that agree measure the decoration in
    use and keep it.
  - Under X11 the window is put under the pointer and handed to the window
    manager's move.
- The tab menu has New tab, Duplicate tab, Move tab to new window, Close tab,
  Close other tabs, Close tabs to the right and Reopen closed tab.
- Merging two windows takes no drag either: a tab's menu has Move tab to
  another window, listing each open window by its folder, and the empty
  part of the strip's menu has Merge another window into this one. Both
  keep each tab's history, selection and scroll, and bring the moved tab
  forward in the window it lands in. A tab dragged over another window
  raises it after a short rest, the strip shows a translucent tab wearing
  the dragged tab's own name where it would land, breathing gently, and
  letting go on the tab row puts the tabs at the marked place. A merge
  that lands flashes its new tabs, so the result is seen rather than
  inferred; it makes no sound.
- Double-clicking the empty part of the row opens a new tab, as in Internet
  Explorer.
- Files dragged onto a tab switch to it after a moment. Dropped on a tab, they
  go to that tab's folder.
- Each tab keeps its own Back and Forward history, selection and scroll position.
- A folder another program asks for is shown in a tab that already has it open. Folder
  Options, View, has two settings:
  - Always show tabs: on by default. When it is off, the row shows only
    when there is more than one tab, so one folder looks as it does on Windows 7.
  - Open folders from other programs in a new tab: off by default. When it is
    on, such a folder opens as a new tab in the window used last.
- Tabs are drawn by the program itself, using the colours of Windows 7's tabs: the
  resting tabs are partly see-through over the glass, the hovered tab is blue,
  and the close button turns red when the pointer is on it.

## Restore previous folder windows at logon

Windows 7 has this in Folder Options, View, off by default, and so does
Explorer here. With it on, the folder windows open when the session ends come
back at the next logon, each with its tabs and its size. The position comes back
only under X11, Wayland not letting a window place itself.

- While the setting is on, Explorer keeps an autostart entry,
  `~/.config/autostart/linux-explorer-restore.desktop`, which runs
  `explorer --restore` at logon. Turning the setting off removes the entry and
  what was saved. If an Explorer is already running then, it is asked over D-Bus
  to open the windows.
- The windows are kept in `~/.local/share/explorer/explorer/session.json`,
  written a second after a change. A search window comes back as the folder that
  was searched. An elevated window comes back as the plain folder, so logon
  never asks for a password. A folder that has been deleted or unmounted since
  is left out.
- A Plasma logout closes every window before it ends the session, which looks
  just like the user closing them. So a closed window leaves the file only once
  the process has outlived it by 15 seconds, and after its last window closes
  the process stays that long before quitting. The end of the session takes the
  process with it before then. Closing a tab, opening a window or going to
  another folder is something the user did, and is written at once.
- What a login leaves open waits for the next login's restore, however often
  Explorer is started in between. A login is told from the one before by the
  boot, logind's session and when the display server made its socket.

## Win+E

- Win+E opens Explorer on the Computer page, as on Windows 7.
- The desktop entry has `X-KDE-Shortcuts=Meta+E`. A copy is installed in
  `share/kglobalaccel`, where Plasma reads launch shortcuts.
- If Dolphin also has Meta+E, turn off Dolphin's shortcut in System Settings,
  under Shortcuts.

## Folders other programs open

- Programs ask the desktop's file manager to show a folder or a file over
  D-Bus, as `org.freedesktop.FileManager1`. "Open containing folder" in
  notifications and browsers works this way.
- Explorer installs a D-Bus service for that name,
  `share/dbus-1/services/io.github.actuallyaridan.LinuxExplorer.FileManager1.service`.
  With nothing running, the bus starts `explorer --daemon`, which opens no
  window of its own. The request then arrives and opens the window. If no
  request opens anything, the process quits after 15 seconds.
- `/usr/local/share` comes before `/usr/share` on the bus's search path. So
  Explorer installed into `/usr/local` is the one the bus starts, even when
  Dolphin is installed too.
- A running Explorer that finds the name held, for example by Dolphin's
  `--daemon`, takes it over as soon as that program quits.

## Search filters and the index

The search box accepts Win7's filter words anywhere in the text, matched
against the listing either as you type or over the search results:

- `kind:image`, `kind:audio`, `kind:video`, `kind:document`, `kind:folder`
- `ext:pdf` (the dot is optional)
- `size:>10MB`, `size:<1KB`, `size:=100MB` (KB/MB/GB/TB are binary, as everywhere here)
- `date:today`, `date:yesterday`, `date:week`, `date:month`, `date:year`, `date:14d`

The remaining words are the term the worker searches for. Searches are
remembered and offered by the search box's completer. With Folder Options'
contents search on and Baloo installed, the search goes to the Baloo index
(`baloosearch:///?query=...`, verified against the worker) instead of
walking the tree file by file; the folder scope is narrowed back over the
indexed results. Without Baloo it falls back to the filenamesearch worker
reading contents itself, as before.

## Date created and Date accessed columns

KDirModel stops at seven columns, so the two extra date columns are
synthesised by a pass-through proxy below the column proxy, answering from
each item's times. They join the header menu, the Sort by menu and Group
by like the other columns, and the infotip lists all three dates.

## Properties: Details, Customize, Security, Previous Versions

Four tabs past Win7's General, each with its Linux meaning:

- **Details** — KFileMetaData's extractors: image dimensions and camera
  data, media title/artist/album/duration/bit rate, document page and
  word counts. Read on a worker thread; without KFileMetaData the tab
  shows the image size alone and says so.
- **Customize** (folders) — a template (General, Documents, Music,
  Pictures, Videos) that sets the folder's remembered view mode, and the
  folder's own icon, written to its `.directory` `Icon=` key and honoured
  by Explorer itself.
- **Security** — the access list as `getfacl` prints it, read-only.
- **Previous Versions** — snapper snapshots of the item from every snapper
  config, restored over the current version through KIO. Without snapper
  the tab says there are none to show.

## Disk usage

Disk usage on a folder's background menu, a single folder, or a drive in
Computer opens a scan of the whole subtree: every folder with its total,
every file where it lives, biggest first, each row's share drawn as the
capacity bar. The walk runs off the UI thread and stops when the dialog
closes; double-clicking an entry opens it.

## Git badges

In a git repository, changed files carry a dot on their icon — orange for
working-tree changes, green for staged, hollow grey for untracked — and a
folder badges when anything under it has changed. The state comes from
`git status --porcelain` for the folder being listed; without git or a
repository, nothing shows.

## Libraries with included folders

A library is no longer only its XDG folder. Include a folder... on a
library's right-click menu, or Library properties..., adds folders that
then sit under the library in the navigation pane, the XDG folder first
and fixed as the default save location. The inclusions are kept in
Settings under Libraries, keyed by library id.

## Control Panel links all land somewhere

The sidebar links that used to be drawn but did nothing now open the real
thing: update settings, indexing options (Baloo), power and screen-lock
settings (Power Devil), remote desktop (KRDP), firewall rules in a
terminal (ufw), disk cleanup (paccache and the package cache), font and
keyboard settings, proxy settings, and snapshot restore from a file's
Previous Versions. Links with no Linux equivalent at all (HomeGroup,
Parental Controls) were removed rather than left pointing at nothing.

## Sources

- **[FX]** Windows 7 Computer window, with groups, tiles, navigation pane, and
  details pane showing Workgroup, Processor and Memory:
  https://i.stack.imgur.com/Fxmus.png
- **[GM]** Windows 7 Computer window with removable drives, discs, network
  locations and the Other group, from Gil's Method:
  https://gilsmethod.com/wp-content/uploads/2010/09/mapnetworkdriveswindows7d.png
- **[PW]** Windows 7 details pane for a drive, from MiniTool Partition Wizard:
  https://www.partitionwizard.com/images/uploads/articles/2021/03/how-to-check-hard-drive-space-win7/how-to-check-hard-drive-space-win7-2.png
- **[DCT]** Windows 7 Computer window with an empty DVD drive and a drive's
  details pane, from Dave's Computer Tips:
  https://davescomputertips.com/wp-content/uploads/2011/08/computer_after.png
- **[SBS]** Microsoft, StrFormatByteSizeW:
  https://learn.microsoft.com/en-us/windows/win32/api/shlwapi/nf-shlwapi-strformatbytesizew
- **[DUM]** Dummies, "How to Use Windows 7's Computer Window":
  https://www.dummies.com/article/technology/computers/operating-systems/windows/windows-10/how-use-windows-7s-computer-window-195215/
- **[FEW]** Microsoft Support, "File Explorer in Windows":
  https://support.microsoft.com/en-us/windows/experience/fileexplorer/file-explorer-in-windows
- **[QA3932110]** Microsoft Q&A, "Why do multiple folders sometimes get added as
  pinned folders in Quick access": Quick access also lists the folders opened
  often:
  https://learn.microsoft.com/en-us/answers/questions/3932110/why-do-multiple-folders-sometimes-get-added-as-pin
- **[QA4167519]** Microsoft Q&A, "How to stop folders from automatically adding
  into Quick access", which covers Folder Options, Privacy and Clear:
  https://learn.microsoft.com/en-us/answers/questions/4167519/how-to-stop-folders-from-automatically-adding-into
- **[GH]** gHacks, "Stop Quick Access Adding Folders in Windows 10/11":
  https://www.ghacks.net/2022/02/28/how-to-block-quick-access-from-displaying-folders-and-files-dynamically-in-windows-10-and-11/
- **[TC4437649]** Microsoft Community Hub, "File explorer open tabs behaviour":
  Open in new tab and middle click open the tab in the background, by design:
  https://techcommunity.microsoft.com/discussions/windows11/file-explorer-open-tabs-behaviour/4437649
- **[TR]** TechRadar, "How to use File Explorer's new tabs in Windows 11's new
  update":
  https://www.techradar.com/how-to/how-to-use-file-explorers-new-tabs-in-windows-11s-new-update
- **[SOK]** SoftwareOK, "Which keyboard shortcuts work with File Explorer tabs":
  https://www.softwareok.com/quick-faq/windows-11/which-keyboard-shortcuts-work-with-file-explorer-tabs/
- **[GR]** Geek Rewind, "How to Open Folders in New Tabs in Windows 11 File
  Explorer":
  https://geekrewind.com/how-to-open-folders-in-new-tabs-in-windows-11-file-explorer/
- **[W11IO]** Windows 11 Field Guide, "File Explorer Tabs Windows 11":
  https://windows11.io/file-explorer-tabs-windows-11/
- **[SU605733]** Super User question 605733. Its title names the Portable
  Devices group:
  https://superuser.com/questions/605733/how-do-i-eject-the-media-devices-or-phones-that-are-group-under-the-portable-dev
