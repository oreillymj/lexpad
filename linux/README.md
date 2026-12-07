# Lexpad

A native Linux editor derived from this repository's source code, that of the
[upstream editor](https://github.com/notepad-plus-plus/notepad-plus-plus) (this project is not affiliated with or endorsed by its authors).
The upstream Win32 UI (`PowerEditor`) can't run on Linux, so this folder keeps the parts that are
portable and adds a GTK 3 front end around them (`src/`). Nothing outside `linux/` is
needed to build for Windows, and the Windows build is unaffected: the only changes to
shared code are two `#if !defined(_WIN32)` portability fixes in `scintilla/include/Sci_Position.h`
and `lexilla/lexers/LexUser.cxx`.

| From [upstream](https://github.com/notepad-plus-plus/notepad-plus-plus) | Used for |
|---|---|
| `scintilla/` (upstream editor's patched copy, GTK backend) | the editing component |
| `lexilla/` incl. the upstream editor's own `LexUser.cxx` / `LexSearchResult.cxx` | syntax highlighting & folding |
| `PowerEditor/src/langs.model.xml` | languages, file extensions, keywords, comment syntax |
| `PowerEditor/src/stylers.model.xml`, `installer/themes/*.xml` | default style + all 22 themes |
| `PowerEditor/installer/APIs/*.xml` | auto-completion and call tips |
| `PowerEditor/src/icons` | toolbar (light & dark), tab and application icons |

## Features

- Tabs (reorderable, middle-click close, context menu), session restore, recent files,
  restore closed file (Ctrl+Shift+T), File › Rename, single instance (`lexpad file` opens a tab in the
  running window; `-multiInst` for a separate one; `-nosession`; `-openSession FILE`; `-nLINE`, `-cCOLUMN`),
  File › Load/Save Session (the upstream editor's session files)
- Docked panels: View › Document List (the open documents; click to switch, sort by name or path),
  Function List, and Folder as Workspace (File › Open Folder as Workspace, `--workspace FOLDER`, a
  folder on the command line or dropped on the window; kept up to date as files change, hidden files
  and size/date columns optional, Find in Files / terminal / file manager from its right-click menu)
- Syntax highlighting for ~90 languages, auto-detection by extension / shebang, Language menu
- All of the upstream editor's themes (Settings › Themes); dark themes switch menus/dialogs/icons to dark;
  "Edit Current Theme File" opens a user copy that re-applies on save
- Folding (simple, arrow, circle or box markers), bookmarks (Ctrl+F2 / F2), change history
  (margin and/or text), smart highlighting, matching HTML/XML tag highlighting, clickable URLs,
  Style All Occurrences of Token, brace matching, indent guides, vertical edges, padding,
  Distraction Free mode, word wrap, whitespace/EOL display, zoom, Edit › Insert › Date Time
- Large file restriction (Preferences › Performance)
- Multi-caret editing, column selection (Alt+drag, Alt+Shift+arrows), Edit › Multi-select All /
  Multi-select Next (Ctrl+Shift+D)
- Find / Replace / Find in Files / Mark dialog: Normal, Extended (`\n \t \xNN \uNNNN`) and
  regular-expression (PCRE, `$1`/`\1` back-references, ". matches newline") modes,
  whole word, case, wrap, in-selection, count, Replace All in all open documents,
  results panel (F7) with double-click navigation and a right-click menu (copy lines or paths)
- Encodings: ANSI (Windows-1252), UTF-8, UTF-8-BOM, UTF-16 LE/BE BOM, auto-detected and preserved
- EOL detection/conversion (CRLF / LF / CR)
- Line operations (duplicate, delete, move, join, sort: text, case-insensitive, integer, decimal,
  length, random; remove duplicates/consecutive duplicates/empty, reverse), URL and Base64
  encode/decode, typing a bracket or quote wraps the selection,
  case conversion, comment toggling (Ctrl+Q, Ctrl+K, Ctrl+Shift+K, Ctrl+Shift+Q), trim, TAB→space
- Macros (record Ctrl+Shift+R, play Ctrl+Shift+P, run N times / to end of file; save with a name and
  shortcut, modify or delete saved macros)
- Column Editor (Alt+C: text or number sequences at a column), Incremental Search bar (Ctrl+Alt+I)
- Auto-completion (word + API) and function call tips, auto-indent
- Run… (F5) with `$(FULL_CURRENT_PATH)`-style variables, open containing folder / terminal
- Printing (and `lexpad --export-pdf out.pdf file`), external-change detection,
  "save as administrator" via pkexec for protected files
- Editor right-click menu with Open/Copy Link, zoom level in the status bar, Ctrl+PgUp/PgDn between
  tabs, optional exit when the last tab is closed, default folder for the Open/Save dialogs
- Settings › Shortcut Mapper (change, clear or reset the shortcut of any menu command, plugin
  commands included; kept in `~/.lexpad/shortcuts.ini`), View › Hex View (Ctrl+Alt+Shift+H: a
  read-only dump of the document's bytes as saved)

Not ported: Plugins Admin (Windows plugin DLLs can't run; see Plugins below), Document Map,
User Defined Language dialog, Style Configurator dialog (themes can be
edited as XML) and spell-check.

## Plugins

Upstream editor's ([GitHub](https://github.com/notepad-plus-plus/notepad-plus-plus)) plugins are rebuilt from their own sources as Linux shared objects, in a separate
repository: [lexpad-plugins](plugins), the `linux/plugins` submodule
(ComparePlus, EditorConfig, FileTools, FingerText, HTML Tag, IndentByFold, JsonTools,
JSON Viewer, MultiClipboard, NppExport, TextFX2, XML Tools, YAML Tools). Its README explains
how the ports work.

The editor hosts them through the plugin SDK in `sdk/`: the upstream editor's own `PluginInterface.h`,
`Notepad_plus_msgs.h` and `menuCmdID.h`, a small `windows.h` stand-in, and `npp_linux.h` with
the messages a Linux plugin uses instead of the Win32 menu API (`NPPM_LINUX_*`). The editor
implements the `NPPM_*` messages and the few Win32 calls plugins use (`MessageBox`,
`ShellExecute`, `MultiByteToWideChar`...).

Plugins are loaded from `~/.lexpad/plugins/<Name>/<Name>.so`,
`~/.local/share/lexpad/plugins/<Name>/<Name>.so` (a user copy overrides the packaged
one) and `/usr/lib/lexpad/plugins/<Name>/<Name>.so`. Plugins › Installed Plugins...
lists what was loaded; `NPP_DEBUG=1 lexpad` also prints the plugins and their commands.

## Build

Everything is built in `linux/build/`. `linux/build.sh` wraps the Makefile
(`linux/build.sh help` lists its commands and options):

```sh
linux/build.sh deps          # which build packages are missing (Debian/Ubuntu)
linux/build.sh               # the editor and its data -> linux/build/lexpad (+ plugins, see below)
linux/build.sh deb           # -> linux/build/lexpad_<version>_amd64.deb
linux/build.sh run           # build and start it
```

The editor needs `build-essential pkg-config libgtk-3-dev imagemagick`.

### With or without the plugins

The plugins are optional. The editor alone builds from this repository with no submodule, which
is what CI builds; the all-in-one build adds the `linux/plugins` submodule:

```sh
git submodule update --init linux/plugins     # once
linux/build.sh --with-plugins deb             # the editor and all the plugins in one .deb
linux/build.sh --no-plugins deb               # the editor alone
```

Without an option, the plugins are built when the submodule is checked out. With make:
`make PLUGINS=1` / `make PLUGINS=0`. The first plugin build fetches each plugin's upstream source
(cached in `linux/build/plugins-src/`), so it needs network access, plus
`git cmake libpcre2-dev patch`.

### RPM (Fedora, Rocky Linux, RHEL)

`linux/build.sh rpm` builds each RPM inside a container of its target distro, so it needs docker or
podman (it runs on any host, including Ubuntu). By default it builds for Fedora (latest), Rocky 9
and Rocky 10; choose others with `linux/build.sh rpm "fedora:43 rockylinux/rockylinux:9"`. Output
goes to `linux/build/rpm/`. The plugins option applies here too (`rpmbuild --without plugins`
inside).

### Version

The package version is the port's version plus the upstream editor's version it is built from, read from
`PowerEditor/src/resource.h`: e.g. `0.23.0+npp8.9.9.1`. `linux/build.sh version` prints it.

### GitHub Actions

- `Linux_build` (`.github/workflows/linux_build.yml`): the editor alone, as a CI check.
- `Linux_packages` (`.github/workflows/linux_packages.yml`): on the `main` branch, the
  all-in-one `.deb` (built on Ubuntu 24.04) and RPMs for Fedora, Rocky Linux 9 and 10, kept as
  the run's artifacts. It installs the `.deb` and checks every plugin loads. Pushing a tag
  `linux-v<version>` (e.g. `linux-v0.23.0`) also publishes them as a GitHub release.
- The plugins repository builds its commits into the editor from this branch the same way.

Everything the editor keeps is in one folder, `~/.lexpad/` (the `NPP_HOME` environment
variable points it elsewhere): `config.ini`, `session.ini`, `docking.ini` and user themes, with
`tempfiles/` (unsaved tabs), `plugins/config/` (plugin settings), `userDefineLangs/` (User Defined
Languages) and `cache/` (downloaded Kubernetes schemas). Version 0.17's `~/.notepadpp-linux/` (and an older version's
`~/.config/notepadpp-linux`, `~/.notepad++/tempfiles` and `~/.cache/notepad++/yaml-tools`) are
moved there on the first start.
