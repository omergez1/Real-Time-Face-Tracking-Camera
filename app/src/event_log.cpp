#include "event_log.hpp"

#include <cstdarg>
#include <cstdio>

void logEvent(int priority, const char* format, ...) {
    // A va_list can be used only once, so make a copy for the second output.
    va_list args;
    va_start(args, format);
    va_list args_copy;
    va_copy(args_copy, args);

    vsyslog(priority, format, args);  // facility = local0, set by openlog() in main

    std::vfprintf(stderr, format, args_copy);
    std::fputc('\n', stderr);

    va_end(args_copy);
    va_end(args);
}
