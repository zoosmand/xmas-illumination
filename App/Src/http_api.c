/*
 * Xmas Illumination HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "http_api.h"
#include "ntp_client.h"
#include "strip_test.h"
#include "strip_control.h"
#include <string.h>

/** @brief Append a decimal uint32 without pulling in formatted I/O. */
static char *httpApi_Number(char *out, uint32_t value)
{
    uint32_t divisor = 1U;
    while (value / divisor >= 10U) divisor *= 10U;
    do {
        *out++ = (char)('0' + value / divisor);
        value %= divisor;
        divisor /= 10U;
    } while (divisor);
    *out = '\0';
    return out;
}

/** @brief Fill two digits in the UTC template. */
static void httpApi_Pair(char *out, unsigned value)
{
    out[0] = (char)('0' + value / 10U);
    out[1] = (char)('0' + value % 10U);
}

/** @brief Format one snapshot; uint32 Unix seconds bound the year loop to 2106. */
static void httpApi_Time(char *body)
{
    static const uint8_t months[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    NtpClock_TypeDef clock = NtpClient_GetClock();
    uint32_t days = clock.unixTime / 86400U;
    unsigned year = 1970U;
    bool leap;
    for (;;) {
        leap = year % 4U == 0U && (year % 100U != 0U || year % 400U == 0U);
        if (days < 365U + leap) break;
        days -= 365U + leap;
        ++year;
    }
    unsigned month = 0U;
    while (days >= months[month] + (unsigned)(month == 1U && leap)) {
        days -= months[month] + (month == 1U && leap);
        ++month;
    }

    strcpy(body, "{\"unix_time\":");
    char *end = httpApi_Number(body + strlen(body), clock.unixTime);
    strcpy(end, ",\"iso8601\":\"");
    end += strlen(end);
    strcpy(end, "0000-00-00T00:00:00Z");
    httpApi_Pair(end, year / 100U);
    httpApi_Pair(end + 2, year % 100U);
    httpApi_Pair(end + 5, month + 1U);
    httpApi_Pair(end + 8, days + 1U);
    httpApi_Pair(end + 11, clock.unixTime / 3600U % 24U);
    httpApi_Pair(end + 14, clock.unixTime / 60U % 60U);
    httpApi_Pair(end + 17, clock.unixTime % 60U);
    end += 20;
    strcpy(end, clock.synchronized ? "\",\"synchronized\":true" : "\",\"synchronized\":false");
    strcat(end, ",\"last_sync_age_ms\":");
    end = httpApi_Number(end + strlen(end), clock.lastSyncAgeMs);
    strcpy(end, ",\"sync_failures\":");
    end = httpApi_Number(end + strlen(end), clock.failures);
    strcpy(end, "}");
}

/** @brief Validate a method or header name before its delimiter. */
static bool httpApi_IsToken(const char *start, const char *end)
{
    if (start == end) return false;
    for (; start < end; ++start) {
        char c = *start;
        if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z')
            && !(c >= '0' && c <= '9') && !strchr("!#$%&'*+-.^_`|~", c)) return false;
    }
    return true;
}

/** @brief Split complete CRLF lines in place. Reject bare line breaks and controls. */
static char *httpApi_Line(char **cursor)
{
    char *start = *cursor;
    char *end = strpbrk(start, "\r\n");
    if (!end || end[0] != '\r' || end[1] != '\n') return NULL;
    *end = '\0';
    *cursor = end + 2;
    for (char *p = start; p < end; ++p) {
        if (((unsigned char)*p < 32U && *p != '\t') || *p == 127) return NULL;
    }
    return start;
}

typedef enum { HTTP_HEALTH, HTTP_RTC, HTTP_STRIP_TEST, HTTP_SCENARIO, HTTP_UPLOAD } HttpRoute_TypeDef;

