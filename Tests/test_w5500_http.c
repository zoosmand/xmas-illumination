/*
 * Xmas Illumination HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "http_api.h"
#include "strip_test.h"
#include "strip_control.h"
#include "w5500_http.h"
#include "ws2812.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/** @brief Exercise framing, route limits and the HEAD representation. */
static void httpTest_Requests(void)
{
    char get[HTTP_API_LIMIT + 1U] = "GET /health HTTP/1.1\r\nhOsT: board\r\n\r\n";
    char head[HTTP_API_LIMIT + 1U] = "HEAD /health HTTP/1.0\r\n\r\n";
    uint16_t size = strlen(get);
    for (unsigned i = 0; i < size; ++i) {
        char saved = get[i];
        assert(!HttpApi_Process(get, i, 0, true));
        get[i] = saved;
    }
    uint16_t length = HttpApi_Process(get, size, UINT32_MAX, false);
    assert(length == strlen(get));
    char *body = strstr(get, "\r\n\r\n") + 4;
    assert(!strcmp(body, "{\"status\":\"degraded\",\"uptime_ms\":4294967295,"
                         "\"peripherals\":{\"ws2812\":false}}"));
    assert(atoi(strstr(get, "Content-Length: ") + 16) == (int)strlen(body));
    assert(HttpApi_Process(head, strlen(head), UINT32_MAX, false) == body - get);
    assert(!memcmp(get, head, body - get));

    memset(get, 'a', HTTP_API_HEADER_LIMIT);
    const char prefix[] = "GET /health HTTP/1.0\r\nX: ";
    memcpy(get, prefix, sizeof(prefix) - 1U);
    memcpy(get + HTTP_API_HEADER_LIMIT - 4U, "\r\n\r\n", 4U);
    assert(HttpApi_Process(get, HTTP_API_HEADER_LIMIT, 0, true));
    assert(strstr(get, "200 OK") && strstr(get, "\"uptime_ms\":0,"));

    const char *bad[] = {
        "GET /health HTTP/1.1\r\n\r\n",
        "GET /health HTTP/1.1\r\nHost:a\r\nHost:b\r\n\r\n",
        "GET /health HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n",
        "GET /health HTTP/1.0\r\nContent-Length: 1\r\n\r\nx",
        "GET /health HTTP/1.0\r\nbad\r\n\r\n",
        "GET /health HTTP/1.0\nX: a\r\n\r\n"
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        strcpy(get, bad[i]);
        assert(HttpApi_Process(get, strlen(get), 0, true));
        assert(strstr(get, "400 Bad Request"));
    }
    strcpy(get, "HEAD /other HTTP/1.0\r\n\r\n");
    assert(HttpApi_Process(get, strlen(get), 0, true));
    assert(strstr(get, "404 Not Found") && !strchr(get, '{'));
    strcpy(get, "POST /health HTTP/1.0\r\n\r\n");
    assert(HttpApi_Process(get, strlen(get), 0, true));
    assert(strstr(get, "405 Method Not Allowed\r\nAllow: GET, HEAD"));
    memset(get, 'a', HTTP_API_LIMIT);
    assert(HttpApi_Process(get, HTTP_API_LIMIT, 0, true));
    assert(strstr(get, "431 Request Header"));
}

/** @brief Exercise a bodyless request near tick wrap. */
static void httpTest_Post(const char *query, bool ready, const char *expected)
{
    char buffer[HTTP_API_LIMIT + 1U] = "POST /api/v1/strip/test?";
    strcat(buffer, query);
    strcat(buffer, " HTTP/1.1\r\nHost: test\r\nx-StRiP-TeSt: 1 \t\r\nContent-Length: 0\r\n\r\n");
    assert(HttpApi_Process(buffer, strlen(buffer), UINT32_MAX, ready));
    assert(strstr(buffer, expected));
}

