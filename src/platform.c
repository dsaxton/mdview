#include "mdview.h"

#if !defined(MDVIEW_PORTABLE) && defined(_WIN32)
#include <windows.h>
#include <io.h>
#include <fcntl.h>
static HANDLE output_handle;
static DWORD old_mode;
static UINT old_codepage;
static int changed_mode, changed_codepage, has_ansi;

int platform_init(void)
{
    DWORD mode;
    /* UTF-8 and LF bytes must survive the Windows CRT unchanged. */
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
    output_handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleMode(output_handle, &mode)) {
        old_mode = mode;
        has_ansi = SetConsoleMode(output_handle, mode | 0x0004);
        changed_mode = has_ansi;
        old_codepage = GetConsoleOutputCP();
        changed_codepage = SetConsoleOutputCP(CP_UTF8);
    }
    return 0;
}

int platform_width(void)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(output_handle, &info))
        return (int)(info.srWindow.Right - info.srWindow.Left + 1);
    return 80;
}

int platform_color(void) { return has_ansi; }
void platform_cleanup(void)
{
    if (changed_mode) (void)SetConsoleMode(output_handle, old_mode);
    if (changed_codepage) (void)SetConsoleOutputCP(old_codepage);
}

#elif !defined(MDVIEW_PORTABLE) && (defined(__unix__) || defined(__APPLE__))
#include <signal.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

int platform_init(void)
{
    (void)signal(SIGPIPE, SIG_IGN);
    return 0;
}

int platform_width(void)
{
    struct winsize size;
    if (isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        size.ws_col > 0) return size.ws_col;
    return 80;
}

int platform_color(void)
{
    const char *term = getenv("TERM");
    return isatty(STDOUT_FILENO) && (!term || strcmp(term, "dumb") != 0);
}

void platform_cleanup(void) {}
#else
int platform_init(void) { return 0; }
int platform_width(void) { return 80; }
int platform_color(void) { return 0; }
void platform_cleanup(void) {}
#endif
