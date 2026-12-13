// comon.h

// #ifndef COMON_H
// #define COMON_H

#pragma once

// Alkalmazásszintű naplózás.
#ifndef DISABLE_APPLICATION_LOGGING
#define DISABLE_APPLICATION_LOGGING 0
#endif

enum LogLevel
{
    LOG_LEVEL_ERROR = 0,
    LOG_LEVEL_WARN = 1,
    LOG_LEVEL_INFO = 2,
    LOG_LEVEL_DEBUG = 3
};

// A megadott és annál fontosabb szintek jelennek meg.
#ifndef APPLICATION_LOG_LEVEL
#define APPLICATION_LOG_LEVEL LOG_LEVEL_WARN
#endif

#ifndef APPLICATION_LOG_BUFFER_SIZE
#define APPLICATION_LOG_BUFFER_SIZE 2048U
#endif

#ifndef APPLICATION_LOG_FLUSH_INTERVAL_MS
#define APPLICATION_LOG_FLUSH_INTERVAL_MS 5000UL
#endif

#ifndef UNIT_TESTING
#include "platform_compat.h"

extern ESP8266WebServer server;

void updateControllerTime();
unsigned long controllerEpochTime();

// Log fájl neve
extern const char *logFileName;

// Tartalom típus meghatározása fájlnév alapján
String getContentType(String filename);
String getFormattedDate();
String getFormattedDate(unsigned long epochTime);
#ifdef ESP32
void beginFlashLogging();
bool flashLoggingAvailable();
#endif

void createLogFile();
bool appendSpiffsFile(const String &path, const uint8_t *data, size_t length,
                      const uint8_t *tail = nullptr, size_t tailLength = 0);
void writeLogMessage(const char *format, ...);
void writeGreenLogMessage(const char *format, ...);
void flushLogBuffer(bool force = false);

#if DISABLE_APPLICATION_LOGGING
#define LOG_WRITE(...) \
    do                 \
    {                  \
    } while (0)
#else
#define LOG_WRITE(level, format, ...)              \
    do                                             \
    {                                              \
        if ((level) <= APPLICATION_LOG_LEVEL)      \
        {                                          \
            writeLogMessage(format, ##__VA_ARGS__); \
        }                                          \
    } while (0)
#endif

#define logError(format, ...) LOG_WRITE(LOG_LEVEL_ERROR, format, ##__VA_ARGS__)
#define logWarn(format, ...) LOG_WRITE(LOG_LEVEL_WARN, format, ##__VA_ARGS__)
#define logInfo(format, ...) LOG_WRITE(LOG_LEVEL_INFO, format, ##__VA_ARGS__)
#define logDebug(format, ...) LOG_WRITE(LOG_LEVEL_DEBUG, format, ##__VA_ARGS__)

#if DISABLE_APPLICATION_LOGGING
#define logGreen(...) \
    do                \
    {                 \
    } while (0)
#else
#define logGreen(format, ...)                         \
    do                                                \
    {                                                 \
        if (LOG_LEVEL_INFO <= APPLICATION_LOG_LEVEL) \
            writeGreenLogMessage(format, ##__VA_ARGS__); \
    } while (0)
#endif

// Kompatibilitás a meglévő hívásokkal: ezek INFO szintű üzenetek.
#define logMessage(format, ...) logInfo(format, ##__VA_ARGS__)

boolean sendFile(String path);

void handleLogs();

#else
// Logger funkció, az unit testhez.
#if DISABLE_APPLICATION_LOGGING && !defined(COMON_IMPLEMENTATION)
#define logMessage(...) \
    do                  \
    {                   \
    } while (0)
#else
void logMessage(const char *format, ...);
#define logGreen(format, ...) logMessage(format, ##__VA_ARGS__)
#endif

#endif
// #endif
