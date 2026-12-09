/* POSIX pty device simulator using the real portable upload modules. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "scenario_image.h"
#include "upload_command.h"
#include "upload_protocol.h"

static uint8_t fakeEeprom[SCENARIO_IMAGE_CAPACITY];
static const char *eepromPath;
static const char *statsPath;
static volatile sig_atomic_t running = 1;
static uint16_t failedBackupReads;
static uint16_t confirmationCount;
static bool dropBackupReady;
static bool dropConfirmationAck;
static bool injectNoise;

static void stopSimulator(int signalNumber)
{
    (void)signalNumber;
    running = 0;
}

static bool persistEeprom(void)
{
    FILE *file = fopen(eepromPath, "wb");

    if (file == NULL) {
        return false;
    }
    if (fwrite(fakeEeprom, 1U, sizeof(fakeEeprom), file)
        != sizeof(fakeEeprom)) {
        (void)fclose(file);
        return false;
    }
    return fclose(file) == 0;
}

static StorageStatus_TypeDef fakeRead(uint16_t address, uint8_t *data,
                                      uint16_t length)
{
    if (failedBackupReads != 0U) {
        --failedBackupReads;
        return STORAGE_STATUS_TIMEOUT;
    }
    if (data == NULL || (uint32_t)address + length > sizeof(fakeEeprom)) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    memcpy(data, &fakeEeprom[address], length);
    return STORAGE_STATUS_OK;
}

static StorageStatus_TypeDef fakeWrite(uint16_t address, const uint8_t *data,
                                       uint16_t length)
{
    if (data == NULL || (uint32_t)address + length > sizeof(fakeEeprom)) {
        return STORAGE_STATUS_OUT_OF_RANGE;
    }
    memcpy(&fakeEeprom[address], data, length);
    return persistEeprom() ? STORAGE_STATUS_OK : STORAGE_STATUS_IO_ERROR;
}

static bool writeAll(int descriptor, const uint8_t *data, size_t length)
{
    size_t written = 0U;

    while (written < length && running) {
        ssize_t result = write(descriptor, &data[written], length - written);

        if (result > 0) {
            written += (size_t)result;
        } else if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK
                                  || errno == EINTR)) {
            usleep(1000U);
        } else {
            return false;
        }
    }
    return written == length;
}

static bool sendResponse(int descriptor,
                         const UploadCommandResponse_TypeDef *response)
{
    static const uint8_t noise[] = {0x58U, 0x4DU, 0x58U, 0x4DU, 0x55U, 0x00U};
    uint8_t frame[UPLOAD_PROTOCOL_MAX_FRAME_SIZE];
    size_t length;

    if (response->type == UPLOAD_PROTOCOL_TYPE_BACKUP_READY
        && dropBackupReady) {
        dropBackupReady = false;
        return true;
    }
    if (response->type == UPLOAD_PROTOCOL_TYPE_ACK
        && response->payloadLength == 1U
        && response->payload[0] == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP
        && dropConfirmationAck) {
        dropConfirmationAck = false;
        return true;
    }
    if (injectNoise && !writeAll(descriptor, noise, sizeof(noise))) {
        return false;
    }
    length = UploadProtocol_Encode(
        frame, sizeof(frame), response->type, response->sequence,
        response->payload, response->payloadLength);

    return length != 0U && writeAll(descriptor, frame, length);
}

static void writeStats(void)
{
    FILE *file;

    if (statsPath == NULL) {
        return;
    }
    file = fopen(statsPath, "w");
    if (file != NULL) {
        (void)fprintf(file, "confirmations=%u\n",
                      (unsigned int)confirmationCount);
        (void)fclose(file);
    }
}

static bool loadEeprom(const char *path)
{
    FILE *file = fopen(path, "rb");
    bool result;

    if (file == NULL) {
        return false;
    }
    result = fread(fakeEeprom, 1U, sizeof(fakeEeprom), file)
        == sizeof(fakeEeprom) && fgetc(file) == EOF;
    (void)fclose(file);
    return result;
}

int main(int argc, char **argv)
{
    UploadProtocolParser_TypeDef parser;
    UploadCommand_TypeDef command;
    UploadCommandResponse_TypeDef response;
    Storage_InterfaceTypeDef storage = {
        .read = fakeRead,
        .write = fakeWrite,
        .capacity = SCENARIO_IMAGE_CAPACITY
    };
    uint8_t sourceFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    uint8_t backupFrame[UPLOAD_COMMAND_FRAME_BUFFER_SIZE];
    int descriptor;
    int flags;

    if (argc != 3) {
        fprintf(stderr, "usage: %s <pty-master-fd> <eeprom-file>\n", argv[0]);
        return 2;
    }
    descriptor = atoi(argv[1]);
    eepromPath = argv[2];
    statsPath = getenv("UPLOAD_SIM_STATS");
    {
        const char *failedReads = getenv("UPLOAD_SIM_FAIL_BACKUP_READS");

        if (failedReads != NULL) {
            failedBackupReads = (uint16_t)strtoul(failedReads, NULL, 10);
        }
    }
    dropBackupReady = getenv("UPLOAD_SIM_DROP_BACKUP") != NULL;
    dropConfirmationAck = getenv("UPLOAD_SIM_DROP_ACK") != NULL;
    injectNoise = getenv("UPLOAD_SIM_NOISE") != NULL;
    writeStats();
    if (descriptor < 0 || !loadEeprom(eepromPath)) {
        fprintf(stderr, "invalid simulator arguments\n");
        return 2;
    }
    flags = fcntl(descriptor, F_GETFL, 0);
    if (flags < 0 || fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) < 0) {
        perror("fcntl");
        return 2;
    }
    (void)signal(SIGTERM, stopSimulator);
    (void)signal(SIGINT, stopSimulator);
    UploadProtocolParser_Init(&parser);
    UploadCommand_Init(&command, &storage, sourceFrame, sizeof(sourceFrame),
                       backupFrame, sizeof(backupFrame), 16U, 3U);
    if (command.state != UPLOAD_COMMAND_STATE_IDLE) {
        fprintf(stderr, "command initialization failed\n");
        return 2;
    }

    while (running) {
        uint8_t input[128];
        ssize_t received = read(descriptor, input, sizeof(input));

        if (received > 0) {
            ssize_t index;

            for (index = 0; index < received; ++index) {
                UploadProtocolParseResult_TypeDef parseResult
                    = UploadProtocolParser_Consume(&parser, input[index]);

                if (parseResult == UPLOAD_PROTOCOL_PARSE_FRAME_READY) {
                    bool hasResponse;

                    if (parser.type
                        == UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP) {
                        ++confirmationCount;
                        writeStats();
                    }
                    hasResponse = UploadCommand_Handle(
                        &command, parser.type, parser.sequence, parser.payload,
                        parser.payloadLength, &response);

                    if (hasResponse && !sendResponse(descriptor, &response)) {
                        return 3;
                    }
                    if (!UploadProtocolParser_Release(&parser)) {
                        return 3;
                    }
                }
            }
        } else if (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK
                   && errno != EINTR && errno != EIO) {
            perror("read");
            return 3;
        }

        if (UploadCommand_Process(&command, &response)) {
            if (!sendResponse(descriptor, &response)) {
                return 3;
            }
        }
        usleep(1000U);
    }
    writeStats();
    return 0;
}
