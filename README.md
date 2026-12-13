# linux-explorer

[![Türkçe](https://img.shields.io/badge/T%C3%BCrk%C3%A7e-c62828?style=for-the-badge)](README.tr.md)

**Windows 7 Explorer and Control Panel for Linux**

This project recreates Windows 7 Explorer with Qt 6 and KDE Frameworks.
[libAeroQt](https://gitgud.io/atmk/libaero-qt) provides the Aero interface.
[KIO](https://invent.kde.org/frameworks/kio) handles file operations such as copying,
moving and sending files to the trash. Control Panel opens inside Explorer.
For the full desktop theme, use [AeroThemePlasma](https://github.com/aeroshell-desktop/aerothemeplasma).

## About this fork

<img src="docs/screenshots/computer.png" alt="The Computer window in this fork" width="820">

This fork changes linux-explorer to look more like Windows 7:

- The Computer window groups drives under Hard Disk Drives, Devices with
  Removable Storage, Portable Devices, Network Location and Other. Each heading
  folds its group when clicked.
- Tiles, headings and capacity bars have Windows 7's sizes and spacing.
- Drives get Windows 7's names, such as "Local Disk (sda2)".
- Sizes are written as Windows writes them, such as "0.98 TB" or
  "0 bytes free of 96.8 MB".
- The details pane shows the computer's Workgroup, Processor and Memory. For a
  selected drive it shows Space used, Space free, Total size and File system.
- The navigation pane shows Favorites (Home, Gallery, Desktop, Downloads, Recent Places),
  Libraries (Documents, Music, Pictures, Videos), Computer and Network.
- Win+E opens Computer by default. To start on Home, choose **Organize >
  Folder and search options > General** and enable **Open File Explorer to Home**.
- Home lists Quick access folders, favorite files and the last 25 local files
  opened in Explorer. Right-click a local file to add it to Favorites.
  The Privacy controls in Folder Options let you stop recording files or
  clear history while keeping favorites.
- Gallery shows pictures in the Pictures folder and its subfolders, newest
  modification first. Use **Manage folders** to include or remove sources
  without moving the pictures. Filter by month, type in the search box,
  or hold Ctrl and scroll to resize the thumbnails.
- Middle-click a parent folder in the address bar to open a tab. Drop files
  on a parent folder to use the usual copy, move and link actions.
  In a narrow window the first arrow lists hidden parent folders.
- When tabs overflow, use the arrow next to **+** to pick any open tab.
  Dragging a selection shows the grabbed item's icon and the number of files.
- **Copy to** and **Move to** offer open tabs, Quick access and a folder picker.
  These commands use KIO and support Undo.
- Back and Forward remember filters, selections and scroll positions for
  recent locations. Tabs also remember the month selected in Gallery.
  Going up one folder selects the folder you just left.
- Choose **Recently closed tabs** from File or the tab context menu to
  restore a specific tab with its history and filter. Each window remembers
  up to 25 closed tabs. **Clear closed tabs** forgets that window's list.
  Right-click a tab to close all tabs to its left or right.
- The address bar accepts quoted paths and paths relative to the current
  folder. On WSL, paste a Windows path or choose **Copy as Windows path**
  for a local file, folder or tab. Conversion uses `wslpath`.
- The search box understands Win7-style filters (`kind:image`, `ext:pdf`,
  `size:>10MB`, `date:week`) and remembers recent searches. **File Contents (scan)**
  searches readable text with kio-extras. **Index only** uses Baloo and can
  miss files outside its coverage. The local KRunner provider shares filename
  matches with Start and Run7 from Documents, Desktop and Downloads (3 or
  more characters, up to 12,000 entries or about 120 ms per folder, top 20).
- Details view has Date created and Date accessed columns, for sorting
  and grouping as well as showing.
- Properties has more tabs: Details (image dimensions, media tags and
  duration, document pages, from KFileMetaData), Customize for folders
  (a template and the folder's own icon), Security (the getfacl access
  list) and Previous Versions (snapper snapshots).
- Disk usage on a folder or drive shows where its space went, biggest
  first, with the capacity bar.
- Files changed in a git repository carry a small badge on their icon,
  orange for changed, green for staged, grey for untracked.
- A library can include folders beyond its XDG one, from its right-click
  menu or Library properties.
- Every Control Panel sidebar link now opens the real settings page,
  tool or dialog behind it.

[docs/windows7.md](docs/windows7.md) lists every change and its source.

The AUR package and the release binary below are upstream's, without these
changes. To get this fork, clone this repository and follow
[Building it yourself](#building-it-yourself).

## Offline files and nearby sharing

Right-click a remote file and choose **Online only > Keep offline**. Use
**File > Offline files** without a connection. Under **Available offline**,
refresh the read-only snapshot manually or free its local space. Save edits
elsewhere. Explorer never uploads them. Supported KIO URLs include WebDAV,
SMB, SFTP, FTP, Google Drive and OneDrive when their workers are installed.

Select local files and choose **Share with > Nearby sharing** to send them to
an online paired device. Install KDE Connect on both ends and use **Pair a
device** to open its pairing screen.

## Installing

On Arch or CachyOS it's on the AUR:

```bash
yay -S linux-explorer
```

If you'd rather not compile anything, grab the binary from the [Releases](https://github.com/actuallyaridan/linux-explorer/releases/latest) page. You still need Qt6, KF6 and libAeroQt installed for it to run.

```bash
chmod +x explorer-x86_64
sudo mv explorer-x86_64 /usr/local/bin/explorer
```

## Building it yourself

It's made on CachyOS, but any distro with Qt6, KF6 and libAeroQt should work.

```bash
sudo pacman -S qt6-base qt6-multimedia cmake kio kcoreaddons kwidgetsaddons kwindowsystem kio-extras libcups openssl zlib
cmake -B build
cmake --build build -j
./build/explorer
```

You'll also need libAeroQt. Build and install it from [libaero-qt](https://gitgud.io/atmk/libaero-qt) first.

### Optional dependencies

You don't need these, but some features won't work without them:

`kfilemetadata` for media and document details in Properties\
`baloo` for indexed file-contents search\
`snapper` for Previous Versions in Properties\
`git` for change badges on repository files\
`kio-extras` for searching subfolders and opening zip files like folders\
`kio-admin` for Open as Administrator\
`ark` for Compress to (ZIP, 7z, TAR and more options) and Send to > Compressed (zipped) folder\
`ffmpegthumbs` and `kdegraphics-thumbnailers` for video, PDF and RAW thumbnails\
`kdenetwork-filesharing` for browsing Samba shares\
`polkit` for uninstalling programs from the Control Panel\
`yay` for reinstalling AUR programs from the Control Panel\
`ufw` for the Control Panel's Firewall page

Everything except yay is in the official repos:

```bash
sudo pacman -S --needed kfilemetadata baloo snapper git kio-extras kio-admin ark ffmpegthumbs kdegraphics-thumbnailers kdenetwork-filesharing polkit ufw
```

## The Control Panel

Click **Open Control Panel** in Computer, type `Control Panel` into the address bar, or use the Control Panel entry in your Start menu.

Most pages show real info from your system. Linux Update checks for and installs updates with pacman, Programs and Features lists your programs and can uninstall them, and the Performance page has its own version of the Windows Experience Index. A few pages are still placeholders.

> [!NOTE]
> Linux Update and Programs and Features use pacman, so they only work on Arch-based distros for now.

If you don't want the Control Panel, go to **Organize > Folder and search options** and pick **Explorer only** under **Programs**. That turns it off and takes it out of the Start menu. You can also go the other way with **Control Panel only**.

## Making it your default file manager

When another app wants to show a file in its folder, it asks whichever file manager owns `org.freedesktop.FileManager1`. That's usually Dolphin. To give it to Explorer instead:

```bash
mkdir -p ~/.local/share/dbus-1/services && cp dbus/org.freedesktop.FileManager1.service ~/.local/share/dbus-1/services/
xdg-mime default linux-explorer.desktop inode/directory
```

## Keyboard shortcuts

| Key | What it does |
|-----|--------------|
| <kbd>Ctrl</kbd>+<kbd>L</kbd>, <kbd>Alt</kbd>+<kbd>D</kbd>, <kbd>F4</kbd> | Edit the address bar |
| <kbd>Ctrl</kbd>+<kbd>E</kbd>, <kbd>Ctrl</kbd>+<kbd>F</kbd>, <kbd>F3</kbd> | Jump to the search box |
| <kbd>Backspace</kbd>, <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Up</kbd> | Back / up one folder |
| <kbd>F2</kbd> / <kbd>F5</kbd> / <kbd>F11</kbd> | Rename / refresh / full screen |
| <kbd>F6</kbd> / <kbd>Shift</kbd>+<kbd>F6</kbd> | Move between panes |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>1</kbd>..<kbd>8</kbd> | Change the view, or <kbd>Ctrl</kbd>+scroll |
| <kbd>Alt</kbd>+<kbd>P</kbd> / <kbd>Alt</kbd>+<kbd>Enter</kbd> | Preview pane / properties |
| <kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>P</kbd> | Toggle the details pane |
| <kbd>Alt</kbd>+<kbd>Home</kbd> | Open Home |
| <kbd>Ctrl</kbd>+<kbd>Enter</kbd> in the address bar | Open a folder in a new tab or reveal a file in a new tab |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>K</kbd> | Duplicate the current tab |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>C</kbd> in the file list | Copy selected paths, or the current folder path if nothing is selected |
| <kbd>Esc</kbd> in the search box | Clear the filter or return from search results |

## Command line

```bash
explorer ~/Documents          # open a folder
explorer --select ~/a.txt     # open the folder with a.txt selected
explorer --control-panel      # open the Control Panel
```

## Why not just fork Dolphin?

The hard part of a file manager is everything under the hood: copying between drives, handling conflicts and permissions, the trash, undo. KDE's KIO already does all of that well, and it's what Dolphin uses too. So this project uses KIO directly and puts its effort into the Windows 7 look and feel instead. `src/model/FileOps.cpp` is basically a thin wrapper around KIO, and nothing in here reads or writes your files by itself.

## The rest of the WSL series

WSL here stands for Windows-alike Software for Linux. Check out the others too:

- [Linux Device Manager](https://github.com/actuallyaridan/linux-devmgmt)
- [Linux Minesweeper](https://github.com/actuallyaridan/linux-minesweeper)
