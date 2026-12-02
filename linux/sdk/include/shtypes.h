// Shell types used in file dialog declarations (file dialogs are GTK in Linux ports)
#pragma once
#include "windows.h"
typedef struct _COMDLG_FILTERSPEC { LPCWSTR pszName; LPCWSTR pszSpec; } COMDLG_FILTERSPEC;
