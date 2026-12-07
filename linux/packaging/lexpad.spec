# RPM spec for Fedora / Rocky Linux / RHEL. Built by tools/build-rpm.sh, which passes
#   --define "pkgver 0.23.0" --define "upstreamver 8.9.9.1"
%{!?pkgver: %global pkgver 0.23.0}
%{!?upstreamver: %global upstreamver 8.9.9.1}
# --without plugins: the editor alone, without the bundled plugins
%bcond_without plugins
# one package, no separate -debuginfo / -debugsource
%global debug_package %{nil}

Name:           lexpad
Version:        %{pkgver}
Release:        1.npp%{upstreamver}%{?dist}
Summary:        Lexpad source code editor - native GTK 3
License:        GPL-3.0-or-later AND HPND AND GPL-2.0-or-later AND MIT AND BSD-2-Clause AND BSL-1.0
URL:            https://github.com/oreillymj/lexpad
Source0:        %{name}-%{version}.tar.gz
# the package was called notepadpp-linux up to 0.17.0
Obsoletes:      notepadpp-linux < 0.18.0
Provides:       notepadpp-linux = %{version}-%{release}

BuildRequires:  gcc-c++
BuildRequires:  make
%if 0%{?rhel} && 0%{?rhel} < 10
# GCC 11 lacks C++23 <expected> (JSON Viewer); gcc-toolset's binaries need only the system libstdc++
BuildRequires:  gcc-toolset-13-gcc-c++
# the hardening flags load the annobin plugin; the toolset compiler needs its own build of it
BuildRequires:  gcc-toolset-13-annobin-plugin-gcc
%endif
BuildRequires:  pkgconfig(gtk+-3.0)
BuildRequires:  desktop-file-utils
%if %{with plugins}
# bundled plugins (their sources are in the tarball under linux/build/plugins-src)
BuildRequires:  cmake
BuildRequires:  git
BuildRequires:  patch
BuildRequires:  pkgconfig(libpcre2-8)
%endif
Recommends:     polkit
Recommends:     libgit2
Recommends:     sqlite-libs
Recommends:     curl

%description
A native Linux (GTK 3) source code editor derived from the Notepad++
source code. It uses Scintilla and Lexilla (including Notepad++'s
user-defined-language lexer), and reads Notepad++'s langs.xml, stylers.xml,
themes and auto-completion API files. Notepad++ is a trademark of Don Ho;
this project is not affiliated with or endorsed by the Notepad++ project.

Features: tabs, syntax highlighting for ~90 languages, all of Notepad++'s themes,
code folding, bookmarks, change history, smart highlighting, brace matching,
multi-caret and column (Alt+drag) editing, Find / Replace / Find in Files /
Mark with Normal, Extended and PCRE regular-expression modes, search results
panel, macros, auto-completion and call tips, encodings (ANSI, UTF-8,
UTF-8-BOM, UTF-16 LE/BE), EOL conversion, line operations, printing and
session restore.

%prep
%autosetup -n %{name}-%{version}

%build
%if 0%{?rhel} && 0%{?rhel} < 10
. /opt/rh/gcc-toolset-13/enable
%endif
cd linux
# build/data (themes, languages, icons) is prepared before packaging, so ImageMagick isn't needed here
%make_build build/lexpad VERSION=%{version}+npp%{upstreamver} CXXFLAGS="%{optflags}" LDFLAGS="%{build_ldflags}"
%if %{with plugins}
NPP_LINUX=$PWD NPP_BUILD=$PWD/build bash plugins/build-all.sh
%endif

%install
cd linux
%make_install PREFIX=%{_prefix} VERSION=%{version}+npp%{upstreamver} PLUGINS=%{?with_plugins:1}%{!?with_plugins:0}
desktop-file-validate %{buildroot}%{_datadir}/applications/io.github.oreillymj.Lexpad.desktop

%files
%license linux/packaging/copyright
%if %{with plugins}
%license linux/plugins/copyright
%endif
%doc linux/README.md
%{_bindir}/lexpad
%{_datadir}/%{name}/
%{_datadir}/applications/io.github.oreillymj.Lexpad.desktop
%{_datadir}/metainfo/io.github.oreillymj.Lexpad.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/%{name}.png
%{_prefix}/lib/%{name}/

%changelog
* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.23.0-1.npp8.9.9.1
- Settings > Shortcut Mapper (any menu command, plugin commands included; ~/.lexpad/shortcuts.ini)
- View > Hex View (Ctrl+Alt+Shift+H): read-only dump of the document's bytes

* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.22.0-1.npp8.9.9.1
- Edit > Column Editor (Alt+C): text or number sequences at a column
- Search > Incremental Search (Ctrl+Alt+I) bar with match count
- Macro: save recorded macros with a name and shortcut, modify or delete them

* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.21.0-1.npp8.9.9.1
- Line Operations: integer, decimal, length and random sorts; remove consecutive duplicates
- Edit > Encode/Decode (URL, Base64); typing a bracket or quote wraps the selection
- Editor right-click menu with Open/Copy Link; zoom level in the status bar; Ctrl+PgUp/PgDn
- Preferences: exit when the last tab is closed; default folder for the Open/Save dialogs

* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.20.0-1.npp8.9.9.1
- View > Folder as Workspace: folder tree panel (File > Open Folder as Workspace, --workspace)
- View > Document List: the open documents in a panel, sortable by name or path

* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.19.1-1.npp8.9.9.1
- FingerText no longer opens two extra tabs (its upgrade notes) on the first start

* Mon Dec 07 2026 Lexpad <noreply@localhost> - 0.19.0-1.npp8.9.9.1
- Edit > Multi-select All / Multi-select Next (Ctrl+Shift+D: next, match case), undo and skip
- File > Rename: moves the file on disk; renames a new document's tab
- Command line -nLINE and -cCOLUMN, also passed to a running window
- Preferences > New Document > Default language
- Search results: right-click menu (copy lines or pathnames, open files, fold, select, clear), several results selectable

* Sun Dec 06 2026 Lexpad <noreply@localhost> - 0.18.0-1.npp8.9.9.1
- Renamed Lexpad (package, command and app id lexpad / io.github.oreillymj.Lexpad); replaces notepadpp-linux
- Settings move from ~/.notepadpp-linux to ~/.lexpad the first time it starts

* Sat Dec 05 2026 NotepadPP_Linux <noreply@localhost> - 0.17.0-1.npp8.9.9.1
- Renamed NotepadPP_Linux: Notepad++ is a trademark of Don Ho, and this project is not affiliated with it
- The command is now notepadpp-linux (the notepad++ and npp commands are gone)
- New application icon and About dialog logo, made for this project

* Wed Dec 02 2026 NotepadPP_Linux <noreply@localhost> - 0.16.2-1.npp8.9.9.1
- Built by GitHub Actions: .deb and RPMs for Fedora, Rocky Linux 9 and 10
- RPM builds fixed: XML Tools uses its bundled libxml2 headers, Rocky 9 builds with gcc-toolset-13, Scintilla/Lexilla built position-independent
- Builds with GCC 16 (missing <algorithm> includes)

* Thu Dec 17 2026 NotepadPP_Linux <noreply@localhost> - 0.16.1-1.npp8.9.9.1
- MultiClipboard: reads the clipboard once after quick successive changes (no GTK "Operation was cancelled" warnings under Wayland)

* Wed Dec 16 2026 NotepadPP_Linux <noreply@localhost> - 0.16.0-1.npp8.9.9.1
- Preferences pages Margins/Border/Edge, Highlighting, Searching, Multi-Instance & Date and Performance
- Matching HTML/XML tag highlighting, clickable URLs, Style All Occurrences of Token, Distraction Free mode
- Edit > Insert > Date Time; File > Load/Save Session; -nosession and -openSession
- XML Tools: "Tag auto-close" greyed out while the editor closes HTML/XML tags itself

* Tue Dec 15 2026 NotepadPP_Linux <noreply@localhost> - 0.15.0-1.npp8.9.9.1
- Preferences > Auto-Completion page: completion options, Auto-Insert of brackets, quotes, matched pairs and HTML/XML close tags

* Mon Dec 14 2026 NotepadPP_Linux <noreply@localhost> - 0.14.1-1.npp8.9.9.1
- MultiClipboard: copies made in the editor are listed under Wayland

* Sun Dec 13 2026 NotepadPP_Linux <noreply@localhost> - 0.14.0-1.npp8.9.9.1
- New plugin: FingerText (snippets with hotspots, SnippetDock, insertion dialog)
- Plain-key plugin shortcuts act only while a document has the focus
- NPPM_CREATESCINTILLAHANDLE

* Sat Dec 12 2026 NotepadPP_Linux <noreply@localhost> - 0.13.0-1.npp8.9.9.1
- View > Function List with Notepad++'s functionList parsers
- New plugins: NppExport, HTML Tag, MultiClipboard
- Alt shortcuts take priority over menu bar mnemonics

* Fri Dec 11 2026 NotepadPP_Linux <noreply@localhost> - 0.12.0-1.npp8.9.9.1
- All settings, temp files, plugin config and UDLs under ~/.notepadpp-linux (old folders moved on first start)
- Preferences > Font: fixed overlapping layout, font sample, larger font chooser
- Save dialog for new documents starts in ~/Documents (else home)

