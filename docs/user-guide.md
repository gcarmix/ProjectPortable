# ProjectPortable user guide

Preferences are kept in `ProjectPortable.ini` next to the program when that folder is writable. On macOS, a program in an *Applications* folder keeps them in `~/Library/Preferences/ProjectPortable` instead.
[`examples/new-office.prjp`](../examples/new-office.prjp) is a project to try things with.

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

## Project files

Projects are saved as `.prjp` files. The content is plain JSON and always begins with this header:

```json
{
    "format": "ProjectPortable",
    "formatVersion": 1,
    "revision": 12,
    "savedBy": "anna",
    "savedAt": "2026-01-28T08:00:00Z",
```

The program checks the header when it opens a file, so it can tell a file of another kind, a damaged project and a project made by a newer version apart. `formatVersion` changes only when older programs could no longer read the file.

Projects saved as `.json` by development versions before 1.0 open normally and keep their name when saved. To convert one, use *File → Save as*; if the file is shared, make sure everybody switches to the new file.

## Microsoft Project files

- **Import** (*File → Import from Microsoft Project*, *Open*, or drop the file on the window) reads the XML format of Microsoft Project. The plan opens as a new, unsaved project; *Save* writes a normal ProjectPortable `.prjp` file and leaves the XML untouched.
- **`.mpp` files** use a closed binary format and cannot be read directly. In Microsoft Project choose *File → Save As → XML Format (\*.xml)* and import that file. The free ProjectLibre can also convert them.
- After the import a message lists the differences found, including the tasks whose dates differ from Microsoft Project. Split tasks, special hours of a single day, changing rates, custom fields and baselines 1–10 are not supported; custom fields and extra baselines are skipped without a message.
- **Export** (*File → Export to Microsoft Project*) writes an XML file; in Microsoft Project use *File → Open* and choose the XML type.
- Microsoft Project always keeps *work = actual + remaining work*. In exported tasks with a work log, the planned hours are therefore replaced by the logged hours plus the remaining ones; set a baseline first to keep the original plan. In tasks without a work log the actual hours are derived from the completion percentage.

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