/** @brief Check exclusive ownership, frame timing, prefix clearing and restoration. */
static void httpTest_Strip(void)
{
    char buffer[HTTP_API_LIMIT + 1U] =
        "GET /api/v1/strip/test?strip=0&pixels=1&program=red HTTP/1.0\r\n\r\n";
    assert(HttpApi_Process(buffer, strlen(buffer), 0, true));
    assert(strstr(buffer, "405 Method Not Allowed\r\nAllow: POST"));
    StripTest_Reset();
    const char *headers[] = {
        "", "X-Strip-Test: 0\r\n", "X-Strip-Test: 11\r\n", "X-Strip-Test:\r\n",
        "X-Strip-Test: 1\r\nx-strip-test: 1\r\n"
    };
    for (unsigned i = 0; i < sizeof(headers) / sizeof(*headers); ++i) {
        strcpy(buffer, "POST /api/v1/strip/test?strip=0&pixels=1&program=red HTTP/1.0\r\n");
        strcat(buffer, headers[i]);
        strcat(buffer, "\r\n");
        assert(HttpApi_Process(buffer, strlen(buffer), 0, true));
        assert(strstr(buffer, "400 Bad Request") && !StripTest_IsActive());
    }
    const char *bad[] = {
        "strip=0&pixels=1&program=reg",
        "", "strip=1&pixels=1&program=red", "strip=0&pixels=0&program=red",
        "pixels=1&program=green", "strip=0&program=red", "strip=0&pixels=1",
        "strip=0&pixels=21&program=red", "strip=0&pixels=4294967297&program=red",
        "strip=0&pixels=1x&program=blue", "strip=0&pixels=1&program=other",
        "strip=0&pixels=1&program=red&pixels=2", "strip=0&pixels=1&program=red&foo=1"
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        httpTest_Post(bad[i], true, "400 Bad Request");
    }
    const char *rgb = "program=rgb&pixels=1&strip=0";
    httpTest_Post(rgb, false, "503 Service Unavailable");
    assert(!StripTest_IsActive());
    RgbFramebuffer_TypeDef frame = { .pixelCount = 20, .pixels = {{7, 8, 9}} };
    StripTest_Remember(&frame);
    frame.pixels[0].red = 99;
    httpTest_Post(rgb, true, "202 Accepted");
    httpTest_Post("strip=0&pixels=20&program=blue", true, "409 Conflict");
    const RgbFramebuffer_TypeDef *out = StripTest_Process(UINT32_MAX, true);
    assert(out && out->pixelCount == 20 && out->pixels[0].red && !out->pixels[1].red);
    assert(!StripTest_Process(998, true));
    assert(StripTest_Process(999, true)->pixels[0].green);
    assert(StripTest_Process(1999, true)->pixels[0].blue);
    assert(StripTest_Process(2999, true)->pixels[0].red == 7 && !StripTest_IsActive());

    httpTest_Post("strip=0&pixels=20&program=blink", true, "202 Accepted");
    assert(StripTest_Process(0, true)->pixels[19].blue);
    assert(!StripTest_Process(499, true)->pixels[19].blue);
    assert(StripTest_Process(999, true)->pixels[19].blue);
    assert(StripTest_Process(2999, true));
    const char *solid[] = {"red", "green", "blue"};
    for (unsigned i = 0; i < 3; ++i) {
        assert(StripTest_Start(solid[i], 2, 0));
        out = StripTest_Process(0, true);
        RgbColor_TypeDef color = out->pixels[1];
        assert(!!color.red == (i == 0) && !!color.green == (i == 1) && !!color.blue == (i == 2));
        assert(!out->pixels[19].blue && !StripTest_Process(2999, true));
        assert(StripTest_Process(3000, true));
    }
}

