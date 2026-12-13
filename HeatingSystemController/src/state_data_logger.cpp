#include "state_data_logger.h"

#include "app_globals.h"
#include "comon.h"
#include "HeatingSystemElements/HeatingElement.h"
#include "HeatingSystemElements/Sensor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>

StateDataLogger stateDataLogger;
constexpr float StateDataLogger::TEMPERATURE_CHANGE_THRESHOLD_C;
constexpr unsigned long StateDataLogger::MIN_CAPTURE_INTERVAL_MS;

namespace
{
constexpr uint8_t RECORD_SCHEMA = 1;
constexpr uint8_t RECORD_SAMPLE = 2;
constexpr uint8_t SAMPLE_ABSOLUTE_TIMESTAMP = 0;
constexpr uint8_t SAMPLE_DELTA_OF_DELTA = 1;
constexpr size_t MAX_STATE_LOG_FRAME_SIZE = 4096U;
constexpr size_t MAX_STATE_LOG_FILE_SIZE = 64U * 1024U;
constexpr uint8_t stateLogHeader[] = {'H', 'L', 'O', 'G', 1, 0, 0, 0};
constexpr size_t MAX_STATE_HISTORY_RESPONSE_SIZE = 48U * 1024U;
constexpr size_t STATE_LOG_MIN_FREE_BYTES = 64U * 1024U;

String stateLogSegmentName(const String &date, unsigned int segment)
{
    if (segment == 0)
        return String("/state_") + date + ".bin";
    char suffix[12];
    snprintf(suffix, sizeof(suffix), "_%02u.bin", segment);
    return String("/state_") + date + suffix;
}

void removeOldStateLogs(const String &protectedFile)
{
#ifdef ESP32
    const size_t total = SPIFFS.totalBytes();
    // SPIFFS needs spare pages for garbage collection, not just the next frame.
    const size_t reserve = std::min(total, std::max(STATE_LOG_MIN_FREE_BYTES, total / 4));
    if (total == 0 || SPIFFS.usedBytes() <= total - reserve)
        return;

    std::vector<String> candidates;
    File root = SPIFFS.open("/");
    for (File entry = root.openNextFile(); entry; entry = root.openNextFile())
    {
        String name = entry.name();
        if (!name.startsWith("/"))
            name = String("/") + name;
        if (name.startsWith("/state_") && name.endsWith(".bin") && name != protectedFile)
            candidates.push_back(name);
        entry.close();
    }
    root.close();

    // Enumerate once: rescanning a crowded partition after every deletion
    // keeps the loop task occupied precisely when SPIFFS is already slow.
    std::sort(candidates.begin(), candidates.end());
    for (const String &oldest : candidates)
    {
        if (SPIFFS.usedBytes() <= total - reserve)
            break;
        File oldFile = SPIFFS.open(oldest, "r");
        const size_t oldSize = oldFile ? oldFile.size() : 0;
        oldFile.close();
        if (!SPIFFS.remove(oldest))
            break;
        logWarn("Regi state history torolve: %s (%u byte)\n",
                oldest.c_str(), static_cast<unsigned>(oldSize));
    }
#endif
}

bool appendFrame(const String &path, uint8_t type, const std::vector<uint8_t> &payload)
{
    if (payload.size() > MAX_STATE_LOG_FRAME_SIZE)
        return false;
    const uint16_t length = static_cast<uint16_t>(payload.size());
    const uint16_t crc = StateDataLogger::crc16(payload.data(), payload.size());
    const uint8_t header[] = {type, static_cast<uint8_t>(length & 0xff),
        static_cast<uint8_t>((length >> 8) & 0xff), static_cast<uint8_t>(crc & 0xff),
        static_cast<uint8_t>((crc >> 8) & 0xff)};
    return appendSpiffsFile(path, header, sizeof(header), payload.data(), length);
}

uint16_t readU16(const uint8_t *data)
{
    return static_cast<uint16_t>(data[0]) |
           static_cast<uint16_t>(data[1]) << 8;
}

uint32_t readU32(const uint8_t *data)
{
    return static_cast<uint32_t>(data[0]) |
           static_cast<uint32_t>(data[1]) << 8 |
           static_cast<uint32_t>(data[2]) << 16 |
           static_cast<uint32_t>(data[3]) << 24;
}

void appendSignedVarInt(std::vector<uint8_t> &buffer, int32_t value)
{
    uint32_t encoded = (static_cast<uint32_t>(value) << 1) ^
                       static_cast<uint32_t>(value >> 31);
    while (encoded >= 0x80)
    {
        buffer.push_back(static_cast<uint8_t>(encoded) | 0x80);
        encoded >>= 7;
    }
    buffer.push_back(static_cast<uint8_t>(encoded));
}

bool readSignedVarInt(const std::vector<uint8_t> &buffer, size_t &offset, int32_t &value)
{
    uint32_t encoded = 0;
    uint8_t shift = 0;
    while (offset < buffer.size() && shift <= 28)
    {
        const uint8_t byte = buffer[offset++];
        encoded |= static_cast<uint32_t>(byte & 0x7f) << shift;
        if ((byte & 0x80) == 0)
        {
            value = static_cast<int32_t>((encoded >> 1) ^
                                         static_cast<uint32_t>(-static_cast<int32_t>(encoded & 1)));
            return true;
        }
        shift += 7;
    }
    return false;
}

float readFloat(const uint8_t *data)
{
    float value;
    memcpy(&value, data, sizeof(value));
    return value;
}

void appendJsonString(String &output, const String &value)
{
    output += '"';
    for (size_t i = 0; i < value.length(); ++i)
    {
        const char c = value[i];
        if (c == '"' || c == '\\')
        {
            String escaped("\\");
            escaped += c;
            output += escaped;
        }
        else
        {
            String escaped(c);
            output += escaped;
        }
    }
    output += '"';
}
}

