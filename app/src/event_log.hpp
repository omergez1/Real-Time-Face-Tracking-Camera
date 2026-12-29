// State changes and errors (FR-09): to syslog (local0 -> /var/log/tracker.log, D-012)
// and also to the terminal, so a person running the program by hand sees them too.
// Never call this from the Control loop (D-013): syslog() can block.
#pragma once

#include <syslog.h>  // LOG_INFO, LOG_WARNING, LOG_ERR

// printf-style, e.g. logEvent(LOG_INFO, "face found (%zu visible)", n).
// The attribute lets the compiler check the format against the arguments, like printf.
void logEvent(int priority, const char* format, ...) __attribute__((format(printf, 2, 3)));