/** @brief A stalled transport cannot extend the test or permit DMA buffer edits. */
static void httpTest_StalledOutput(void)
{
    StripTest_Reset();
    assert(StripTest_Start("rgb", 1, UINT32_MAX));
    const RgbFramebuffer_TypeDef *frame = StripTest_Process(UINT32_MAX, true);
    assert(frame && frame->pixels[0].red);
    assert(!StripTest_Process(999, false) && StripTest_IsActive());
    assert(!StripTest_Process(2999, false) && !StripTest_IsActive());
    assert(frame->pixels[0].red && !StripTest_Process(3000, true));

    assert(StripTest_Start("blue", 1, 3001));
    assert(!StripTest_Process(3001, false));
    assert(StripTest_Process(3002, true)->pixels[0].blue);
    StripTest_Reset();
    assert(!StripTest_IsActive() && !StripTest_Process(3003, true));
}

static const char request[] = "GET /health HTTP/1.1\r\nHost: test\r\n\r\n";
static uint16_t offset;
static uint16_t sent;
static uint8_t status;
static unsigned closes;
static bool silent;

/** @brief Simulate an active strip during a request. */
WS2812_Status_TypeDef WS2812_GetStatus(void)
{
    return WS2812_STATUS_BUSY;
}

/** @brief Model socket 1, fragment the request and wrap both ring pointers. */
static bool httpTest_Exchange(uint16_t address, uint8_t control, uint8_t *bytes, uint16_t size)
{
    if (control == 0x38) {
        assert(address == (uint16_t)(65530U + offset));
        assert(size <= sizeof(request) - 1U - offset);
        memcpy(bytes, request + offset, size);
        offset += size;
    } else if (control == 0x34) {
        assert(address == 65530U && size == strlen((char *)bytes));
        assert(strstr((char *)bytes, "200 OK"));
        assert(strstr((char *)bytes, "\"status\":\"ok\""));
        assert(strstr((char *)bytes, "\"ws2812\":true"));
        sent = size;
    } else if (control == 0x2C) {
        switch (address) {
        case 0: assert(*bytes == 1); break;
        case 1:
            switch (*bytes) {
            case 0x10: ++closes; status = 0; break;
            case 1: status = 0x13; break;
            case 2: status = 0x17; break;
            case 0x40: break;
            case 0x20: assert(sent); break;
            case 8: status = 0; break;
            default: assert(false);
            }
            break;
        case 2: assert(*bytes == 0x1F); break;
        case 4: assert(!bytes[0] && bytes[1] == 80); break;
        case 0x24:
        case 0x28:
            assert((bytes[0] * 256 + bytes[1]) ==
                   (uint16_t)(65530U + (address == 0x24 ? sent : offset)));
            break;
        default: assert(false);
        }
    } else {
        assert(control == 0x28);
        uint16_t value = 0;
        switch (address) {
        case 1: break;
        case 2: value = 0x10; break;
        case 3: value = status; break;
        case 0x20: value = 2048U; break;
        case 0x24: value = 65530U; break;
        case 0x26:
            if (!silent) value = offset ? sizeof(request) - 1U - offset : 8U;
            break;
        case 0x28: value = (uint16_t)(65530U + offset); break;
        default: assert(false);
        }
        if (size == 2U) *bytes++ = value >> 8;
        *bytes = (uint8_t)value;
    }
    return true;
}

static unsigned selectionCount;

/** @brief Stand in for the cooperative library; show 7 simulates contention. */
static bool httpTest_Select(uint8_t show, uint8_t entry, uint32_t nowMs)
{
    assert(nowMs == 42U);
    assert((show == 8 && entry == 15) || (!show && !entry) || show == 7);
    ++selectionCount;
    return show != 7;
}

/** @brief Send a bodyless request to the scenario route. */
static void httpTest_ScenarioRequest(const char *query, const char *headers,
                                     bool ready, const char *expected)
{
    char buffer[HTTP_API_LIMIT + 1U] = "POST /api/v1/strip/scenario?";
    strcat(buffer, query);
    strcat(buffer, " HTTP/1.0\r\n");
    strcat(buffer, headers);
    strcat(buffer, "\r\n");
    uint16_t size = HttpApi_Process(buffer, strlen(buffer), 42, ready);
    assert(size && size == strlen(buffer));
    assert(strstr(buffer, expected));
}