/** @brief Parse bounded unsigned fields before submitting a single selection. */
static unsigned httpApi_Scenario(char *query, uint32_t nowMs, bool ready)
{
    enum { STRIP, SHOW, ENTRY, BRIGHTNESS, PIXELS, FIELDS };
    static const char *const keys[FIELDS] = {"strip", "show", "entry", "brightness", "pixels"};
#ifdef NATIVE_SHOW
    enum { SHOW_LIMIT = STRIP_CONTROL_RAINBOW_SHOW };
#else
    enum { SHOW_LIMIT = 8 };
#endif
    static const uint8_t limits[FIELDS] = {0, SHOW_LIMIT, SCENARIO_IMAGE_MAX_SCENARIOS - 1U,
                                           255, STRIP_TEST_PIXELS};
    uint8_t values[FIELDS] = {[BRIGHTNESS] = 255, [PIXELS] = STRIP_TEST_PIXELS};
    bool seen[FIELDS] = {false};
    while (query) {
        char *key = query;
        query = strchr(key, '&');
        if (query) *query++ = '\0';
        char *digits = strchr(key, '=');
        if (!digits || !digits[1]) return 400;
        *digits++ = '\0';
        unsigned i = 0;
        while (i < FIELDS && strcmp(keys[i], key)) ++i;
        if (i == FIELDS || seen[i]) return 400;
        seen[i] = true;
        unsigned value = 0;
        for (; *digits; ++digits) {
            if (*digits < '0' || *digits > '9') return 400;
            value = value * 10U + (*digits - '0');
            if (value > limits[i]) return 400;
        }
        values[i] = (uint8_t)value;
    }
    if (!seen[STRIP] || !seen[SHOW] || !seen[ENTRY] || !values[PIXELS]
        || (!values[SHOW] && values[ENTRY])) return 400;
#ifdef NATIVE_SHOW
    /* Native shows have one entry and always cover the whole strip. */
    if (values[SHOW] >= STRIP_CONTROL_MIST_SHOW && (values[ENTRY] || seen[PIXELS])) return 400;
#endif
    if (!ready) return 503;
    return StripControl_Select(values[SHOW], values[ENTRY], values[BRIGHTNESS],
                               values[PIXELS], nowMs) ? 202 : 409;
}

/** @brief Parse each plain query field exactly once before claiming the strip. */
static unsigned httpApi_StripTest(char *query, uint32_t nowMs, bool ready)
{
    bool strip = false;
    unsigned pixels = 0U;
    const char *program = NULL;
    while (query) {
        char *field = query;
        query = strchr(field, '&');
        if (query) *query++ = '\0';
        if (!strip && !strcmp(field, "strip=0")) {
            strip = true;
        } else if (!pixels && !strncmp(field, "pixels=", 7)) {
            for (char *p = field + 7; *p; ++p) {
                if (*p < '0' || *p > '9') return 400;
                pixels = pixels * 10U + (*p - '0');
                if (pixels > STRIP_TEST_PIXELS) return 400;
            }
            if (!pixels) return 400;
        } else if (!program && !strncmp(field, "program=", 8)) {
            program = field + 8;
        } else {
            return 400;
        }
    }
    if (!strip || !pixels || !program || !*program) return 400;
    if (!ready) return 503;
    if (StripTest_IsActive() || StripControl_IsPending()) return 409;
    return StripTest_Start(program, pixels, nowMs) ? 202 : 400;
}

/** @brief Never hand a partial or unvalidated image to the player. */
static unsigned httpApi_Upload(const uint8_t *bytes, uint16_t size, uint32_t nowMs, bool ready)
{
    if (size < SCENARIO_IMAGE_CAPACITY) return 0;
    if (size > SCENARIO_IMAGE_CAPACITY) return 400;
    ScenarioImage_TypeDef image;
    if (ScenarioImage_Validate(&image, bytes, size, STRIP_TEST_PIXELS)
        != SCENARIO_IMAGE_STATUS_OK) return 422;
    if (!ready) return 503;
    return StripControl_Upload(&image, nowMs) ? 202 : 409;
}

