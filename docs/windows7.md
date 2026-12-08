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

## Win+E

- Win+E opens Explorer on the Computer page, as on Windows 7.
- The desktop entry has `X-KDE-Shortcuts=Meta+E`. A copy is installed in
  `share/kglobalaccel`, where Plasma reads launch shortcuts.
- If Dolphin also has Meta+E, turn off Dolphin's shortcut in System Settings,
  under Shortcuts.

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
- **[SU605733]** Super User question 605733. Its title names the Portable
  Devices group:
  https://superuser.com/questions/605733/how-do-i-eject-the-media-devices-or-phones-that-are-group-under-the-portable-dev
