ProjectPortable is a multiplatform software, written in QT6 that is a free alternative to Microsoft Project,
it has the following main characteristics:
-It allows project planning and management like Microsoft Project
-It has a similar user interface
-It is portable, no installation needed on the computer, just a single executable
-It saves the project in a json format, the project file, if saved in a remote folder can be opened by multiple users and the software should be able to update it without corrupting the project file
-There is a WBS editor
-There is a GANTT view
-There is a resource view
-There is a Work view
-There is a Cost view
-The calendar of activity allow to select holidays and days off
-For every resource it is possible to view the actual load
-For every activity it is possible to view the completion status and if it is on time as planned
-For every activity it should be distinguished between planned work time vs effective work time
-Activities with 0 day length are milestones

---

# Using ProjectPortable

Copy the single file for your system anywhere (a USB stick is fine) and start it:

| System | File | Notes |
|---|---|---|
| Windows 10/11 x64 | `dist/ProjectPortable-windows-x64.exe` | needs nothing else |
| Linux x86-64 | `dist/ProjectPortable-linux-x86_64` | glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36…) and an X11 or XWayland desktop |
| macOS | build it from source, see below | |

Preferences are kept in `ProjectPortable.ini` next to the program when that folder is writable.
`examples/new-office.json` is a project to try things with.

## Views

- **Gantt chart** – type in the grid; the last row adds tasks. Drag a bar to move it, its right edge to change the duration,
  the end of the dark progress bar to update completion, or drag from one bar onto another to link them. Ctrl+wheel zooms.
- **WBS editor** – Enter adds a box, F2 renames, dragging a box onto another regroups it. Right click for more.
- **Resources** – rates, calendars and, for the selected resource, daily or weekly load against capacity.
- **Work** – planned against effective time and hours. **Cost** – planned, effective and forecast cost, budget and earned value.

Durations are typed as `3d`, `4h`, `2w`, `30m`; `0` makes a milestone. Predecessors: `3`, `5SS`, `7FS+2d`. Resources: `Anna; Bob[50%]`.
Export (*File* or *Project*): Excel workbook with tasks, resources, work log and project figures; Gantt chart as PDF; the current table as CSV.
Date format: *View → Date format* (dd/mm/yyyy unless changed). It is a personal preference; project files are not affected.
Holidays and days off: *Project → Working time*; days off of one person: *Resource details → Days off*.

## How figures are calculated

- A task is **Late** when less is done than the plan requires at the beginning of the status date (today, unless set in
  *Project information*), **Behind baseline** when it will finish later than in the baseline, and **Misses deadline** when it will finish after its deadline.
  Hover over the status to read the reason.
- The **baseline** is a copy of the approved plan. Set it (*Project → Set baseline*) when the plan is ready, not while you are still writing it, and set
  it again after changing the plan on purpose. Tasks added later are not compared until they are included; the status bar shows how many are missing.
- **Effective work** only comes from the work log (*Log work*); changing the completion percentage does not invent hours.
  Work without anybody assigned counts as one person.
- A task runs only on days when its calendar and all its assigned people are available.

## Sharing a project file

Put the file in a shared folder and open it from several computers. When saving, the program locks the file, reads what the others
saved, merges it field by field and replaces the file in one step, so it is never half written. Other people's changes appear within a few
seconds. With *Project → Auto-save* your own changes are shared immediately too.
If two people change the same field, the last one to save wins and is told about it; edits win over deletions.
Folders synchronised by cloud clients (Dropbox, OneDrive…) cannot lock files between computers: avoid editing there at the same moment.

# Building

    cmake -S . -B build && cmake --build build      # needs Qt 6.4+ and a C++20 compiler
    ctest --test-dir build --output-on-failure

    packaging/build.sh [linux] [windows]            # portable executables in dist/, needs Docker

For a single-file macOS build, use a static Qt: `<qt>/bin/qt-cmake -S . -B build && cmake --build build`.

Code layout: `src/core` holds the model, scheduler, merge and file handling (no GUI), `src/ui` the interface, `tests` both test suites.
