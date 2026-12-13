#define COMON_IMPLEMENTATION
#include "comon.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <vector>

#ifndef UNIT_TESTING
#ifdef ESP32
#include <esp_sntp.h>
#include <atomic>
#include "state_data_logger.h"
#include "system_health.h"
#else
#include <WiFiUdp.h>
#include <NTPClient.h>
#endif

namespace {
constexpr long timeOffsetSeconds = 3600;
constexpr unsigned long timeSyncIntervalMs = 600000;
#ifndef ESP32
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", timeOffsetSeconds, timeSyncIntervalMs);
#endif

int formatLogLine(char *line, size_t size, const char *message, unsigned long timestamp)
{
    const unsigned long seconds = timestamp % 86400UL;
    return snprintf(line, size, "[%02lu:%02lu:%02lu] %s",
                    seconds / 3600, (seconds / 60) % 60, seconds % 60, message);
}
}

void updateControllerTime()
{
    if (WiFi.status() != WL_CONNECTED)
        return;
#ifdef ESP32
    // Let lwIP perform DNS and NTP asynchronously instead of waiting in loopTask.
    static bool started = false;
    if (!started)
    {
        sntp_set_sync_interval(timeSyncIntervalMs);
        configTime(0, 0, "pool.ntp.org");
        started = true;
    }
#else
    timeClient.update();
#endif
}

unsigned long controllerEpochTime()
{
#ifdef ESP32
    // Keep the existing fixed offset for history timestamps and log filenames.
    return static_cast<unsigned long>(std::time(nullptr)) + timeOffsetSeconds;
#else
    return timeClient.getEpochTime();
#endif
}

// Log fájl neve
const char *logFileName = "/log.txt";
constexpr size_t MAX_TOTAL_LOG_SIZE = 10240;
char applicationLogBuffer[APPLICATION_LOG_BUFFER_SIZE + 1];
size_t applicationLogBufferLength = 0;
unsigned long applicationLogBufferStartedAt = 0;
String applicationLogBufferFile;

// Tartalom típus meghatározása fájlnév alapján
String getContentType(String filename)
{
    if (filename.endsWith(".htm"))
        return "text/html";
    else if (filename.endsWith(".html"))
        return "text/html";
    else if (filename.endsWith(".css"))
        return "text/css";
    else if (filename.endsWith(".js"))
        return "application/javascript";
    else if (filename.endsWith(".png"))
        return "image/png";
    else if (filename.endsWith(".gif"))
        return "image/gif";
    else if (filename.endsWith(".jpg"))
        return "image/jpeg";
    else if (filename.endsWith(".ico"))
        return "image/x-icon";
    else if (filename.endsWith(".xml"))
        return "text/xml";
    else if (filename.endsWith(".pdf"))
        return "application/pdf";
    else if (filename.endsWith(".zip"))
        return "application/zip";
    return "text/plain"; // Alapértelmezett típus
}

void createLogFile()
{
    File logFile = SPIFFS.open(logFileName, "a");
    if (logFile)
    {
        logFile.close();
    }
}

bool appendSpiffsFile(const String &path, const uint8_t *data, size_t length,
                      const uint8_t *tail, size_t tailLength)
{
#ifdef ESP32
    // Arduino File::close() returns void; check fclose() to catch a buffered
    // write that failed on close. SPIFFS.begin() uses the /spiffs mount point.
    const String mountedPath = String("/spiffs") + path;
    FILE *file = fopen(mountedPath.c_str(), "ab");
    if (!file)
        return false;
    const bool written = fwrite(data, 1, length, file) == length &&
        (tailLength == 0 || fwrite(tail, 1, tailLength, file) == tailLength);
    return fclose(file) == 0 && written;
#else
    File file = SPIFFS.open(path, "a");
    if (!file)
        return false;
    const bool written = file.write(data, length) == length &&
        (tailLength == 0 || file.write(tail, tailLength) == tailLength);
    file.close();
    return written;
#endif
}