void StateDataLogger::begin()
{
#ifdef ESP32
    samples = xQueueCreate(4, sizeof(PendingSample *));
    started = samples != nullptr;
    if (!started)
        Serial.println("State history queue unavailable; skipping state logging");
#else
    started = true;
#endif
    resetHistory();
}

void StateDataLogger::resetHistory()
{
    fields.clear();
    previousValues.clear();
    schemaSignature.clear();
    writtenSchemaSignature.clear();
    activeFile = "";
    previousTimestamp = 0;
    previousDelta = 0;
    hasTimestamp = false;
}

String StateDataLogger::currentDate() const
{
    return getFormattedDate();
}

String StateDataLogger::fileNameForDate(const String &date) const
{
    return String("/state_") + date + ".bin";
}

bool StateDataLogger::validDate(const String &date) const
{
    if (date.length() != 10 || date[4] != '-' || date[7] != '-')
    {
        return false;
    }
    for (size_t i = 0; i < date.length(); ++i)
    {
        if (i == 4 || i == 7)
            continue;
        if (date[i] < '0' || date[i] > '9')
            return false;
    }
    return true;
}

void StateDataLogger::collectFields(std::vector<Field> &fields)
{
    fields.clear();

    for (const auto &pair : IOMap)
    {
        Field field{};
        field.type = UINT8_VALUE;
        field.temperature = false;
        field.key = "io/" + std::to_string(pair.first);
        field.u8 = static_cast<uint8_t>(pair.second);
        fields.push_back(field);
    }

    for (const auto &pair : Sensor::SensorsValue)
    {
        if (!std::isfinite(pair.second)) continue;
        Field field{};
        field.type = FLOAT32_VALUE;
        field.temperature = true;
        field.key = "sensor/" + pair.first;
        field.f32 = pair.second;
        fields.push_back(field);
    }

    for (const auto &element : HeatingElement::ElementsStateMap)
    {
        for (const auto &state : element.second)
        {
            Field field{};
            field.key = "state/" + element.first + "/" + state.first;
            field.temperature = false;

            if (state.first == "HT")
            {
                field.type = FLOAT32_VALUE;
                field.f32 = static_cast<float>(strtod(state.second.data(), nullptr));
            }
            else
            {
                field.type = UINT8_VALUE;
                field.u8 = stateCode(state.second.data());
            }
            fields.push_back(field);
        }
    }

}

