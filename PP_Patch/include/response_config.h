#ifndef PLUGPET_RESPONSE_CONFIG_H
#define PLUGPET_RESPONSE_CONFIG_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Shared by the node inspector and DLL. Commands are single protocol lines. */
typedef struct response_config {
    char command[3][256];
    int delay_ms;
} response_config;

static inline const char *response_space(const char *p)
{
    return p + strspn(p, " \t\r\n");
}

static inline bool response_parse(const char *json, response_config *out)
{
    static const char *keys[] = {"\"enter\"", "\"after\"", "\"exit\"", "\"delay_ms\""};
    response_config config = {0};
    unsigned seen = 0;
    if (!json) return false;
    const char *p = response_space(json);
    if (*p++ != '{') return false;
    for (;;) {
        p = response_space(p);
        int field = 0;
        while (field < 4 && strncmp(p, keys[field], strlen(keys[field]))) ++field;
        if (field == 4 || (seen & (1u << field))) return false;
        seen |= 1u << field;
        p = response_space(p + strlen(keys[field]));
        if (*p++ != ':') return false;
        p = response_space(p);
        if (field == 3) {
            char *end;
            if (*p < '0' || *p > '9') return false;
            long delay = strtol(p, &end, 10);
            if (delay > 3600000 || (*p == '0' && end != p + 1)) return false;
            config.delay_ms = (int)delay;
            p = end;
        } else {
            if (*p++ != '"') return false;
            size_t n = 0;
            while (*p != '"') {
                if ((unsigned char)*p < 32 || n >= sizeof(config.command[0]) - 1) return false;
                if (*p == '\\' && *++p != '\\' && *p != '"') return false;
                config.command[field][n++] = *p++;
            }
            ++p;
        }
        p = response_space(p);
        if (*p == '}') break;
        if (*p++ != ',') return false;
    }
    if (*response_space(p + 1) || !config.command[0][0]) return false;
    *out = config;
    return true;
}
#endif