* Thu Dec 10 2026 NotepadPP_Linux <noreply@localhost> - 0.11.0-1.npp8.9.9.1
- Session snapshot: unsaved tabs kept in ~/.notepadpp-linux/tempfiles and restored in order
- User Defined Languages (Notepad++ UDL XML) in the Language menu, with Import and extension detection

* Wed Dec 09 2026 NotepadPP_Linux <noreply@localhost> - 0.10.0-1.npp8.9.9.1
- Bookmark margin right-click menu; Paste to (Replace) Bookmarked Lines, Remove Unmarked Lines, Inverse Bookmark
- Status bar: double-click for Language menu, Summary, Go To and overwrite mode; EOL and encoding menus
- Preferences: General, Editing, Indentation (per language), New Document and Font pages
- Tab menu: Close All to the Left/Right/Unchanged, Read-Only, Copy to Clipboard, Move Document and Apply Colour to Tab (saved in the session)

* Tue Dec 08 2026 NotepadPP_Linux <noreply@localhost> - 0.9.0-1.npp8.9.9.1
- Bundled plugin: YAML Tools (yamllint rules, Kubernetes manifest checks and schema validation per "---" document, base64 fixes, re-indent)
- File Tools: YAML > Re-indent and JSON > Re-indent; Reindent / tidy picks JSON or YAML by language; new YAML re-indenter

* Mon Dec 07 2026 NotepadPP_Linux <noreply@localhost> - 0.8.1-1.npp8.9.9.1
- JsonTools: Check JSON syntax explains what is not reported; settings name the levels in words
- JsonTools: JSON Lines to array opens the lines as a JSON array (the reverse of Array to JSON Lines)

* Sun Dec 06 2026 NotepadPP_Linux <noreply@localhost> - 0.8.0-1.npp8.9.9.1
- Bundled plugin: JsonTools (C++ reimplementation): JSON/JSON5/JSON Lines parsing with error
  list, pretty-print/compress, tree viewer with RemesPath queries, JSON Schema validation,
  JSON to CSV and JSON to YAML

* Sat Dec 05 2026 NotepadPP_Linux <noreply@localhost> - 0.7.1-1.npp8.9.9.1
- TextFX Tools: UUencode and Base64 Encode... (output as the uuencode and base64 commands)

* Fri Dec 04 2026 NotepadPP_Linux <noreply@localhost> - 0.7.0-1.npp8.9.9.1
- Bundled plugin: TextFX2 (TextFX Characters/Quick/Viz/Edit/Convert/Tools/Insert/Settings menus)
- Plugin check items keep their tick and label when moved into a submenu

* Thu Dec 03 2026 NotepadPP_Linux <noreply@localhost> - 0.6.0-1.npp8.9.9.1
- Bundled plugin: XML Tools 3.1.1.14 (libxml2 2.14.6 and libxslt 1.1.45, linked statically)

* Wed Dec 02 2026 NotepadPP_Linux <noreply@localhost> - 0.5.0-1.npp8.9.9.1
- Bundled plugin: ComparePlus 3.0.0 (GTK dialogs and navigation bar)
- Scintilla direct-call interface follows each view's current tab

* Tue Dec 01 2026 NotepadPP_Linux <noreply@localhost> - 0.4.0-1.npp8.9.9.1
- Bundled plugin: Datamodder File Tools 1.3.1.8 (with libyaml 0.2.5)

* Tue Dec 01 2026 NotepadPP_Linux <noreply@localhost> - 0.3.1-1.npp8.9.9.1
- Drop gail/atk-bridge from GTK_MODULES (built into GTK 3)

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.3.0-1.npp8.9.9.1
- Docked plugin panels; bundled plugin JSON Viewer 2.2.1

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.2.0-1.npp8.9.9.1
- Notepad++ plugin support with a Plugins menu
- Bundled plugins: EditorConfig 0.4.0, IndentByFold 0.7.3

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.1.3-1.npp8.9.9.1
- Don't load appmenu-gtk-module on GNOME (Gdk-CRITICAL on Wayland)
- Use the normal arrow cursor over margins on Wayland (no "Unable to load right_ptr")

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.1.2-1.npp8.9.9.1
- Fix 100% CPU use with plain-text documents (no lexer left idle styling running forever)

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.1.1-1.npp8.9.9.1
- Fix startup segfault on desktops that load appmenu-gtk-module
- First RPM packaging (Fedora, Rocky Linux)

* Mon Nov 30 2026 NotepadPP_Linux <noreply@localhost> - 0.1.0-1.npp8.9.9.1
- First native GTK 3 build of the Notepad++ editing core