bool StateDataLogger::ensureFile(const String &date)
{
    const String datePrefix = String("/state_") + date;

    // Normál mintavételnél az aktív szegmens már ismert. Ne szkenneljük végig
    // minden loop-ciklusban az összes history fájlt, mert sok 60 KiB-os
    // szegmensnél a SPIFFS műveletei blokkolhatják a loopTask watchdogját.
    if (!activeFile.isEmpty() && activeFile.startsWith(datePrefix))
    {
        File current = SPIFFS.open(activeFile, "r");
        if (current)
        {
            const size_t size = current.size();
            current.close();
            if (size >= sizeof(stateLogHeader) && size < MAX_STATE_LOG_FILE_SIZE - MAX_STATE_LOG_FRAME_SIZE)
                return true;
        }
    }

    // Csak akkor jutunk ide, ha dátumváltás történt, az aktív fájl hiányzik,
    // vagy a jelenlegi szegmens elérte a rotációs küszöböt.
    String fileName;
    unsigned int segment = 0;
    // Do not append behind a partially written frame. Subsequent failures
    // advance monotonically past every failed segment in this session.
    if (failedFile.startsWith(datePrefix))
    {
        const String suffix = failedFile.substring(datePrefix.length());
        segment = suffix.startsWith("_") ?
            static_cast<unsigned int>(suffix.substring(1).toInt()) + 1U : 1U;
    }
    while (true)
    {
        fileName = stateLogSegmentName(date, segment);
        if (fileName == failedFile)
        {
            ++segment;
            continue;
        }
        if (!SPIFFS.exists(fileName))
            break;
        File existing = SPIFFS.open(fileName, "r");
        const size_t size = existing ? existing.size() : MAX_STATE_LOG_FILE_SIZE;
        existing.close();
        if (size == 0 || (size >= sizeof(stateLogHeader) && size < MAX_STATE_LOG_FILE_SIZE - MAX_STATE_LOG_FRAME_SIZE))
            break;
        ++segment;
    }

    const bool fileChanged = activeFile != fileName;
    activeFile = fileName;
    removeOldStateLogs(activeFile);
    File file = SPIFFS.open(activeFile, "r");
    const size_t size = file ? file.size() : 0;
    file.close();
    if (fileChanged || size == 0)
    {
        writtenSchemaSignature.clear();
        previousValues.clear();
        // A rotált szegmens önálló history-fájl, ezért az első mintának
        // abszolút időbélyeggel kell indulnia, nem az előző fájl deltaidejével.
        previousTimestamp = 0;
        previousDelta = 0;
        hasTimestamp = false;
    }
    if (size > 0)
        return size >= sizeof(stateLogHeader);
    return appendSpiffsFile(activeFile, stateLogHeader, sizeof(stateLogHeader));
}

bool StateDataLogger::writeSchema()
{
    std::vector<uint8_t> payload;
    appendU32(payload, 1); // schema version; records remain self-describing
    appendU16(payload, static_cast<uint16_t>(fields.size()));
    for (const Field &field : fields)
    {
        appendU16(payload, field.id);
        payload.push_back(static_cast<uint8_t>(field.type));
        payload.push_back(static_cast<uint8_t>(field.key.size()));
        payload.insert(payload.end(), field.key.begin(), field.key.end());
    }
    return appendFrame(activeFile, RECORD_SCHEMA, payload);
}

bool StateDataLogger::writeSample(const std::vector<const Field *> &changed, uint32_t timestamp)
{
    if (changed.empty())
        return true;

    std::vector<uint8_t> payload;
    const uint8_t mode = hasTimestamp ? SAMPLE_DELTA_OF_DELTA : SAMPLE_ABSOLUTE_TIMESTAMP;
    payload.push_back(mode);

    if (!hasTimestamp)
    {
        appendU32(payload, timestamp);
    }
    else
    {
        const int32_t delta = static_cast<int32_t>(timestamp - previousTimestamp);
        appendSignedVarInt(payload, delta - previousDelta);
    }
    appendU16(payload, static_cast<uint16_t>(changed.size()));

    for (const Field *field : changed)
    {
        appendU16(payload, field->id);
        payload.push_back(static_cast<uint8_t>(field->type));
        if (field->type == FLOAT32_VALUE)
        {
            const uint8_t *raw = reinterpret_cast<const uint8_t *>(&field->f32);
            payload.insert(payload.end(), raw, raw + sizeof(float));
        }
        else
        {
            payload.push_back(field->u8);
        }
    }

    if (!appendFrame(activeFile, RECORD_SAMPLE, payload))
        return false;
    for (const Field *field : changed)
    {
        StoredValue value{};
        value.type = field->type;
        value.u8 = field->u8;
        value.f32 = field->f32;
        previousValues[field->id] = value;
    }
    if (hasTimestamp)
        previousDelta = static_cast<int32_t>(timestamp - previousTimestamp);
    previousTimestamp = timestamp;
    hasTimestamp = true;
    return true;
}

void StateDataLogger::pauseAfterWriteFailure(const char *operation)
{
    failedFile = activeFile;
    resetHistory();
    lastWriteFailureMs = millis();
    writeRetryPending = true;
    Serial.printf("SPIFFS state log %s failed: %s; retry in 30 s\n", operation, failedFile.c_str());
}

