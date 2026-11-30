// Minimal logger for buffer-processing tests; no GUI or logging thread is started.
#include "../../system/log.h"
Log *logThread = nullptr;
int debug = 0;
Log::Log() = default;
Log::~Log() = default;
void Log::run() {}
void Log::appendText(QString) {}
void Log::appendLogText(const QString &, int) {}
void Log::appendLogError(const QString &message, int) { qWarning("%s", qPrintable(message)); }
void Log::appendDebugError(const char *, ...) {}
void Log::terminated() {}