namespace
{
String normalizeLogPath(const String &path)
{
    return path.startsWith("/") ? path : String("/") + path;
}

bool isLogFile(const String &name)
{
    const String path = normalizeLogPath(name);
    return path == "/log.txt" ||
           (path.startsWith("/log_") && path.endsWith(".txt"));
}

void collectLogFiles(std::vector<String> &logFiles, size_t &totalSize)
{
    totalSize = 0;
#ifdef ESP32
    File root = SPIFFS.open("/");
    File entry = root.openNextFile();
    while (entry)
    {
        const String name = normalizeLogPath(entry.name());
        if (isLogFile(name))
        {
            logFiles.push_back(name);
            totalSize += entry.size();
        }
        entry = root.openNextFile();
    }
#else
    Dir dir = SPIFFS.openDir("/");
    while (dir.next())
    {
        const String name = normalizeLogPath(dir.fileName());
        if (isLogFile(name))
        {
            logFiles.push_back(name);
            totalSize += dir.fileSize();
        }
    }
#endif
    std::sort(logFiles.begin(), logFiles.end());
}

void enforceLogStorage(size_t incomingBytes, const String &currentFile)
{
    std::vector<String> logFiles;
    size_t totalSize = 0;
    collectLogFiles(logFiles, totalSize);

    // Delete the oldest files until the new line fits into the global 10 KB
    // budget. The current file may also be removed if it is the only file left
    // and has no room for the new line.
    while (!logFiles.empty() && totalSize + incomingBytes > MAX_TOTAL_LOG_SIZE)
    {
        const String oldest = logFiles.front();
        File oldFile = SPIFFS.open(oldest, "r");
        const size_t oldSize = oldFile ? oldFile.size() : 0;
        if (oldFile)
        {
            oldFile.close();
        }
        SPIFFS.remove(oldest);
        totalSize = totalSize > oldSize ? totalSize - oldSize : 0;
        logFiles.erase(logFiles.begin());
    }

    // If one log line is larger than the complete budget, start a fresh
    // current file; it is preferable to keep the newest line than to exceed
    // the global limit.
    if (totalSize + incomingBytes > MAX_TOTAL_LOG_SIZE && SPIFFS.exists(currentFile))
    {
        SPIFFS.remove(currentFile);
    }
}

void writeLogToFile(const String &path, const uint8_t *data, size_t length)
{
    static bool retryPending = false;
    static unsigned long failedAt = 0;
    if (retryPending && millis() - failedAt < 30000UL)
        return;

#ifdef ESP32
    try
    {
#endif
        enforceLogStorage(length, path);
        retryPending = !appendSpiffsFile(path, data, length);
#ifdef ESP32
    }
    catch (const std::bad_alloc &)
    {
        retryPending = true;
    }
#endif
    if (retryPending)
    {
        failedAt = millis();
        // The text was already printed on serial. Do not log a flash error to flash.
        Serial.printf("SPIFFS text log write failed: %s; retry in 30 s\n", path.c_str());
    }
}
}

String getFormattedDate(unsigned long timestamp)
{
    const time_t epochTime = static_cast<time_t>(timestamp);
    tm calendar{};
    char dateStr[11] = "1970-01-01";
    if (gmtime_r(&epochTime, &calendar))
    {
        snprintf(dateStr, sizeof(dateStr), "%04d-%02d-%02d",
                 calendar.tm_year + 1900, calendar.tm_mon + 1, calendar.tm_mday);
    }
    return String(dateStr);
}

String getFormattedDate()
{
    return getFormattedDate(controllerEpochTime());
}