/** @brief Check validation, deferred application, failure and serial takeover. */
static void httpTest_Scenario(void)
{
    const char guard[] = "X-Strip-Control: 1\r\n";
    const char query[] = "entry=15&pixels=1&strip=0&brightness=128&show=8";
    char get[HTTP_API_LIMIT + 1U] =
        "GET /api/v1/strip/scenario?strip=0&show=0&entry=0 HTTP/1.0\r\n\r\n";
    assert(HttpApi_Process(get, strlen(get), 42, true));
    assert(strstr(get, "405 Method Not Allowed\r\nAllow: POST"));
    httpTest_ScenarioRequest(query, guard, true, "409 Conflict");
    StripControl_Init(httpTest_Select, NULL);
    const char *bad[] = {
        "", "strip=0&show=1", "entry=0&show=1", "strip=0&entry=0",
        "strip=1&show=8&entry=1", "strip=0&show=9&entry=0", "strip=0&show=0&entry=1",
        "strip=0&show=8&entry=16", "strip=0&show=8&entry=-1", "strip=0&show=8&entry=",
        "strip=0&show=8&entry=0&pixels=0", "strip=0&show=8&entry=0&pixels=21",
        "strip=0&show=8&entry=0&brightness=256", "strip=0&show=8&entry=0&entry=0",
        "strip=0&show=8&entry=0&unknown=1", "strip=0&show=8&entry=0&"
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        httpTest_ScenarioRequest(bad[i], guard, true, "400 Bad Request");
    }
    httpTest_ScenarioRequest(query, "X-Strip-Test: 1\r\n", true, "400 Bad Request");
    httpTest_ScenarioRequest(query, "X-Strip-Control: 1\r\nx-strip-control: 1\r\n",
                             true, "400 Bad Request");
    httpTest_ScenarioRequest(query, guard, false, "503 Service Unavailable");
    assert(StripTest_Start("red", 1, 0));
    httpTest_ScenarioRequest(query, guard, true, "test_active");
    StripTest_Reset();
    assert(!selectionCount);
    httpTest_ScenarioRequest("strip=0&show=7&entry=0", guard, true, "409 Conflict");
    httpTest_ScenarioRequest(query, guard, true, "202 Accepted");
    httpTest_ScenarioRequest(query, guard, true, "409 Conflict");
    httpTest_Post("strip=0&pixels=1&program=rgb", true, "playback_busy");
    assert(selectionCount == 2);
    RgbFramebuffer_TypeDef frame = {.pixelCount = 2, .pixels = {{255, 0, 0}, {0, 255, 0}}};
    StripControl_Process(SHOW_LIBRARY_SCANNING);
    StripControl_Process(SHOW_LIBRARY_VERIFYING);
    assert(StripControl_Render(&frame) == &frame);
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(StripControl_IsPending());
    assert(StripControl_Render(&frame)->pixels[0].red == 128);
    assert(!StripControl_Render(&frame)->pixels[1].green);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    const RgbFramebuffer_TypeDef *out = StripControl_Render(&frame);
    assert(out->pixels[0].red == 128 && !out->pixels[1].green);
    assert(frame.pixels[0].red == 255 && frame.pixels[1].green == 255);
    httpTest_ScenarioRequest("strip=0&show=8&entry=15", guard, true, "202 Accepted");
    StripControl_Process(SHOW_LIBRARY_REJECTED);
    assert(StripControl_Render(&frame)->pixels[0].red == 128);
    httpTest_ScenarioRequest("strip=0&show=0&entry=0&brightness=0", guard, true,
                             "{\"status\":\"accepted\"}");
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(!StripControl_Render(&frame)->pixels[0].red);
    StripControl_Process(SHOW_LIBRARY_PAUSED);
    assert(!StripControl_IsPending());
    assert(StripControl_Render(&frame)->pixels[0].red == 128);

    httpTest_ScenarioRequest("strip=0&show=8&entry=15&brightness=0", guard, true,
                             "202 Accepted");
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(!StripControl_Render(&frame)->pixels[0].red);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(!StripControl_Render(&frame)->pixels[0].red);

    /* A serial switch gets defaults even if it completes within one pass. */
    StripControl_Process(SHOW_LIBRARY_SWITCHING);
    assert(StripControl_Render(&frame) == &frame);
    StripControl_Process(SHOW_LIBRARY_STARTED);
    assert(StripControl_Render(&frame) == &frame);
}