/** @brief Route a complete header. Only upload permits a binary body. */
static unsigned httpApi_Route(char *cursor, HttpRoute_TypeDef *route, uint32_t nowMs,
                              bool ready, const uint8_t *bytes, uint16_t size)
{
    char *method = httpApi_Line(&cursor);
    if (!method || strchr(method, '\t')) return 400;
    char *path = strchr(method, ' ');
    if (!path || !httpApi_IsToken(method, path)) return 400;
    *path++ = '\0';
    char *version = strchr(path, ' ');
    if (*path != '/' || !version) return 400;
    *version++ = '\0';
    bool requireHost = !strcmp(version, "HTTP/1.1");
    if (!requireHost && strcmp(version, "HTTP/1.0")) return 400;

    bool host = false;
    bool length = false;
    char *query = strchr(path, '?');
    if (query) *query++ = '\0';
    if (!strcmp(path, "/api/v1/strip/scenario")) *route = HTTP_SCENARIO;
    else if (!strcmp(path, "/api/v1/strip/test")) *route = HTTP_STRIP_TEST;
    else if (!strcmp(path, "/api/v1/strip/scenario/upload")) *route = HTTP_UPLOAD;
    bool upload = *route == HTTP_UPLOAD;
    bool binary = false;
    const char *guard = upload ? "x-scenario-upload"
                        : *route == HTTP_SCENARIO ? "x-strip-control" : "x-strip-test";
    bool guarded = false;
    bool invalidGuard = false;
    for (;;) {
        char *name = httpApi_Line(&cursor);
        if (!name) return 400;
        if (!*name) break;
        char *value = strchr(name, ':');
        if (!value || !httpApi_IsToken(name, value)) return 400;
        *value++ = '\0';
        for (char *p = name; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
        }
        value += strspn(value, " \t");
        if (!strcmp(name, "host")) {
            if (host || !*value) return 400;
            host = true;
        } else if (!strcmp(name, "content-length")) {
            const char *expected = upload ? "512" : "0";
            size_t digits = strlen(expected);
            if (length || strncmp(value, expected, digits)
                || value[digits + strspn(value + digits, " \t")]) return 400;
            length = true;
        } else if (upload && !strcmp(name, "content-type")) {
            if (binary) return 400;
            for (char *p = value; *p; ++p) {
                if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
            }
            if (strcmp(value, "application/octet-stream")) return 415;
            binary = true;
        } else if (!strcmp(name, guard)) {
            if (guarded || *value != '1' || value[1 + strspn(value + 1, " \t")]) {
                invalidGuard = true;
            }
            guarded = true;
        } else if (!strcmp(name, "transfer-encoding")) {
            return 400;
        }
    }
    if (requireHost && !host) return 400;
    if (upload) {
        if (strcmp(method, "POST")) return 405;
        if (query || !guarded || invalidGuard || !length) return 400;
        if (!binary) return 415;
        return httpApi_Upload(bytes, size, nowMs, ready);
    }
    if (size) return 400;
    if (*route == HTTP_STRIP_TEST || *route == HTTP_SCENARIO) {
        if (strcmp(method, "POST")) return 405;
        /* A cross-origin browser cannot send this header without a preflight. */
        if (!guarded || invalidGuard || *cursor || !query) return 400;
        return *route == HTTP_SCENARIO ? httpApi_Scenario(query, nowMs, ready)
                                       : httpApi_StripTest(query, nowMs, ready);
    }
    if (query) return 404;
    if (!strcmp(path, "/api/v1/rtc")) *route = HTTP_RTC;
    else if (strcmp(path, "/health")) return 404;
    return !strcmp(method, "GET") || !strcmp(method, "HEAD") ? 200 : 405;
}