namespace
{
constexpr size_t logLineCapacity = 560;
struct LogLine
{
    unsigned long timestamp;
    bool green;
    char text[logLineCapacity];
};

String getLogFileName(unsigned long timestamp = controllerEpochTime())
{
    return String("/log_") + getFormattedDate(timestamp) + ".txt";
}

void flushBufferedLog(bool force)
{
    if (applicationLogBufferLength == 0 ||
        (!force && millis() - applicationLogBufferStartedAt < APPLICATION_LOG_FLUSH_INTERVAL_MS))
        return;

    writeLogToFile(applicationLogBufferFile, reinterpret_cast<const uint8_t *>(applicationLogBuffer),
                   applicationLogBufferLength);
    applicationLogBufferLength = 0;
    applicationLogBufferStartedAt = 0;
    applicationLogBufferFile = "";
}

void printLogLine(const LogLine &line)
{
    if (line.green)
        Serial.print("\033[32m");
    Serial.print(line.text);
    if (line.green)
        Serial.print("\033[0m");
}

void storeLogLine(const LogLine &line)
{
    printLogLine(line);
    const size_t length = strlen(line.text);
    const String path = getLogFileName(line.timestamp);
    if (applicationLogBufferLength > 0 &&
        (applicationLogBufferFile != path || length > APPLICATION_LOG_BUFFER_SIZE - applicationLogBufferLength))
        flushBufferedLog(true);

    if (length > APPLICATION_LOG_BUFFER_SIZE)
    {
        writeLogToFile(path, reinterpret_cast<const uint8_t *>(line.text), length);
        return;
    }
    if (applicationLogBufferLength == 0)
    {
        applicationLogBufferFile = path;
        applicationLogBufferStartedAt = millis();
    }
    memcpy(applicationLogBuffer + applicationLogBufferLength, line.text, length);
    applicationLogBufferLength += length;
}

#ifdef ESP32
constexpr unsigned long loggingStallMs = 10000UL;
QueueHandle_t logLines = nullptr;
std::atomic<bool> loggingStarted{false};
std::atomic<bool> flushRequested{false};
std::atomic<unsigned long> lastLoggingProgress{0};

void flashLoggingTask(void *)
{
    unsigned long lastStorageCheck = millis() - loggingStallMs;
    for (;;)
    {
        lastLoggingProgress.store(millis());
        LogLine line;
        if (xQueueReceive(logLines, &line, pdMS_TO_TICKS(100)) == pdTRUE)
            storeLogLine(line);

        stateDataLogger.processPending();
        const bool force = uxQueueMessagesWaiting(logLines) == 0 && flushRequested.exchange(false);
        flushBufferedLog(force);

        if (millis() - lastStorageCheck >= loggingStallMs)
        {
            const size_t total = SPIFFS.totalBytes();
            const size_t used = SPIFFS.usedBytes();
            setHealthCondition(HEALTH_FLASH_LOW, total == 0 || used >= total || total - used < total / 10);
            lastStorageCheck = millis();
        }
        // Give the scheduler a chance to run other tasks even with a full queue.
        vTaskDelay(1);
    }
}
#endif

void submitLogMessage(bool green, const char *format, va_list arguments)
{
    char message[512];
    if (vsnprintf(message, sizeof(message), format, arguments) < 0)
        return;

    LogLine line{};
    line.timestamp = controllerEpochTime();
    line.green = green;
    if (formatLogLine(line.text, sizeof(line.text), message, line.timestamp) <= 0)
        return;

#ifdef ESP32
    if (!loggingStarted.load())
        printLogLine(line); // Boot or worker allocation failure: never write flash here.
    else if (flashLoggingAvailable())
        xQueueSend(logLines, &line, 0);
#else
    storeLogLine(line);
    flushBufferedLog(false);
#endif
}
}

#ifdef ESP32
void beginFlashLogging()
{
    logLines = xQueueCreate(8, sizeof(LogLine));
    lastLoggingProgress.store(millis());
    if (logLines && xTaskCreate(flashLoggingTask, "flash_log", 6144, nullptr, 1, nullptr) == pdPASS)
    {
        loggingStarted.store(true);
        return;
    }
    if (logLines)
        vQueueDelete(logLines);
    Serial.println("Flash logging task unavailable; running without flash logs");
}

bool flashLoggingAvailable()
{
    // Load the heartbeat first so a concurrent update cannot make the age wrap.
    const unsigned long progress = lastLoggingProgress.load();
    return loggingStarted.load() && millis() - progress < loggingStallMs;
}
#endif

void writeLogMessage(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    submitLogMessage(false, format, arguments);
    va_end(arguments);
}

void writeGreenLogMessage(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    submitLogMessage(true, format, arguments);
    va_end(arguments);
}

void flushLogBuffer(bool force)
{
#ifdef ESP32
    if (force)
        flushRequested.store(true);
#else
    flushBufferedLog(force);
#endif
}

boolean sendFile(String path)
{
    path = normalizeLogPath(path);
    File file = SPIFFS.open(path, "r");
    // ESP32 SPIFFS can return a directory handle for a missing file path.
    if (!file || file.isDirectory())
    {
        return false;
    }

    // Fájl méretének ellenőrzése és tartalom küldése
    String contentType = getContentType(path); // Tartalom típus meghatározása
    server.streamFile(file, contentType);
    file.close();
    return true;
}

void handleLogs()
{

    if (server.hasArg("act"))
    {
        String fileName = getLogFileName();

        if (!sendFile(fileName))
        {
            server.send(404, "text/plain", "File Not Found");
        }
        return;
    }

    // /logs?name=filename.txt  → fájl tartalma
    if (server.hasArg("name"))
    {
        String fileName = server.arg("name");

        if (!sendFile(fileName))
        {
            server.send(404, "text/plain", "File Not Found");
        }
        return;
    }

    // Ha nincs name paraméter → listázzuk a /log mappát
    String json = "[";
    bool first = true;

#ifdef ESP32
    File root = SPIFFS.open("/");
    File entry = root.openNextFile();
    while (entry)
    {
        if (!first)
            json += ",";
        first = false;
        json += "\"" + String(entry.name()) + "\"";
        entry = root.openNextFile();
    }
#else
    Dir dir = SPIFFS.openDir("/");
    while (dir.next())
    {
        if (!first)
            json += ",";
        first = false;

        json += "\"" + dir.fileName() + "\"";
    }
#endif

    json += "]";

    server.send(200, "application/json", json);
}

#else
void logMessage(const char *format, ...)
{
}

#endif