static unsigned uploads;

static bool httpTest_Play(const ScenarioImage_TypeDef *image, uint32_t nowMs)
{
    assert(image->pixelCount == 20 && image->imageLength == 51 && nowMs == 42);
    ++uploads;
    return true;
}

/** @brief Split a compiled red-green-blue image at every byte, including NULs. */
static void httpTest_Upload(void)
{
    static const uint8_t image[512] = {
        0x58,0x4d,0x41,0x53,1,1,1,20,51,0,4,0xa5,0xdf,0x2b,0x47,0x78,
        20,0,31,0,9,64,1,7,0,2,255,0,0,4,5,232,3,2,0,255,0,4,5,232,
        3,2,0,0,255,4,5,232,3,8,0
    };
    const char header[] = "POST /api/v1/strip/scenario/upload HTTP/1.1\r\nHost: board\r\n"
                          "X-Scenario-Upload: 1\r\nContent-Type: application/octet-stream\r\n"
                          "Content-Length: 512\r\n\r\n";
    char buffer[HTTP_API_LIMIT + 1U];
    const unsigned start = sizeof(header) - 1U;
    const unsigned size = start + sizeof(image);
    StripControl_Init(httpTest_Select, httpTest_Play);
    for (unsigned i = 0; i < size; ++i) {
        buffer[i] = i < start ? header[i] : (char)image[i - start];
        assert(!HttpApi_Process(buffer, i + 1, 42, true) || i + 1 == size);
    }
    assert(uploads == 1 && strstr(buffer, "202 Accepted") && StripControl_IsPending());
    const char *errors[] = {"playback_busy", "output_unavailable", "invalid_scenario",
                            "bad_request", "binary_required", "bad_request", "bad_request",
                            "test_active", "Allow: POST"};
    for (unsigned i = 0; i < sizeof(errors) / sizeof(*errors); ++i) {
        strcpy(buffer, header);
        memcpy(buffer + start, image, sizeof(image));
        unsigned length = size;
        if (i == 1) StripControl_Process(SHOW_LIBRARY_STARTED);
        if (i == 2) buffer[start + 12] ^= 1;
        if (i == 3) *strstr(buffer, "X-Scenario") = 'Y';
        if (i == 4) *strstr(buffer, "octet") = 'x';
        if (i == 5) *strstr(buffer, "512") = '6';
        if (i == 6) buffer[length++] = 0;
        if (i == 7) assert(StripTest_Start("red", 1, 42));
        if (i == 8) memcpy(buffer, "HEAD", 4);
        assert(HttpApi_Process(buffer, length, 42, i != 1));
        assert(strstr(buffer, errors[i]) && uploads == 1);
    }
    StripTest_Reset();
}

/** @brief Run HTTP and socket tests. */
int main(void)
{
    httpTest_Requests();
    httpTest_Strip();
    httpTest_Scenario();
    httpTest_Upload();
    httpTest_StalledOutput();
    W5500Http_Reset();
    silent = true;
    uint32_t now = UINT32_MAX - 1000U;
    for (unsigned i = 0; i < 3100; ++i) {
        W5500Http_Process(now++, httpTest_Exchange, false);
    }
    assert(closes == 2 && !sent);
    silent = false;
    for (unsigned i = 0; i < 100 && closes < 3; ++i) {
        W5500Http_Process(now++, httpTest_Exchange, false);
    }
    assert(closes == 3 && sent && offset == sizeof(request) - 1U);
    return 0;
}
