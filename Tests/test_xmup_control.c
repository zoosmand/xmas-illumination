/* Host checks of real control framing with fake USART and player boundaries. */
#include <assert.h>
#include <string.h>
#include "scenario_ws2812.h"
#include "upload_command.h"
#include "upload_usart1.h"
#include "xmup_control.h"

static uint8_t rx[UPLOAD_USART1_RX_BUFFER_SIZE];
static uint8_t tx[UPLOAD_USART1_TX_BUFFER_SIZE];
static size_t head, tail, sent;
static bool ready = true, idle = true;
static uint32_t events, errors;

bool UploadUsart1_Init(void) { return true; }
bool UploadUsart1_IsTxIdle(void) { return idle; }

uint32_t UploadUsart1_TakeErrors(void)
{
    uint32_t value = errors;
    errors = 0U;
    return value;
}

bool UploadUsart1_ReadByte(uint8_t *byte)
{
    if (head == tail) {
        return false;
    }
    *byte = rx[head++];
    return true;
}

uint16_t UploadUsart1_Write(const uint8_t *data, uint16_t length)
{
    assert(idle && sent + length <= sizeof(tx));
    memcpy(tx + sent, data, length);
    sent += length;
    return length;
}

bool ScenarioWs2812_RequestNext(uint32_t nowMs)
{
    (void)nowMs;
    if (ready) {
        ++events;
    }
    return ready;
}

static void enqueue(uint8_t type, uint16_t length)
{
    static const uint8_t payload[UPLOAD_PROTOCOL_MAX_PAYLOAD] = {1U};
    if (head == tail) {
        head = tail = 0U;
    }
    size_t size = UploadProtocol_Encode(rx + tail, sizeof(rx) - tail,
                                        type, 0xFEU, payload, length);
    assert(size != 0U);
    tail += size;
}

static void expect(uint8_t type, const uint8_t *payload, uint16_t length)
{
    uint8_t expected[UPLOAD_USART1_TX_BUFFER_SIZE];
    size_t size = UploadProtocol_Encode(expected, sizeof(expected), type,
                                        0xFEU, payload, length);
    assert(size != 0U && size == sent && memcmp(tx, expected, size) == 0);
    sent = 0U;
}

static void expectError(uint8_t request, uint8_t code)
{
    uint8_t error[] = {code, request};
    expect(UPLOAD_PROTOCOL_TYPE_ERROR, error, sizeof(error));
}

int main(void)
{
    const uint8_t info[] = {1U, 2U, 8U, 2U, 0U, 2U, 0U, 0U};
    const uint8_t status[16] = {0U};
    const uint8_t next = UPLOAD_PROTOCOL_TYPE_NEXT_SCENARIO;
    assert(XmupControl_Init());
    enqueue(UPLOAD_PROTOCOL_TYPE_GET_INFO, 0U);
    enqueue(UPLOAD_PROTOCOL_TYPE_GET_STATUS, 0U);
    assert(XmupControl_Process(1U));
    expect(UPLOAD_PROTOCOL_TYPE_INFO, info, sizeof(info));
    (void)XmupControl_Process(2U);
    expect(UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS, status, sizeof(status));

    enqueue(next, 0U);
    rx[tail - 1U] ^= 1U;
    (void)XmupControl_Process(3U);
    assert(sent == 0U && events == 0U);
    enqueue(next, 1U);
    (void)XmupControl_Process(4U);
    expectError(next, UPLOAD_COMMAND_ERROR_INVALID_LENGTH);
    ready = false;
    enqueue(next, 0U);
    (void)XmupControl_Process(5U);
    expectError(next, UPLOAD_COMMAND_ERROR_INVALID_STATE);
    ready = true;

    /* RX fragments survive queued continuation, not a real gap or line fault. */
    for (unsigned test = 0U; test < 3U; ++test) {
        enqueue(next, 0U);
        size_t end = tail;
        tail = 7U;
        (void)XmupControl_Process(UINT32_MAX - 10U);
        if (test == 0U) {
            (void)XmupControl_Process(9U);
        } else if (test == 1U) {
            errors = UPLOAD_USART1_ERROR_OVERRUN;
        }
        tail = end;
        (void)XmupControl_Process(11U);
        if (test < 2U) {
            assert(sent == 0U && events == 0U);
        }
    }
    expect(UPLOAD_PROTOCOL_TYPE_ACK, &next, 1U);
    assert(events == 1U);

    enqueue(UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, 520U);
    assert(XmupControl_Process(12U));
    assert(head == 64U && sent == 0U);
    for (unsigned i = 0U; i < 8U; ++i) {
        (void)XmupControl_Process(13U);
    }
    expectError(UPLOAD_PROTOCOL_TYPE_STAGE_IMAGE, UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
    enqueue(UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, 12U);
    (void)XmupControl_Process(14U);
    expectError(UPLOAD_PROTOCOL_TYPE_CONFIRM_BACKUP, UPLOAD_COMMAND_ERROR_UPDATE_DISABLED);
    const uint8_t unsupported[] = {
        UPLOAD_PROTOCOL_TYPE_READ_IMAGE, UPLOAD_PROTOCOL_TYPE_ABORT,
        UPLOAD_PROTOCOL_TYPE_GET_BACKUP, 0x7FU
    };
    for (size_t i = 0U; i < sizeof(unsupported); ++i) {
        enqueue(unsupported[i], 0U);
        (void)XmupControl_Process(15U);
        expectError(unsupported[i], UPLOAD_COMMAND_ERROR_UNSUPPORTED_TYPE);
    }

    idle = false;
    enqueue(next, 0U);
    assert(!XmupControl_Process(16U));
    assert(!XmupControl_Process(17U));
    assert(events == 2U && sent == 0U);
    idle = true;
    (void)XmupControl_Process(18U);
    expect(UPLOAD_PROTOCOL_TYPE_ACK, &next, 1U);
    assert(events == 2U);
    idle = false;
    enqueue(UPLOAD_PROTOCOL_TYPE_GET_INFO, 0U);
    (void)XmupControl_Process(20U);
    (void)XmupControl_Process(40U);
    idle = true;
    enqueue(UPLOAD_PROTOCOL_TYPE_GET_STATUS, 0U);
    (void)XmupControl_Process(41U);
    expect(UPLOAD_PROTOCOL_TYPE_UPDATE_STATUS, status, sizeof(status));
    return 0;
}
