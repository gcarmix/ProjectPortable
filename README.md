# ProjectPortable

**A free, portable alternative to Microsoft Project for Windows, macOS and Linux.** One file, nothing to install, and project files that several people can edit at the same time from a shared folder.

![Gantt chart of the example project](docs/images/gantt.png)

[Download](../../releases) · [User guide](docs/user-guide.md) · [Build from source](#build-from-source)

## Features

- **Windows, macOS and Linux**: the same program and the same project files everywhere.
- **Clear interface**: a tabbed toolbar, a task grid and a Gantt chart you can edit with the mouse.
- **Full scheduling**: all four link types with delays, constraints, deadlines, milestones, critical path, manual or automatic tasks.
- **WBS editor**: build and rearrange the work breakdown structure as a diagram.
- **Resources**: people, materials and costs, with rates, days off and a load chart that shows overbooking.
- **Planned and effective work**: a work log keeps the hours really spent apart from the plan.
- **Costs**: budget, planned, effective and forecast cost, earned value, CPI and SPI.
- **Status with a reason**: see which tasks are late, behind the baseline or missing their deadline, and why.
- **Calendars**: working hours, holidays and days off, also repeated every year.
- **Safe sharing**: changes saved by different people are merged field by field, and everybody sees them within seconds. No server needed.
- **Open to other programs**: imports and exports Microsoft Project XML, exports to Excel, PDF and CSV. Project files are plain JSON.

## Screenshots

| WBS editor | Resources |
|---|---|
| ![WBS editor](docs/images/wbs.png) | ![Resource list and load chart](docs/images/resources.png) |
| **Work** | **Cost** |
| ![Planned and effective work](docs/images/work.png) | ![Costs and earned value](docs/images/cost.png) |

## Getting started

1. Download the file for your system from the [releases page](../../releases).

   | System | File |
   |---|---|
   | Windows 10/11, 64 bit | `ProjectPortable-windows-x64.exe` |
   | Linux x86-64 (Ubuntu 22.04, Debian 12, Fedora 36 or later) | `ProjectPortable-linux-x86_64` |
   | macOS 10.15 or later, Intel and Apple silicon | `ProjectPortable-macos-universal.dmg` |

2. Start it.
   - **Linux:** make it executable first: `chmod +x ProjectPortable-linux-x86_64`.
   - **macOS:** open the disk image and drag ProjectPortable onto the *Applications* folder, or copy it anywhere else. It is not notarized by Apple, so macOS blocks it the first time: try to open it once, then choose *Open Anyway* in *System Settings → Privacy & Security*. Up to macOS 14 you can instead right-click it and choose *Open*.
3. Open [`examples/new-office.prjp`](examples/new-office.prjp) to look around, or type your first task in the empty row of the grid.

A few things worth knowing:

- Type durations as `3d`, `4h` or `2w`; `0` makes a milestone.
- Type predecessors as `3`, `5SS` or `7FS+2d`, or drag from one bar to another.
- Type resources as `Anna; Bob[50%]`.

The [user guide](docs/user-guide.md) covers the rest, including how status and costs are calculated.

## Working together

Put the `.prjp` file in a shared network folder and open it from several computers. If two people change the same field, the last one to save wins and is told about it.

Folders synchronised by Dropbox, OneDrive and similar services cannot lock files between computers, so avoid editing there at the same moment. [More about sharing](docs/user-guide.md#sharing-a-project-file)

## Coming from Microsoft Project

Save your plan in Microsoft Project as *XML Format (\*.xml)* and open that file. `.mpp` files cannot be read directly. After the import, a message lists the known differences, such as tasks whose dates changed. [What is supported](docs/user-guide.md#microsoft-project-files)

## Build from source

You need CMake 3.22+, Qt 6.4+ and a C++20 compiler.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

To make the portable Windows and Linux executables in `dist/`, you only need Docker. The first run compiles a static Qt and takes a while.

```sh
packaging/build.sh              # both, or add: linux / windows
```

The macOS disk image is built on a Mac with the Xcode command line tools, CMake and Ninja:

```sh
packaging/build-macos.sh
```

It uses Qt 6.4.3, the last version that supports macOS 10.15. [GitHub Actions](../../actions/workflows/macos.yml) runs the same script, tests the result on Intel and Apple silicon, and keeps the disk image as a download of each run.

| Folder | Content |
|---|---|
| `src/core` | model, scheduler, merging and file formats, without any GUI |
| `src/ui` | the Qt Widgets interface |
| `tests` | tests of the core and of the interface |
| `packaging` | builds of the portable executables |
| `docs` | [user guide](docs/user-guide.md) and [original requirements](docs/requirements.md) |

## Contributing

Bug reports and ideas are welcome in the [issues](../../issues). If a plan imports badly from Microsoft Project, a small XML file that shows the problem helps a lot; remove confidential data first.

## License

Copyright (C) 2026 Carmix. ProjectPortable is free software under the [GNU Lesser General Public License version 3](COPYING.LESSER) (LGPL-3.0-only), the license of the open-source edition of Qt. The LGPL adds permissions to the [GPL version 3](COPYING), so both texts are included.

The executables contain Qt and other open-source components, listed with their licenses in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt). The program shows the same texts under *View → About → Licenses*.

---

*Microsoft Project and Excel are trademarks of Microsoft Corporation. ProjectPortable is an independent program, not affiliated with Microsoft.*
