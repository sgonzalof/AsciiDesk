/* What the Windows files share */
#ifndef WIN_H
#define WIN_H
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include "app.h"

HDC canvasDC(const Canvas *);
void iniPath(wchar_t *r);               /* asciidesk.ini, next to the program. Room for MAX_PATH + 16 */
#endif