uint16_t HttpApi_Process(char *buffer, uint16_t size, uint32_t nowMs, bool outputReady)
{
    buffer[size] = '\0';
    bool head = !strncmp(buffer, "HEAD ", 5U);
    HttpRoute_TypeDef route = HTTP_HEALTH;
    unsigned code;
    const char *delimiter = strstr(buffer, "\r\n\r\n");
    if (delimiter) {
        size_t length = delimiter + 4 - buffer;
        if (length > HTTP_API_HEADER_LIMIT) {
            code = 431;
        } else {
            /* The line parser is destructive. Preserve fragmented requests for
             * the next socket pass without putting a header on the task stack. */
            static char header[HTTP_API_HEADER_LIMIT + 1U];
            memcpy(header, buffer, length);
            header[length] = '\0';
            code = httpApi_Route(header, &route, nowMs, outputReady,
                                 (const uint8_t *)buffer + length, size - length);
            if (!code) return 0U;
        }
    } else if (memchr(buffer, '\0', size)) {
        code = 400;
    } else if (size >= HTTP_API_HEADER_LIMIT) {
        code = 431;
    } else {
        return 0U;
    }

    /* Reuse the consumed header: <256 bytes of headers, <160 bytes of JSON. */
    _Static_assert(HTTP_API_LIMIT >= 416U, "HTTP response workspace");
    char *body = buffer + 256;
    const char *status;
    switch (code) {
    case 200: {
        status = "200 OK";
        if (route == HTTP_RTC) {
            httpApi_Time(body);
            break;
        }
        strcpy(body, outputReady ? "{\"status\":\"ok\",\"uptime_ms\":"
                                 : "{\"status\":\"degraded\",\"uptime_ms\":");
        char *end = httpApi_Number(body + strlen(body), nowMs);
        strcpy(end, outputReady ? ",\"peripherals\":{\"ws2812\":true}}"
                                : ",\"peripherals\":{\"ws2812\":false}}");
        break;
    }
    case 202:
        status = "202 Accepted";
        strcpy(body, route != HTTP_STRIP_TEST ? "{\"status\":\"accepted\"}"
                                            : "{\"status\":\"accepted\",\"duration_ms\":3000}");
        break;
    case 409:
        status = "409 Conflict";
        strcpy(body, StripTest_IsActive() ? "{\"error\":\"test_active\"}"
                                          : "{\"error\":\"playback_busy\"}");
        break;
    case 503:
        status = "503 Service Unavailable";
        strcpy(body, "{\"error\":\"output_unavailable\"}");
        break;
    case 404:
        status = "404 Not Found";
        strcpy(body, "{\"error\":\"not_found\"}");
        break;
    case 405:
        status = "405 Method Not Allowed";
        strcpy(body, "{\"error\":\"method_not_allowed\"}");
        break;
    case 415:
        status = "415 Unsupported Media Type";
        strcpy(body, "{\"error\":\"binary_required\"}");
        break;
    case 422:
        status = "422 Unprocessable Content";
        strcpy(body, "{\"error\":\"invalid_scenario\"}");
        break;
    case 431:
        status = "431 Request Header Fields Too Large";
        strcpy(body, "{\"error\":\"headers_too_large\"}");
        break;
    default:
        status = "400 Bad Request";
        strcpy(body, "{\"error\":\"bad_request\"}");
        break;
    }
    strcpy(buffer, "HTTP/1.1 ");
    strcat(buffer, status);
    if (code == 405) {
        bool postOnly = route == HTTP_STRIP_TEST || route == HTTP_SCENARIO || route == HTTP_UPLOAD;
        strcat(buffer, postOnly ? "\r\nAllow: POST" : "\r\nAllow: GET, HEAD");
    }
    strcat(buffer, "\r\nContent-Type: application/json\r\nCache-Control: no-store"
                   "\r\nConnection: close\r\nContent-Length: ");
    char *end = httpApi_Number(buffer + strlen(buffer), strlen(body));
    strcpy(end, "\r\n\r\n");
    if (!head) memmove(end + 4, body, strlen(body) + 1U);
    return (uint16_t)strlen(buffer);
}
