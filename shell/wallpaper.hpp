#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>

namespace wallpaper {
void paint();  // reads the user's setting again; needs COM
void fit(LPARAM size);  // to a screen of another size, as WM_DISPLAYCHANGE tells it. It takes a moment: nobody waits for it
}
