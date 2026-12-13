#pragma once

#include "platform_compat.h"
#include <FS.h>
#include <map>
#include <string>
#include <vector>
#ifdef ESP32
#include <atomic>
#include <freertos/queue.h>
#include <mutex>
#endif

#ifndef STATE_LOG_TEMP_THRESHOLD_C
#define STATE_LOG_TEMP_THRESHOLD_C 0.1f
#endif

#ifndef STATE_LOG_MIN_CAPTURE_INTERVAL_MS
#define STATE_LOG_MIN_CAPTURE_INTERVAL_MS 1000UL
#endif

// Binary state history. Values are encoded as uint8_t or IEEE-754 float32;
// field names are stored only in schema records, never in every sample.
class StateDataLogger
{
public:
    static constexpr float TEMPERATURE_CHANGE_THRESHOLD_C = STATE_LOG_TEMP_THRESHOLD_C;
    static constexpr unsigned long MIN_CAPTURE_INTERVAL_MS = STATE_LOG_MIN_CAPTURE_INTERVAL_MS;

    void begin();
    void capture();
#ifdef ESP32
    void processPending();
#endif

    void handleGet();
    void handleRawGet();
    void handleDelete();
    void handleList();
    void handleHistoryFileList();

    static uint16_t crc16(const uint8_t *data, size_t length);

private:
    enum ValueType : uint8_t
    {
        UINT8_VALUE = 1,
        FLOAT32_VALUE = 2
    };

    struct Field
    {
        uint16_t id;
        ValueType type;
        bool temperature;
        std::string key;
        uint8_t u8;
        float f32;
    };

    struct StoredValue
    {
        ValueType type;
        uint8_t u8;
        float f32;
    };

    std::vector<Field> fields;
    std::map<uint16_t, StoredValue> previousValues;
    std::string schemaSignature;
    std::string writtenSchemaSignature;
    String activeFile;
    String failedFile;
    unsigned long lastCaptureMs = 0;
    unsigned long lastSpaceCheckMs = 0;
    unsigned long lastWriteFailureMs = 0;
    bool writeRetryPending = false;
    uint32_t previousTimestamp = 0;
    int32_t previousDelta = 0;
    bool hasTimestamp = false;
    bool started = false;
#ifdef ESP32
    struct PendingSample
    {
        std::vector<Field> fields;
        uint32_t timestamp;
    };
    QueueHandle_t samples = nullptr;
    std::mutex historyMutex;
    std::atomic<unsigned int> rawDownloads{0};
#endif

    void collectFields(std::vector<Field> &snapshot);
    void storeSample(uint32_t timestamp);
    bool ensureFile(const String &date);
    bool writeSchema();
    bool writeSample(const std::vector<const Field *> &changed, uint32_t timestamp);
    void pauseAfterWriteFailure(const char *operation);
    String fileNameForDate(const String &date) const;
    String currentDate() const;
    bool validDate(const String &date) const;
    void resetHistory();
    void handleGetImpl();

    static uint8_t stateCode(const char *value);
    static const char *stateName(uint8_t code);
    static bool valuesEqual(const Field &field, const StoredValue &oldValue);
    static void appendU16(std::vector<uint8_t> &buffer, uint16_t value);
    static void appendU32(std::vector<uint8_t> &buffer, uint32_t value);
};

extern StateDataLogger stateDataLogger;
