# Licences and attribution

NotepadPP_Linux is a GTK 3 front end for Notepad++'s editing core. It is built from this
repository's Notepad++ sources and is distributed, like Notepad++, under the
**GNU General Public License, version 3 or later**: see [`LICENSE`](../LICENSE) at the root of
the repository.

## Notepad++

Notepad++ is a trademark of Don Ho. NotepadPP_Linux is not affiliated with or endorsed by the
Notepad++ project and uses neither its name nor its logo for itself.


Notepad++ is Copyright © Don Ho and the Notepad++ contributors
([notepad-plus-plus/notepad-plus-plus](https://github.com/notepad-plus-plus/notepad-plus-plus)).
The Linux port uses, from this repository:

- Scintilla and Lexilla, including Notepad++'s user-defined-language lexer
- the language and style definitions (`langs.model.xml`, `stylers.model.xml`) and themes
- the auto-completion API files and Function List parser rules
- the toolbar and tab icons
- the plugin interface headers (`linux/sdk/include`)

All are GPL-3.0-or-later, except Scintilla and Lexilla (below).

## Application icon

`linux/packaging/icons` (the application icon and its sizes) was made for this project and is
distributed under the GNU General Public License, version 3 or later.

## Scintilla and Lexilla

Copyright © 1998-2026 Neil Hodgson ([scintilla.org](https://www.scintilla.org/)). They are
distributed under the Historical Permission Notice and Disclaimer (HPND) licence: see
`scintilla/License.txt` and `lexilla/License.txt`.

## The Linux port

`linux/` (the GTK front end in `src/`, the plugin SDK additions in `sdk/`, the packaging, tools
and tests) is Copyright © 2026 Michael OReilly and is distributed under the GNU General Public
License, version 3 or later.

## Plugins

The packages built with `--with-plugins` include 13 Notepad++ plugins ported to Linux, from the
[notepad-plus-plus-linux-plugins](https://github.com/oreillymj/notepad-plus-plus-linux-plugins)
repository (the `linux/plugins` submodule). Each keeps its own authors and licence:

| Plugin | Authors | Licence |
|---|---|---|
| ComparePlus | Jean-Sébastien Leroy, Ty Landercasper, Pavel Nedev | GPL-3.0-or-later |
| EditorConfig | EditorConfig Team | GPL-2.0-or-later, BSD-2-Clause (C Core) |
| FileTools | Datamodder | MIT |
| FingerText | Tom Lam | MIT |
| HTML Tag | Robert Di Pardo and contributors; Martijn Coppoolse | MPL-2.0 |
| IndentByFold | Ben Bluemel, Frank Fesevur | GPL-2.0-or-later |
| JsonTools | Mark Johnston Olson (molsonkiko); C++ reimplementation for this port | Apache-2.0 |
| JSON Viewer | Kapil Ratnani, Rajendra Singh and contributors | MIT |
| MultiClipboard | LoonyChewy; GTK reimplementation for this port | GPL-2.0-or-later |
| NppExport | Harry; chcg and contributors | GPL-2.0-or-later |
| TextFX2 | Don Ho, Chris Severance, rainman74 | GPL-3.0-or-later |
| XML Tools | Nicolas Crittin and contributors | GPL-3.0-or-later |
| YAML Tools | Written for this port, with the JsonTools engine | Apache-2.0 |

The plugins repository's [LICENCE.md](https://github.com/oreillymj/notepad-plus-plus-linux-plugins/blob/main/LICENCE.md)
also lists the libraries built into them. Installed packages carry every notice in
`/usr/share/doc/notepadpp-linux/copyright`.