void StateDataLogger::capture()
{
    if (!started || millis() - lastCaptureMs < MIN_CAPTURE_INTERVAL_MS)
        return;
    lastCaptureMs = millis();
    const uint32_t timestamp = controllerEpochTime();
#ifdef ESP32
    if (!flashLoggingAvailable() || uxQueueSpacesAvailable(samples) == 0)
        return;
    try
    {
        std::unique_ptr<PendingSample> snapshot(new PendingSample);
        snapshot->timestamp = timestamp;
        collectFields(snapshot->fields);
        PendingSample *queued = snapshot.get();
        if (xQueueSend(samples, &queued, 0) == pdTRUE)
            snapshot.release();
    }
    catch (const std::bad_alloc &)
    {
        // History is best-effort; do not interrupt control on heap pressure.
    }
#else
    collectFields(fields);
    storeSample(timestamp);
#endif
}

#ifdef ESP32
void StateDataLogger::processPending()
{
    PendingSample *queued = nullptr;
    if (!samples || xQueueReceive(samples, &queued, 0) != pdTRUE)
        return;
    std::unique_ptr<PendingSample> snapshot(queued);
    std::unique_lock<std::mutex> lock(historyMutex, std::try_to_lock);
    if (!lock || rawDownloads.load() != 0)
        return;
    try
    {
        fields = std::move(snapshot->fields);
        storeSample(snapshot->timestamp);
    }
    catch (const std::bad_alloc &)
    {
        pauseAfterWriteFailure("allocation");
    }
}
#endif

void StateDataLogger::storeSample(uint32_t timestamp)
{
    if (writeRetryPending && millis() - lastWriteFailureMs < 30000UL)
        return;
    writeRetryPending = false;
    if (fields.empty())
        return;
    const String date = getFormattedDate(timestamp);
    std::sort(fields.begin(), fields.end(), [](const Field &left, const Field &right)
              { return left.key < right.key; });
    schemaSignature.clear();
    uint16_t id = 1;
    for (Field &field : fields)
    {
        field.id = id++;
        schemaSignature += field.key;
        schemaSignature += static_cast<char>(field.type);
        schemaSignature += '|';
    }

    // Reclaim space also while appending to the current segment.
    if (millis() - lastSpaceCheckMs >= 10000UL)
    {
        removeOldStateLogs(activeFile);
        lastSpaceCheckMs = millis();
    }
    if (!ensureFile(date))
    {
        pauseAfterWriteFailure("open/header");
        return;
    }
    if (writtenSchemaSignature != schemaSignature)
    {
        if (!writeSchema())
        {
            pauseAfterWriteFailure("schema write");
            return;
        }
        writtenSchemaSignature = schemaSignature;
        previousValues.clear();
    }

    std::vector<const Field *> changed;
    for (const Field &field : fields)
    {
        const auto old = previousValues.find(field.id);
        if (old == previousValues.end() || !valuesEqual(field, old->second))
        {
            changed.push_back(&field);
        }
    }
    if (!writeSample(changed, timestamp))
        pauseAfterWriteFailure("sample write");
}

bool StateDataLogger::valuesEqual(const Field &field, const StoredValue &oldValue)
{
    if (field.type != oldValue.type)
        return false;
    if (field.type == FLOAT32_VALUE)
    {
        if (field.temperature)
            return fabsf(field.f32 - oldValue.f32) < TEMPERATURE_CHANGE_THRESHOLD_C;
        return field.f32 == oldValue.f32;
    }
    return field.u8 == oldValue.u8;
}

