/*
 * Xmas Illumination read-only HTTP service.
 * Copyright (C) 2026 Dmitry Slobodchikov
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "http_api.h"
#include "ntp_client.h"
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

/** @brief Route a complete, bodyless request. Ignore unrelated headers. */
static unsigned httpApi_Route(char *cursor, bool *rtc)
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
        } else if (!strcmp(name, "transfer-encoding")) {
            return 400;
        }
    }
    if (requireHost && !host) return 400;
    *rtc = !strcmp(path, "/api/v1/rtc");
    if (!*rtc && strcmp(path, "/health")) return 404;
    return !strcmp(method, "GET") || !strcmp(method, "HEAD") ? 200 : 405;
}

uint16_t HttpApi_Process(char *buffer, uint16_t size, uint32_t nowMs, bool outputReady)
{
    buffer[size] = '\0';
    bool head = !strncmp(buffer, "HEAD ", 5U);
    bool rtc = false;
    unsigned code;
    if (memchr(buffer, '\0', size)) {
        code = 400;
    } else if (strstr(buffer, "\r\n\r\n")) {
        code = httpApi_Route(buffer, &rtc);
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
        if (rtc) {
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
    if (code == 405) strcat(buffer, "\r\nAllow: GET, HEAD");
    strcat(buffer, "\r\nContent-Type: application/json\r\nCache-Control: no-store"
                   "\r\nConnection: close\r\nContent-Length: ");
    char *end = httpApi_Number(buffer + strlen(buffer), strlen(body));
    strcpy(end, "\r\n\r\n");
    if (!head) memmove(end + 4, body, strlen(body) + 1U);
    return (uint16_t)strlen(buffer);
}
