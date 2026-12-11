/* What Quish learns when it is allowed to go and look.
 *
 * Offline, Quish only reads the code. When the user asks for the online
 * check, the device follows the link the way a phone would -- redirects, a
 * <meta refresh> -- without cookies and without running any script, reads
 * the page it ends on, the site's certificate, and the domain's registration
 * date from RDAP. This file holds everything about that which is not I/O:
 * the facts the probe gathers, the parsers for what it reads, and the grade.
 *
 * The online grade can only go DOWN from the offline one. A site can show a
 * clean page to one visitor and a phishing page to the next (cloaking), and
 * Quish never runs the page's scripts, so a clean look earns nothing.
 *
 * No allocation and no I/O, like the rest of the engine.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "qs_code.h"

#ifdef __cplusplus
extern "C" {
#endif

#define QS_WEB_HOPS 10
#define QS_WEB_FIND_MAX 12

typedef enum {
    QsWebOk = 0, /* reached a page and read it */
    QsWebNoNetwork, /* no route, no DNS: the device is not online */
    QsWebNoAnswer, /* the name or the server is gone, or it timed out */
    QsWebTlsFailed, /* the certificate did not verify */
    QsWebTooManyHops, /* more redirects than QS_WEB_HOPS */
    QsWebNotWeb, /* not an http(s) link: nothing to follow */
} QsWebOutcome;

typedef struct {
    char url[GK_URL_MAX];
    int status; /* HTTP status this address answered with, 0 if none */
} QsWebHop;

typedef struct {
    QsWebOutcome outcome;
    char error[64]; /* the network's own words, shown small */

    /* hop[0] is the address in the code; the last is where it ended */
    QsWebHop hop[QS_WEB_HOPS + 1];
    uint8_t hop_count;
    bool via_meta_refresh;

    /* the page it ended on */
    bool html;
    char title[QS_FIELD_MAX];
    bool asks_password;
    bool asks_card;
    bool form_offsite;
    char form_host[64];
    bool script_redirect;

    /* the final site's certificate (https only) */
    bool tls;
    char cert_issuer[48];
    int cert_age_days; /* -1 unknown */

    /* the final site's domain */
    int domain_age_days; /* -1 unknown */
    int domain_year; /* 0 unknown */
} QsWebFacts;

void qs_web_facts_init(QsWebFacts* f);
const char* qs_web_final_url(const QsWebFacts* f);

/* ------------------------------------------------------------- parsers */

/** Read an HTML page (or its first part). Fills title, asks_password,
 *  asks_card, form_offsite/form_host and script_redirect. If the page moves
 *  on with <meta http-equiv="refresh">, its target is copied to `refresh`
 *  as written (possibly relative) and true is returned. */
bool qs_web_scan_html(const char* html, size_t len, const char* page_url, QsWebFacts* f, char* refresh,
                      size_t refresh_cap);

/** Find the registration date in an RDAP domain answer. */
bool qs_web_rdap_registered(const char* json, size_t len, int* y, int* m, int* d);

/** Parse a certificate date: "Jan  2 03:04:05 2025 GMT" or "2025-01-02...". */
bool qs_web_parse_date(const char* s, int* y, int* m, int* d);

/** Days since 1970-01-01 for a calendar date. */
long qs_web_days(int y, int m, int d);

/* --------------------------------------------------------------- grade */

typedef struct {
    const char* label; /* what was found */
    char detail[72]; /* its evidence, quoted */
    uint8_t points; /* 0 for a note */
} QsWebFinding;

typedef struct {
    bool reached; /* a page was read: the grade below means something */
    GkVerdictResult final_v; /* the final address graded on its own */
    uint8_t score; /* never above the offline score */
    GkGrade grade;
    const char* word; /* big word under the grade */
    const char* action;
    char headline[QS_FIELD_MAX]; /* where it ended: the registrable domain */
    QsWebFinding find[QS_WEB_FIND_MAX];
    uint8_t find_count;
} QsWebResult;

void qs_web_grade(const QsResult* offline, const QsWebFacts* f, QsWebResult* out);

#ifdef __cplusplus
}
#endif
