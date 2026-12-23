# Folio 3D Thumbnail (Unofficial)

An unofficial Arch Linux companion package maintained by danklab for
[Folio](https://github.com/omacom/folio). Select a local STL or 3MF file
in columns (Ctrl+1) and drag the model in the details pane. Scroll to zoom
and double-click to reset. The camera keeps its angle and zoom as you
step through revisions. Each object is fitted independently.

<p align="center">
  <img src="docs/folio-3d-preview.gif" width="420" alt="Rotating a 3MF model in the Folio file manager’s preview pane">
</p>

## Install on Omarchy x86_64

Start with the official Folio package installed. Build the package as your regular user.

```sh
sudo pacman -S --needed base-devel cmake git
git clone https://github.com/DankLab/folio-3d-thumbnail.git
cd folio-3d-thumbnail
makepkg --cleanbuild --syncdeps --install
folio-3d
```

The package installs a separate executable and desktop entry. It leaves
the system file chooser and stock Folio intact. To select the new app for
folders, run

```sh
xdg-mime default danklab-folio-3d.desktop inode/directory
```

To restore the original folder handler, run

```sh
xdg-mime default folio.desktop inode/directory
```

The optional Swedish launcher `launch-local` falls back to stock Folio on a
failed startup probe and checks installed package versions after pacman
changes. It requires notify-send for notifications. Use it as the target
of a custom shortcut if desired. The package does not edit user settings.

## Build and test

```sh
makepkg --verifysource
makepkg --cleanbuild --force
ctest --test-dir src/build -R '^test_mesh$' --output-on-failure
QT_QPA_PLATFORM=offscreen src/build/test_ui folioCheckBoxAndCheckedMenuItemsWorkConsistently columnsPreviewColumnDragSelect
```

The PKGBUILD pins an upstream commit and archive SHA-256. The build applies
the patch and runs the mesh and selected UI tests before packaging. The
tests use generated fixtures. No printer or GPU is required.

## Updates and removal

Pacman tracks the installed package locally. A system upgrade does not
fetch new versions of this package. For an upstream release, review the
new tag and commit, update the version, commit and archive checksum in
PKGBUILD, then recheck the patch and rebuild. For a packaging-only change
increase pkgrel. Test before installing with `sudo pacman -U ./PACKAGE_FILE`.
Keep the previous package file for rollback. To remove, restore stock
folder and keyboard defaults, then run `sudo pacman -R folio-3d-thumbnail`.

## Reader isolation (0.8.7-2)

The Linux x86_64 build starts a fresh `folio-3d-reader` process for each
model. Folio passes a read-only regular file as standard input, with no
model path or inherited environment. Direct symbolic links are skipped.
Before parsing, the reader closes other descriptors except its output pipe
and installs a libseccomp allowlist. It cannot open more files, create
network sockets or launch programs. It checks that opens and sockets are
denied on each run. Isolation failure disables the model preview.

The worker has a 512 MiB virtual address limit and five seconds of CPU
time. The parent sets a ten-second worker deadline, checks the output
length and validates every coordinate before rendering. Tests cover a
missing reader, invalid output and symlinks. The build requires libseccomp.

This boundary covers the STL and 3MF parser. Folio itself, its ordinary
file operations, external plugins and applications opened by the user
are outside this boundary. The details pane skips Folio's secondary
description pass for model files, so some metadata may be unavailable.
Restart running Folio 3D windows after an upgrade.

## Limits

Only the column preview is changed. The 3MF reader uses raw geometry from
the first mesh-bearing model document. Assembly transforms, materials and
plate layouts are ignored. Input is limited to 64 MiB per file, 96 MiB of XML
per archive and 500,000 triangles, with a work limit per rendered frame.
Use a slicer to confirm dimensions and placement before printing.

## Feedback

[Open an issue](https://github.com/DankLab/folio-3d-thumbnail/issues) with your Folio version, file format and steps to reproduce the problem. Please share only models you have permission to publish.

## License

MIT. Upstream Folio copyright David Heinemeier Hansson. Local changes by
danklab. This project is independent of Folio and Omarchy.

## Maintaining the preview

- Edit `reader.cpp` for parsing and isolation, `geometry.h` for the shared data format,
  and `mesh.cpp` and `mesh.h` for process supervision, rendering and camera behavior.
- Add regression cases to `test_mesh.cpp`. The tests generate their own inputs.
- Keep `folio-3d.patch` limited to Folio integration. The build rejects fuzzy
  matches so an upstream change is visible during the build.
- After reviewing source changes, refresh the corresponding SHA-256 values
  in `PKGBUILD` with `sha256sum`. Keep the upstream archive checksum pinned.
- The package name changed from `folio-3d-thubnail` to `folio-3d-thumbnail`.
  Pacman should replace the old companion package. Keep the official
  `folio` package installed.
