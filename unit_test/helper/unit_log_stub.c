/* Silent logger for testing the C modules without the real C++ logger. The
 * message is still formatted, so the arguments of every log call are read. */
#include <stdarg.h>
#include "blogger.h"

static void format_only(const char *fmt, va_list arg)
{
    char buffer[LOG_BUFFER_SIZE];
    vsnprintf(buffer, sizeof(buffer), fmt, arg);
}

void blog_init(int level, const char *app_name)
{
    (void)level;
    (void)app_name;
}

void blog_deinit(void)
{
}

void blog_print(int level, const char *fmt, ...)
{
    (void)level;
    va_list arg;
    va_start(arg, fmt);
    format_only(fmt, arg);
    va_end(arg);
}

void blog_print_raw(int level, const char *fmt, ...)
{
    (void)level;
    va_list arg;
    va_start(arg, fmt);
    format_only(fmt, arg);
    va_end(arg);
}
