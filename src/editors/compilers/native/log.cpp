#include "../../../xrCore/xrCore.h"
#include "../xrForms/cl_log.h"
#include <cstdarg>
#include <cstdio>

namespace {
void message(const char* format, va_list args) {
    char buffer[4096];
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    Msg("%s", buffer);
}
}
void clMsg(const char* format, ...) { va_list args; va_start(args, format); message(format, args); va_end(args); }
void Status(const char* format, ...) { va_list args; va_start(args, format); message(format, args); va_end(args); }
void StatusNoMsg(const char*, ...) {}
void AditionalData(const char*, ...) {}
void Phase(const char* name) { Msg("* %s", name); }
void Progress(float) {}