uint8_t StateDataLogger::stateCode(const char *value)
{
    static const char *const names[] = {
        "COOLD", "RETOUR_PROTECTION", "HEATING", "OVERHEATED", "PREHEAT_FROM_PUFFER",
        "CHARGE", "DISCHARGE", "FULL_CHARGED", "FULL_DISCHARGED", "STANDBY",
        "STATE_STANDBY", "STATE_WAITING_FOR_HEATING", "STATE_RECEIVING_HEATING",
        "STATE_FAULT", "CHARGING_BUFFER", "CHARGING_BUFFER_AND_HEATING",
        "DISCHARGING_BUFFER_AND_HEATING", "PREHEATING_BOILER", "FAULT", "true", "false", "COOLING_FROM_PUFFER", "COOLING_BOILER"};
    for (uint8_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    {
        if (strcmp(value, names[i]) == 0)
            return i + 1;
    }
    uint8_t hash = 0;
    for (const char *cursor = value; *cursor; ++cursor)
        hash = static_cast<uint8_t>(hash * 33U + static_cast<uint8_t>(*cursor));
    return hash == 0 ? 255 : hash;
}

const char *StateDataLogger::stateName(uint8_t code)
{
    static const char *const names[] = {
        "COOLD", "RETOUR_PROTECTION", "HEATING", "OVERHEATED", "PREHEAT_FROM_PUFFER",
        "CHARGE", "DISCHARGE", "FULL_CHARGED", "FULL_DISCHARGED", "STANDBY",
        "STATE_STANDBY", "STATE_WAITING_FOR_HEATING", "STATE_RECEIVING_HEATING",
        "STATE_FAULT", "CHARGING_BUFFER", "CHARGING_BUFFER_AND_HEATING",
        "DISCHARGING_BUFFER_AND_HEATING", "PREHEATING_BOILER", "FAULT", "true", "false", "COOLING_FROM_PUFFER", "COOLING_BOILER"};
    return code >= 1 && code <= sizeof(names) / sizeof(names[0]) ? names[code - 1] : nullptr;
}

void StateDataLogger::handleGet()
{
    try
    {
        handleGetImpl();
    }
    catch (const std::exception &error)
    {
        logError("State history feldolgozasi hiba: %s\n", error.what());
        server.send(500, "application/json", "{\"error\":\"Invalid or too large state history record\"}");
    }
    catch (...)
    {
        logError("Ismeretlen state history feldolgozasi hiba.\n");
        server.send(500, "application/json", "{\"error\":\"State history processing failed\"}");
    }
}

void StateDataLogger::handleRawGet()
{
    String date = server.hasArg("date") ? server.arg("date") : currentDate();
    String fileName;
    if (server.hasArg("name"))
    {
        fileName = server.arg("name");
        const bool validPrefix = fileName.startsWith("/state_");
        const bool validSuffix = fileName.endsWith(".bin");
        const bool validPath = fileName.indexOf("/") == 0 && fileName.indexOf("/", 1) < 0;
        if (!validPrefix || !validSuffix || !validPath || fileName.length() < 21)
        {
            server.send(400, "application/json", "{\"error\":\"invalid state history file name\"}");
            return;
        }
        date = fileName.substring(7, 17);
    }

    if (!validDate(date))
    {
        server.send(400, "application/json", "{\"error\":\"date must be YYYY-MM-DD\"}");
        return;
    }

    if (fileName.isEmpty())
        fileName = fileNameForDate(date);
#ifdef ESP32
    std::unique_lock<std::mutex> lock(historyMutex, std::try_to_lock);
    if (!lock)
    {
        server.send(503, "application/json", "{\"error\":\"state history busy\"}");
        return;
    }
#endif
    File file = SPIFFS.open(fileName, "r");
    if (!file)
    {
        const String error = String("{\"error\":\"state log not found\",\"file\":\"") + fileName + "\"}";
        server.send(404, "application/json", error);
        return;
    }

    server.sendHeader("Cache-Control", "no-store");
#ifdef ESP32
    struct RawDownloadContext
    {
        File file;
        std::atomic<unsigned int> &activeDownloads;
        explicit RawDownloadContext(std::atomic<unsigned int> &downloads) : activeDownloads(downloads)
        {
            ++activeDownloads;
        }
        ~RawDownloadContext()
        {
            file.close();
            --activeDownloads;
        }
    };
    auto context = std::make_shared<RawDownloadContext>(rawDownloads);
    // A callback-owned independent handle is required. Sharing the handler's
    // File object and then destroying it can invalidate the async response.
    context->file = SPIFFS.open(fileName, "r");
    file.close();
    if (!context->file)
    {
        server.send(500, "application/json", "{\"error\":\"failed to open raw state history\"}");
        return;
    }
    AsyncWebServerResponse *response = server.currentRequest()->beginChunkedResponse(
        "application/octet-stream",
        [context](uint8_t *buffer, size_t maxLen, size_t) -> size_t
        {
            if (!context->file)
                return 0;
            const size_t bytesRead = context->file.read(buffer, maxLen);
            if (bytesRead == 0)
                context->file.close();
#ifdef ESP32
            else
            {
                // A chunked response callback az async_tcp taskban fut. A
                // SPIFFS olvasás után adjuk vissza a CPU-t, különben egy nagyobb
                // bináris fájl letöltése task watchdog resetet okozhat.
                delay(1);
            }
#endif
            return bytesRead;
        });
    response->addHeader("Content-Disposition", String("attachment; filename=state_") + date + ".bin");
    server.sendResponse(response);
#else
    server.sendHeader("Content-Disposition", String("attachment; filename=state_") + date + ".bin");
    server.streamFile(file, "application/octet-stream");
    file.close();
#endif
}

void StateDataLogger::handleGetImpl()
{
    // Védelmi ág arra az esetre, ha egy webszerver-implementáció a rövidebb
    // /state-history route-ot választaná a /state-history/files helyett.
    if (server.uri() == "/state-history/files")
    {
        handleList();
        return;
    }

    const String date = server.hasArg("date") ? server.arg("date") : currentDate();
    if (!validDate(date))
    {
        server.send(400, "application/json", "{\"error\":\"date must be YYYY-MM-DD\"}");
        return;
    }

    const String fileName = fileNameForDate(date);
    File file = SPIFFS.open(fileName, "r");
    if (!file)
    {
        String error = String("{\"error\":\"state log not found\",\"file\":\"") + fileName + "\"}";
        server.send(404, "application/json", error);
        return;
    }

#ifdef ESP32
    // A handler is invoked from the AsyncTCP task. Do not scan a large history
    // file there: even a bounded response would still block that task while
    // parsing and writing the temporary response file.
    if (static_cast<size_t>(file.size()) > MAX_STATE_LOG_FILE_SIZE)
    {
        const size_t fileSize = static_cast<size_t>(file.size());
        file.close();
        logWarn("State history tul nagy: %u byte\n", static_cast<unsigned>(fileSize));
        server.send(413, "application/json", "{\"error\":\"state history too large\"}");
        return;
    }
#endif

#ifdef ESP32
    // A teljes JSON-válasz nem kerülhet a heapre: nagy Plot3 history esetén ez
    // std::bad_alloc-ot okoz. Előbb SPIFFS-fájlba írjuk, majd az AsyncWebServer
    // fájlstreamként küldi ki.
    AsyncWebServerRequest *request = server.currentRequest();
    const String responseFileName = "/.state-history-response.json";
    if (SPIFFS.exists(responseFileName))
        SPIFFS.remove(responseFileName);
    File responseFile = SPIFFS.open(responseFileName, "w");
    if (request == nullptr || !responseFile)
    {
        file.close();
        server.send(500, "application/json", "{\"error\":\"Failed to create history response\"}");
        return;
    }
    responseFile.print("[");
#else
    // send() only starts the response; sendContent() appends the complete JSON
    // stream. Passing '[' as the body would advertise a one-byte response on
    // some ESP8266 WebServer versions and Postman would show an empty body.
    server.send(200, "application/json", "");
    server.sendContent("[");
#endif
    bool firstSample = true;
    size_t samplesProcessed = 0;
    size_t framesProcessed = 0;
    bool responseLimitReached = false;
    std::map<uint16_t, std::string> keyById;
    std::map<uint16_t, ValueType> typeById;
    uint32_t timestamp = 0;
    int32_t previousDeltaRead = 0;
    bool hasTimestampRead = false;

    uint8_t header[8];
    const size_t headerBytes = file.read(header, sizeof(header));
    if (headerBytes != sizeof(header))
    {
        file.close();
#ifdef ESP32
        responseFile.print("]");
        responseFile.close();
        struct HistoryChunkContext
        {
            File file;
        };
        auto context = std::make_shared<HistoryChunkContext>();
        context->file = SPIFFS.open(responseFileName, "r");
        AsyncWebServerResponse *response = request->beginChunkedResponse(
            "application/json",
            [context](uint8_t *buffer, size_t maxLen, size_t) -> size_t
            {
                if (!context->file)
                    return 0;
                const size_t bytesRead = context->file.read(buffer, maxLen);
                if (bytesRead == 0)
                    context->file.close();
                return bytesRead;
            });
        server.sendResponse(response);
#else
        server.sendContent("]");
#endif
        return;
    }
    // Older firmware versions could write the first schema record at offset 0
    // and therefore omit the HLOG header. Read those files as frame streams.
    if (memcmp(header, "HLOG", 4) != 0)
    {
        file.seek(0, SeekSet);
    }

    while (file.available())
    {
        uint8_t frameHeader[5];
        if (file.read(frameHeader, sizeof(frameHeader)) != sizeof(frameHeader))
            break;
        const uint8_t recordType = frameHeader[0];
        const uint16_t length = readU16(frameHeader + 1);
        const uint16_t expectedCrc = readU16(frameHeader + 3);
        if (length > MAX_STATE_LOG_FRAME_SIZE ||
            static_cast<size_t>(file.available()) < length)
        {
            logWarn("State history hibas frame meret: %u\n", length);
            break;
        }
        std::vector<uint8_t> payload(length);
        if (file.read(payload.data(), length) != length || crc16(payload.data(), length) != expectedCrc)
            break;

        if (recordType == RECORD_SCHEMA && length >= 6)
        {
            size_t offset = 4;
            const uint16_t count = readU16(payload.data() + offset);
            offset += 2;
            keyById.clear();
            typeById.clear();
            for (uint16_t i = 0; i < count && offset + 4 <= length; ++i)
            {
                const uint16_t id = readU16(payload.data() + offset);
                const ValueType type = static_cast<ValueType>(payload[offset + 2]);
                const uint8_t keyLength = payload[offset + 3];
                offset += 4;
                if (offset + keyLength > length)
                    break;
                keyById[id] = std::string(reinterpret_cast<const char *>(payload.data() + offset), keyLength);
                typeById[id] = type;
                offset += keyLength;
            }
        }
        else if (recordType == RECORD_SAMPLE && length >= 7)
        {
            size_t offset = 0;
            const uint8_t mode = payload[offset++];
            if (mode == SAMPLE_ABSOLUTE_TIMESTAMP)
            {
                if (offset + 4 > length)
                    continue;
                timestamp = readU32(payload.data() + offset);
                offset += 4;
                previousDeltaRead = 0;
            }
            else
            {
                if (!hasTimestampRead)
                    continue;
                int32_t deltaOfDelta = 0;
                if (!readSignedVarInt(payload, offset, deltaOfDelta))
                    continue;
                const int32_t delta = previousDeltaRead + deltaOfDelta;
                timestamp = static_cast<uint32_t>(timestamp + delta);
                previousDeltaRead = delta;
            }
            hasTimestampRead = true;
            const uint16_t count = readU16(payload.data() + offset);
            offset += 2;

            String sampleJson;
            if (!firstSample)
                sampleJson += ',';
            firstSample = false;
            sampleJson += String("{\"timestamp\":") + String(timestamp) + ",\"changes\":{";
            bool firstChange = true;
            for (uint16_t i = 0; i < count && offset + 3 <= length; ++i)
            {
                const uint16_t id = readU16(payload.data() + offset);
                const ValueType type = static_cast<ValueType>(payload[offset + 2]);
                offset += 3;
                auto key = keyById.find(id);
                if (key == keyById.end())
                    break;
                if (!firstChange)
                    sampleJson += ',';
                firstChange = false;
                appendJsonString(sampleJson, String(key->second.c_str()));
                sampleJson += ':';
                if (type == FLOAT32_VALUE && offset + 4 <= length)
                {
                    sampleJson += String(readFloat(payload.data() + offset), 4);
                    offset += 4;
                }
                else if (type == UINT8_VALUE && offset < length)
                {
                    const uint8_t value = payload[offset++];
                    const char *name = stateName(value);
                    if (key->second.find("state/") == 0 && name != nullptr)
                    {
                        appendJsonString(sampleJson, String(name));
                    }
                    else
                    {
                        sampleJson += String(value);
                    }
                }
            }
            sampleJson += "}}";
#ifdef ESP32
            if (responseFile.size() + sampleJson.length() + 1U > MAX_STATE_HISTORY_RESPONSE_SIZE)
            {
                responseLimitReached = true;
                break;
            }
            responseFile.print(sampleJson);
#else
            server.sendContent(sampleJson);
#endif
            ++samplesProcessed;
#ifdef ESP32
            if ((samplesProcessed % 16U) == 0U)
                delay(1);
#endif
        }
#ifdef ESP32
        // A history file can contain many schema/invalid frames as well as
        // samples. Yield on every frame so the ESP32 loop task and TCP stack
        // can reset their watchdogs while the response file is generated.
        ++framesProcessed;
        if ((framesProcessed % 4U) == 0U)
            delay(1);
#endif
        if (responseLimitReached)
            break;
    }
    file.close();
#ifdef ESP32
    if (responseLimitReached)
        logWarn("State history valasz csonkolva: elerte a %u byte-os limitet.\n",
                static_cast<unsigned>(MAX_STATE_HISTORY_RESPONSE_SIZE));
    responseFile.print("]");
    responseFile.close();
    struct HistoryChunkContext
    {
        File file;
    };
    auto context = std::make_shared<HistoryChunkContext>();
    context->file = SPIFFS.open(responseFileName, "r");
    AsyncWebServerResponse *response = request->beginChunkedResponse(
        "application/json",
        [context](uint8_t *buffer, size_t maxLen, size_t) -> size_t
        {
            if (!context->file)
                return 0;
            const size_t bytesRead = context->file.read(buffer, maxLen);
            if (bytesRead == 0)
                context->file.close();
#ifdef ESP32
            else
                delay(1);
#endif
            return bytesRead;
        });
    server.sendResponse(response);
#else
    server.sendContent("]");
#endif
}

void StateDataLogger::handleDelete()
{
    const String date = server.hasArg("date") ? server.arg("date") : "";
    if (!validDate(date))
    {
        server.send(400, "application/json", "{\"error\":\"date must be YYYY-MM-DD\"}");
        return;
    }
    const String fileName = fileNameForDate(date);
#ifdef ESP32
    std::unique_lock<std::mutex> lock(historyMutex, std::try_to_lock);
    if (!lock || rawDownloads.load() != 0)
    {
        server.send(503, "application/json", "{\"error\":\"state history busy\"}");
        return;
    }
#endif
    if (!SPIFFS.exists(fileName) || !SPIFFS.remove(fileName))
    {
        server.send(404, "application/json", "{\"error\":\"state log not found\"}");
        return;
    }
    if (activeFile == fileName)
        resetHistory();
    server.send(200, "application/json", "{\"status\":\"deleted\"}");
}

void StateDataLogger::handleList()
{
    String json = "{\"currentDate\":\"" + currentDate() + "\",\"files\":[";
    bool first = true;

#ifdef ESP32
    File root = SPIFFS.open("/");
    File entry = root.openNextFile();
    while (entry)
    {
        const String name = entry.name();
        if ((name.startsWith("/state_") || name.startsWith("state_")) && name.endsWith(".bin"))
        {
            if (!first)
                json += ",";
            first = false;
            json += "\"" + name + "\"";
        }
        entry = root.openNextFile();
    }
#else
    Dir directory = SPIFFS.openDir("/");
    while (directory.next())
    {
        const String name = directory.fileName();
        if ((name.startsWith("/state_") || name.startsWith("state_")) && name.endsWith(".bin"))
        {
            if (!first)
                json += ",";
            first = false;
            json += "\"" + name + "\"";
        }
    }
#endif

    json += "]}";
    server.send(200, "application/json", json);
}

void StateDataLogger::handleHistoryFileList()
{
    const String date = server.hasArg("date") ? server.arg("date") : currentDate();
    if (!validDate(date))
    {
        server.send(400, "application/json", "{\"error\":\"date must be YYYY-MM-DD\"}");
        return;
    }

    const String prefix = String("/state_") + date;
    String json = String("{\"date\":\"") + date + "\",\"files\":[";
    bool first = true;

#ifdef ESP32
    File root = SPIFFS.open("/");
    File entry = root.openNextFile();
    while (entry)
    {
        String name = entry.name();
        if (!name.startsWith("/"))
            name = String("/") + name;

        const String suffix = name.substring(prefix.length());
        const bool matches = name.startsWith(prefix) &&
                             name.endsWith(".bin") &&
                             (suffix == ".bin" || suffix.startsWith("_"));
        if (matches)
        {
            if (!first)
                json += ",";
            first = false;
            json += "\"" + name + "\"";
        }
        entry.close();
        entry = root.openNextFile();
    }
    root.close();
#else
    Dir directory = SPIFFS.openDir("/");
    while (directory.next())
    {
        String name = directory.fileName();
        const String suffix = name.substring(prefix.length());
        const bool matches = name.startsWith(prefix) &&
                             name.endsWith(".bin") &&
                             (suffix == ".bin" || suffix.startsWith("_"));
        if (matches)
        {
            if (!first)
                json += ",";
            first = false;
            json += "\"" + name + "\"";
        }
    }
#endif

    json += "]}";
    server.send(200, "application/json", json);
}

uint16_t StateDataLogger::crc16(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xffff;
    while (length--)
    {
        crc ^= *data++;
        for (uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? static_cast<uint16_t>((crc >> 1) ^ 0xa001) : static_cast<uint16_t>(crc >> 1);
    }
    return crc;
}

void StateDataLogger::appendU16(std::vector<uint8_t> &buffer, uint16_t value)
{
    buffer.push_back(static_cast<uint8_t>(value & 0xff));
    buffer.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
}

void StateDataLogger::appendU32(std::vector<uint8_t> &buffer, uint32_t value)
{
    buffer.push_back(static_cast<uint8_t>(value & 0xff));
    buffer.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
    buffer.push_back(static_cast<uint8_t>((value >> 16) & 0xff));
    buffer.push_back(static_cast<uint8_t>((value >> 24) & 0xff));
}

