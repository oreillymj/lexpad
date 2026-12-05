# NotepadPP_Linux

> **Disclaimer: this project is not endorsed, supported or maintained in any way by the original
> developers of the [upstream editor](https://github.com/notepad-plus-plus/notepad-plus-plus).
> Please don't report problems with it to them.**

A native Linux source code editor derived from the source code of the
[upstream editor](https://github.com/notepad-plus-plus/notepad-plus-plus), with a GTK 3 front end. It is not Wine: Scintilla runs on its GTK backend, and the
editor reads the upstream editor's language definitions, themes and auto-completion files directly from
this repository. It runs on Wayland and X11.

This is the `linux-port` branch of a fork of the [upstream repository](https://github.com/notepad-plus-plus/notepad-plus-plus). The upstream
README (Windows) is in [README_Windows.md](README_Windows.md). The Windows build is unaffected.

> NotepadPP_Linux is an independent project. It is not affiliated with or endorsed by the
> upstream editor's authors, and it uses neither the upstream editor's name nor its logo.

**Download:** [latest release](https://github.com/oreillymj/notepad-plus-plus/releases/latest):
a `.deb` for Ubuntu 24.04+ / Debian 13, and RPMs for Fedora and Rocky Linux / RHEL / AlmaLinux 9
and 10. The command is `notepadpp-linux`.

## What's included

- **The editor:** tabs and sessions, syntax highlighting for ~90 languages, all of the upstream
  editor's themes (including dark ones), folding, bookmarks, change history, multi-caret and column
  editing, Find / Replace / Find in Files with regular expressions, encodings and EOL conversion,
  line operations, macros, auto-completion and call tips, Run…, printing and PDF export.
  [linux/README.md](linux/README.md) has the full feature list and what isn't ported yet.
- **13 plugins**, rebuilt from the sources of the upstream editor's plugins as native Linux plugins,
  in the [plugins repository](https://github.com/oreillymj/notepad-plus-plus-linux-plugins)
  (the `linux/plugins` submodule). The packages include them all:

  | Plugin | What it does |
  |---|---|
  | ComparePlus | compare two files side by side |
  | EditorConfig | apply `.editorconfig` settings |
  | Datamodder File Tools | file and text utilities |
  | FingerText | snippets with tab stops |
  | HTML Tag | jump between and select matching tags, encode/decode entities |
  | Indent By Fold | re-indent code by its fold structure |
  | JsonTools | JSON queries, formatting, tree view and schema validation |
  | JSON Viewer | JSON tree view and formatting |
  | MultiClipboard | clipboard history panel |
  | NppExport | export as HTML or RTF with highlighting |
  | TextFX | text conversions, quoting, sorting and more |
  | XML Tools | XML validation, XPath, XSLT and pretty-printing |
  | YAML Tools | YAML lint (yamllint rules) and Kubernetes manifest validation |

- **A plugin SDK** (`linux/sdk/`) with the upstream editor's plugin headers, so its plugins can be
  ported with few changes.

## Building

```sh
git clone -b linux-port --recurse-submodules https://github.com/oreillymj/notepad-plus-plus.git
cd notepad-plus-plus
linux/build.sh deps                  # lists missing build packages
linux/build.sh --with-plugins deb    # the editor and plugins in one .deb
linux/build.sh rpm                   # RPMs, built in Fedora/Rocky containers
```

See [linux/README.md](linux/README.md) for build options, the plugin system and the GitHub
Actions workflows.

## Licence

GPL-3.0-or-later, like the upstream editor. The upstream editor's source code is © Don Ho and contributors;
Scintilla and Lexilla are © Neil Hodgson. [linux/LICENCE.md](linux/LICENCE.md) credits the
authors of every plugin. The application icon (`linux/packaging/icons`) was made for this project.
