/*
 * Xmas Illumination HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "http_api.h"
#include "ntp_client.h"
#include "strip_test.h"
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

typedef enum { HTTP_HEALTH, HTTP_RTC, HTTP_STRIP_TEST } HttpRoute_TypeDef;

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
    if (StripTest_IsActive()) return 409;
    return StripTest_Start(program, pixels, nowMs) ? 202 : 400;
}

/** @brief Route a complete, bodyless request. Ignore unrelated headers. */
static unsigned httpApi_Route(char *cursor, HttpRoute_TypeDef *route, uint32_t nowMs, bool ready)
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
    bool testHeader = false;
    bool invalidTestHeader = false;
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
            if (length || *value != '0' || value[1 + strspn(value + 1, " \t")]) return 400;
            length = true;
        } else if (!strcmp(name, "x-strip-test")) {
            if (testHeader || *value != '1' || value[1 + strspn(value + 1, " \t")]) {
                invalidTestHeader = true;
            }
            testHeader = true;
        } else if (!strcmp(name, "transfer-encoding")) {
            return 400;
        }
    }
    if (requireHost && !host) return 400;
    static const char testPath[] = "/api/v1/strip/test";
    size_t n = sizeof(testPath) - 1U;
    if (!strncmp(path, testPath, n) && (!path[n] || path[n] == '?')) {
        *route = HTTP_STRIP_TEST;
        if (strcmp(method, "POST")) return 405;
        /* A cross-origin browser cannot send this header without a preflight. */
        if (!testHeader || invalidTestHeader || *cursor || !path[n]) return 400;
        return httpApi_StripTest(path + n + 1U, nowMs, ready);
    }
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
    if (memchr(buffer, '\0', size)) {
        code = 400;
    } else if (strstr(buffer, "\r\n\r\n")) {
        code = httpApi_Route(buffer, &route, nowMs, outputReady);
    } else if (size == HTTP_API_LIMIT) {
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
        strcpy(body, "{\"status\":\"accepted\",\"duration_ms\":3000}");
        break;
    case 409:
        status = "409 Conflict";
        strcpy(body, "{\"error\":\"test_active\"}");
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
        strcat(buffer, route == HTTP_STRIP_TEST ? "\r\nAllow: POST" : "\r\nAllow: GET, HEAD");
    }
    strcat(buffer, "\r\nContent-Type: application/json\r\nCache-Control: no-store"
                   "\r\nConnection: close\r\nContent-Length: ");
    char *end = httpApi_Number(buffer + strlen(buffer), strlen(body));
    strcpy(end, "\r\n\r\n");
    if (!head) memmove(end + 4, body, strlen(body) + 1U);
    return (uint16_t)strlen(buffer);
}
