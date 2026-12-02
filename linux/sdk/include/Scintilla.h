// Notepad++'s Scintilla.h plus the pre-5.2.3 declarations Notepad++ commented out (it switched to the
// *FULL messages for 2 GB+ files). Scintilla still handles the old messages, and many plugins use
// them via their own bundled copy of Scintilla.h, so they are declared again here.
#pragma once
// The build passes the real header's path: #include_next doesn't work when this file is reached
// through a quoted #include "Scintilla.h" from another SDK header.
#ifdef NPP_REAL_SCINTILLA_H
#include NPP_REAL_SCINTILLA_H
#else
#include_next <Scintilla.h>
#endif

#ifndef NPP_LINUX_SCI_LEGACY
#define NPP_LINUX_SCI_LEGACY
#ifndef SCI_GETSTYLEDTEXT
#define SCI_GETSTYLEDTEXT 2015
#endif
#ifndef SCI_FINDTEXT
#define SCI_FINDTEXT 2150
#endif
#ifndef SCI_FORMATRANGE
#define SCI_FORMATRANGE 2151
#endif
#ifndef SCI_GETTEXTRANGE
#define SCI_GETTEXTRANGE 2162
#endif

struct Sci_CharacterRange {
	Sci_PositionCR cpMin;
	Sci_PositionCR cpMax;
};
struct Sci_TextRange {
	struct Sci_CharacterRange chrg;
	char* lpstrText;
};
struct Sci_TextToFind {
	struct Sci_CharacterRange chrg;
	const char* lpstrText;
	struct Sci_CharacterRange chrgText;
};
#endif
