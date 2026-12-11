#include "qs_code.h"

#include <string.h>

/* ----------------------------------------------------------- small utils */

static char qs_low(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static bool qs_starts_ci(const char* s, size_t n, const char* head) {
    size_t h = strlen(head);
    if(h > n) return false;
    for(size_t i = 0; i < h; i++)
        if(qs_low(s[i]) != qs_low(head[i])) return false;
    return true;
}

/* Bounded copy that always terminates. */
static void qs_copy(char* dst, size_t cap, const char* src, size_t n) {
    if(!dst || cap == 0) return;
    size_t o = 0;
    for(size_t i = 0; src && i < n && src[i] && o + 1 < cap; i++) dst[o++] = src[i];
    dst[o] = '\0';
}

static void qs_cat(char* dst, size_t cap, const char* s) {
    if(!dst || cap == 0 || !s) return;
    size_t o = strlen(dst);
    while(*s && o + 1 < cap) dst[o++] = *s++;
    dst[o] = '\0';
}

/* Percent-decode a query value; '+' means space in a query string. */
static void qs_decode_value(const char* s, size_t n, char* dst, size_t cap) {
    char tmp[QS_RAW_MAX];
    size_t o = 0;
    for(size_t i = 0; i < n && o + 1 < sizeof(tmp); i++) tmp[o++] = (s[i] == '+') ? ' ' : s[i];
    tmp[o] = '\0';
    gk_percent_decode(tmp, o, dst, cap, NULL, NULL);
}

/* Find `key` in a query string (the part after '?') and decode its value. */
static bool qs_query_get(const char* q, size_t n, const char* key, char* dst, size_t cap) {
    if(dst && cap) dst[0] = '\0';
    size_t klen = strlen(key);
    size_t i = 0;
    while(i < n) {
        size_t end = i;
        while(end < n && q[end] != '&' && q[end] != ';') end++;
        size_t eq = i;
        while(eq < end && q[eq] != '=') eq++;
        if(eq - i == klen && qs_starts_ci(q + i, eq - i, key)) {
            if(eq < end) qs_decode_value(q + eq + 1, end - eq - 1, dst, cap);
            return true;
        }
        i = end + 1;
    }
    return false;
}

static bool qs_is_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static bool qs_is_alnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* ------------------------------------------------------------- Wi-Fi
 *
 * WIFI:T:WPA;S:Cafe Guest;P:pa\;ss;H:false;;
 * Fields in any order; backslash escapes \ ; , : and ".
 */
static void qs_parse_wifi(const char* s, size_t n, QsPayload* p) {
    p->kind = QsKindWifi;
    size_t i = 5; /* past "WIFI:" */
    while(i < n) {
        if(s[i] == ';') {
            i++;
            continue;
        }
        size_t colon = i;
        while(colon < n && s[colon] != ':' && s[colon] != ';') colon++;
        if(colon >= n || s[colon] != ':') break;
        char key[8];
        qs_copy(key, sizeof(key), s + i, colon - i);

        char val[128];
        size_t o = 0;
        size_t j = colon + 1;
        while(j < n && s[j] != ';') {
            if(s[j] == '\\' && j + 1 < n) j++;
            if(o + 1 < sizeof(val)) val[o++] = s[j];
            j++;
        }
        val[o] = '\0';

        if(strcmp(key, "S") == 0 || strcmp(key, "s") == 0)
            qs_copy(p->ssid, sizeof(p->ssid), val, o);
        else if(strcmp(key, "T") == 0 || strcmp(key, "t") == 0)
            qs_copy(p->wifi_security, sizeof(p->wifi_security), val, o);
        else if(strcmp(key, "P") == 0 || strcmp(key, "p") == 0)
            qs_copy(p->wifi_password, sizeof(p->wifi_password), val, o);
        else if(strcmp(key, "H") == 0 || strcmp(key, "h") == 0)
            p->wifi_hidden = (qs_low(val[0]) == 't');
        i = j + 1;
    }
}

/* --------------------------------------------------------------- UPI
 *
 * upi://pay?pa=shop@okbank&pn=Corner%20Shop&am=120.00&cu=INR&tn=Parking
 */
static void qs_parse_upi(const char* s, size_t n, QsPayload* p) {
    p->kind = QsKindUpi;
    const char* q = memchr(s, '?', n);
    if(!q) return;
    size_t qn = n - (size_t)(q + 1 - s);
    qs_query_get(q + 1, qn, "pa", p->account, sizeof(p->account));
    qs_query_get(q + 1, qn, "pn", p->payee, sizeof(p->payee));
    qs_query_get(q + 1, qn, "am", p->amount, sizeof(p->amount));
    qs_query_get(q + 1, qn, "cu", p->currency, sizeof(p->currency));
    qs_query_get(q + 1, qn, "tn", p->note, sizeof(p->note));
    if(!p->currency[0] && p->amount[0]) qs_copy(p->currency, sizeof(p->currency), "INR", 3);
}

/* ------------------------------------------------------- EPC / SEPA
 *
 * BCD\n002\n1\nSCT\nBIC\nName\nIBAN\nEUR12.50\n\nReference\nText
 */
static void qs_parse_sepa(const char* s, size_t n, QsPayload* p) {
    p->kind = QsKindSepa;
    size_t line = 0, start = 0;
    for(size_t i = 0; i <= n; i++) {
        if(i < n && s[i] != '\n') continue;
        size_t end = i;
        if(end > start && s[end - 1] == '\r') end--;
        size_t len = end - start;
        const char* l = s + start;
        switch(line) {
        case 5:
            qs_copy(p->payee, sizeof(p->payee), l, len);
            break;
        case 6:
            qs_copy(p->account, sizeof(p->account), l, len);
            break;
        case 7:
            if(len > 3 && qs_is_alnum(l[0]) && !(l[0] >= '0' && l[0] <= '9')) {
                qs_copy(p->currency, sizeof(p->currency), l, 3);
                qs_copy(p->amount, sizeof(p->amount), l + 3, len - 3);
            } else {
                qs_copy(p->amount, sizeof(p->amount), l, len);
            }
            break;
        case 10:
            qs_copy(p->note, sizeof(p->note), l, len);
            break;
        default:
            break;
        }
        line++;
        start = i + 1;
    }
}

/* ------------------------------------------------------------ crypto */

static const char* const qs_coins[] = {
    "bitcoin", "ethereum", "litecoin", "lightning", "monero", "dogecoin",
    "bitcoincash", "solana", "tron", "ripple", "cardano", "usdt",
};

static bool qs_try_crypto_uri(const char* s, size_t n, QsPayload* p) {
    for(size_t c = 0; c < sizeof(qs_coins) / sizeof(qs_coins[0]); c++) {
        size_t cl = strlen(qs_coins[c]);
        if(n <= cl + 1 || !qs_starts_ci(s, n, qs_coins[c]) || s[cl] != ':') continue;
        p->kind = QsKindCrypto;
        qs_copy(p->coin, sizeof(p->coin), qs_coins[c], cl);
        size_t a = cl + 1;
        while(a < n && s[a] == '/') a++;
        size_t e = a;
        while(e < n && s[e] != '?') e++;
        qs_copy(p->account, sizeof(p->account), s + a, e - a);
        if(e < n) {
            const char* q = s + e + 1;
            size_t qn = n - e - 1;
            if(!qs_query_get(q, qn, "amount", p->amount, sizeof(p->amount)))
                qs_query_get(q, qn, "value", p->amount, sizeof(p->amount));
            qs_query_get(q, qn, "label", p->payee, sizeof(p->payee));
            qs_query_get(q, qn, "message", p->note, sizeof(p->note));
        }
        return true;
    }
    return false;
}

/* A bare address with no scheme: Ethereum 0x + 40 hex, Bitcoin bech32, or a
 * Lightning invoice. Base58 Bitcoin addresses are not matched on shape alone:
 * too many ordinary tokens look like one. */
static bool qs_try_bare_crypto(const char* s, size_t n, QsPayload* p) {
    const char* coin = NULL;
    if(n == 42 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        bool hex = true;
        for(size_t i = 2; i < n; i++) hex = hex && qs_is_hex(s[i]);
        if(hex) coin = "ethereum";
    } else if(n >= 42 && n <= 90 && qs_starts_ci(s, n, "bc1")) {
        bool ok = true;
        for(size_t i = 0; i < n; i++) ok = ok && qs_is_alnum(s[i]);
        if(ok) coin = "bitcoin";
    } else if(n > 20 && (qs_starts_ci(s, n, "lnbc") || qs_starts_ci(s, n, "lntb"))) {
        bool ok = true;
        for(size_t i = 0; i < n; i++) ok = ok && qs_is_alnum(s[i]);
        if(ok) coin = "lightning";
    }
    if(!coin) return false;
    p->kind = QsKindCrypto;
    qs_copy(p->coin, sizeof(p->coin), coin, strlen(coin));
    qs_copy(p->account, sizeof(p->account), s, n);
    return true;
}

/* ----------------------------------------------------------- otpauth */

static void qs_parse_otp(const char* s, size_t n, QsPayload* p) {
    p->kind = QsKindOtp;
    size_t a = 10; /* past "otpauth://" */
    while(a < n && s[a] != '/') a++; /* past "totp" / "hotp" */
    if(a < n) a++;
    size_t e = a;
    while(e < n && s[e] != '?') e++;
    qs_decode_value(s + a, e - a, p->label, sizeof(p->label));
    if(e < n) {
        char secret[160];
        qs_query_get(s + e + 1, n - e - 1, "issuer", p->issuer, sizeof(p->issuer));
        if(qs_query_get(s + e + 1, n - e - 1, "secret", secret, sizeof(secret))) {
            p->secret_len = (uint16_t)strlen(secret);
            memset(secret, 0, sizeof(secret));
        }
    }
    /* The raw text is shown on the details screen, so the secret is masked
     * there too: Quish never displays a 2FA seed, even the user's own. */
    for(char* r = p->raw; *r; r++) {
        if(!(r == p->raw || r[-1] == '?' || r[-1] == '&')) continue;
        if(!qs_starts_ci(r, strlen(r), "secret=")) continue;
        for(char* v = r + 7; *v && *v != '&'; v++) *v = '*';
    }
}

/* ------------------------------------------------- contacts and events */

/* Value of a vCard/iCal property line "KEY:value" or "KEY;params:value". */
static bool qs_card_get(const char* s, size_t n, const char* key, char* dst, size_t cap) {
    size_t klen = strlen(key);
    size_t start = 0;
    for(size_t i = 0; i <= n; i++) {
        if(i < n && s[i] != '\n') continue;
        size_t end = i;
        if(end > start && s[end - 1] == '\r') end--;
        const char* l = s + start;
        size_t len = end - start;
        if(len > klen && qs_starts_ci(l, len, key) && (l[klen] == ':' || l[klen] == ';')) {
            const char* colon = memchr(l + klen, ':', len - klen);
            if(colon) {
                qs_copy(dst, cap, colon + 1, len - (size_t)(colon + 1 - l));
                return true;
            }
        }
        start = i + 1;
    }
    return false;
}

/* MECARD:N:Doe,Jane;TEL:123;URL:https://x;; */
static bool qs_mecard_get(const char* s, size_t n, const char* key, char* dst, size_t cap) {
    size_t klen = strlen(key);
    size_t i = 7; /* past "MECARD:" */
    while(i < n) {
        size_t end = i;
        while(end < n && s[end] != ';') {
            if(s[end] == '\\' && end + 1 < n) end++;
            end++;
        }
        if(end - i > klen && qs_starts_ci(s + i, end - i, key) && s[i + klen] == ':') {
            qs_copy(dst, cap, s + i + klen + 1, end - i - klen - 1);
            return true;
        }
        i = end + 1;
    }
    return false;
}

/* First http(s):// or www. token in free text. */
static bool qs_find_link(const char* s, size_t n, char* dst, size_t cap) {
    for(size_t i = 0; i < n; i++) {
        if(i > 0 && qs_is_alnum(s[i - 1])) continue;
        if(qs_starts_ci(s + i, n - i, "https://") || qs_starts_ci(s + i, n - i, "http://") ||
           qs_starts_ci(s + i, n - i, "www.")) {
            size_t e = i;
            while(e < n && s[e] != ' ' && s[e] != '\n' && s[e] != '\r' && s[e] != '\t' &&
                  s[e] != '"' && s[e] != '<' && s[e] != '>')
                e++;
            /* Sentence punctuation is not part of the link. */
            while(e > i && (s[e - 1] == '.' || s[e - 1] == ',' || s[e - 1] == ')' ||
                            s[e - 1] == ';' || s[e - 1] == '!' || s[e - 1] == '?'))
                e--;
            qs_copy(dst, cap, s + i, e - i);
            return true;
        }
    }
    return false;
}

/* A string with no spaces that looks like host.tld or host.tld/path is opened
 * as a link by most phone scanners, so it is graded as one. */
static bool qs_looks_like_bare_domain(const char* s, size_t n) {
    if(n < 4 || n > 253) return false;
    size_t host_end = 0;
    while(host_end < n && s[host_end] != '/' && s[host_end] != '?' && s[host_end] != '#')
        host_end++;
    size_t dot = 0;
    for(size_t i = 0; i < n; i++)
        if(s[i] == ' ' || s[i] == '\n' || s[i] == '@') return false;
    for(size_t i = 0; i < host_end; i++) {
        char c = s[i];
        if(c == '.') {
            dot = i;
            continue;
        }
        if(!(qs_is_alnum(c) || c == '-' || c == ':')) return false;
    }
    if(dot == 0 || dot + 2 >= host_end) return false;
    for(size_t i = dot + 1; i < host_end; i++) {
        char c = s[i];
        if(c == ':') break;
        if(!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return false;
    }
    return true;
}

/* ------------------------------------------------------------- parse */

bool qs_payload_parse(const uint8_t* data, size_t len, QsPayload* out) {
    if(!out) return false;
    memset(out, 0, sizeof(*out));
    if(!data || len == 0) return false;

    size_t n = len;
    if(n > QS_RAW_MAX - 1) {
        n = QS_RAW_MAX - 1;
        out->raw_truncated = true;
    }
    for(size_t i = 0; i < n; i++) {
        uint8_t c = data[i];
        if(c == 0) {
            n = i; /* a NUL ends the string as far as any phone is concerned */
            out->raw_binary = true;
            break;
        }
        if(c < 0x20 && c != '\n' && c != '\r' && c != '\t') out->raw_binary = true;
        out->raw[i] = (char)c;
    }
    out->raw[n] = '\0';
    out->raw_len = (uint16_t)n;

    /* Phones ignore surrounding whitespace; so do we, for classification. */
    const char* s = out->raw;
    while(n && (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')) {
        s++;
        n--;
    }
    while(n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == '\t'))
        n--;
    if(n == 0) {
        out->kind = QsKindEmpty;
        return true;
    }

    if(qs_starts_ci(s, n, "WIFI:")) {
        qs_parse_wifi(s, n, out);
    } else if(qs_starts_ci(s, n, "upi://")) {
        qs_parse_upi(s, n, out);
    } else if(n > 4 && s[0] == 'B' && s[1] == 'C' && s[2] == 'D' && (s[3] == '\n' || s[3] == '\r')) {
        qs_parse_sepa(s, n, out);
    } else if(qs_starts_ci(s, n, "otpauth://")) {
        qs_parse_otp(s, n, out);
    } else if(qs_try_crypto_uri(s, n, out) || qs_try_bare_crypto(s, n, out)) {
        /* filled in */
    } else if(qs_starts_ci(s, n, "BEGIN:VCARD")) {
        out->kind = QsKindContact;
        if(!qs_card_get(s, n, "FN", out->title, sizeof(out->title)))
            qs_card_get(s, n, "N", out->title, sizeof(out->title));
        if(qs_card_get(s, n, "URL", out->url, sizeof(out->url))) out->has_url = true;
    } else if(qs_starts_ci(s, n, "MECARD:")) {
        out->kind = QsKindContact;
        qs_mecard_get(s, n, "N", out->title, sizeof(out->title));
        if(qs_mecard_get(s, n, "URL", out->url, sizeof(out->url))) out->has_url = true;
    } else if(qs_starts_ci(s, n, "BEGIN:VEVENT") || qs_starts_ci(s, n, "BEGIN:VCALENDAR")) {
        out->kind = QsKindEvent;
        qs_card_get(s, n, "SUMMARY", out->title, sizeof(out->title));
        if(qs_card_get(s, n, "URL", out->url, sizeof(out->url)))
            out->has_url = true;
        else if(qs_find_link(s, n, out->url, sizeof(out->url)))
            out->has_url = true;
    } else if(qs_starts_ci(s, n, "geo:")) {
        out->kind = QsKindPlace;
        qs_copy(out->title, sizeof(out->title), s + 4, n - 4);
    } else if(qs_starts_ci(s, n, "SMSTO:")) {
        /* SMSTO:+441234:message -> sms:+441234 */
        out->kind = QsKindLink;
        size_t e = 6;
        while(e < n && s[e] != ':') e++;
        qs_copy(out->url, sizeof(out->url), "sms:", 4);
        size_t o = strlen(out->url);
        qs_copy(out->url + o, sizeof(out->url) - o, s + 6, e - 6);
        if(e < n) qs_copy(out->note, sizeof(out->note), s + e + 1, n - e - 1);
        out->has_url = true;
    } else if(qs_starts_ci(s, n, "MATMSG:")) {
        out->kind = QsKindLink;
        char to[QS_FIELD_MAX] = {0};
        size_t i = 7;
        while(i < n) {
            size_t end = i;
            while(end < n && s[end] != ';') end++;
            if(qs_starts_ci(s + i, end - i, "TO:")) qs_copy(to, sizeof(to), s + i + 3, end - i - 3);
            i = end + 1;
        }
        qs_copy(out->url, sizeof(out->url), "mailto:", 7);
        qs_cat(out->url, sizeof(out->url), to);
        out->has_url = true;
    } else {
        GkUrl u;
        bool parsed = gk_url_parse(s, n, &u);
        bool known = parsed && u.scheme != GkSchemeNone && u.scheme != GkSchemeOther;
        bool other_with_authority = parsed && u.scheme == GkSchemeOther && u.has_authority;
        bool spaced = memchr(s, ' ', n) || memchr(s, '\n', n);
        if((known || other_with_authority || qs_starts_ci(s, n, "www.") ||
            qs_looks_like_bare_domain(s, n)) &&
           !spaced) {
            out->kind = QsKindLink;
            qs_copy(out->url, sizeof(out->url), s, n);
            out->has_url = true;
            if(u.scheme == GkSchemeGeo) {
                out->kind = QsKindPlace;
                out->has_url = false;
                out->url[0] = '\0';
                qs_copy(out->title, sizeof(out->title), s + 4, n - 4);
            }
        } else {
            out->kind = QsKindText;
            size_t t = 0;
            while(t < n && s[t] != '\n' && t + 1 < sizeof(out->title)) t++;
            qs_copy(out->title, sizeof(out->title), s, t);
            if(qs_find_link(s, n, out->url, sizeof(out->url))) {
                out->has_url = true;
                out->url_embedded = true;
            }
        }
    }

    if(out->has_url && out->kind != QsKindLink) out->url_embedded = true;
    return true;
}

const char* qs_kind_name(QsKind k) {
    switch(k) {
    case QsKindLink:
        return "Link";
    case QsKindWifi:
        return "Wi-Fi login";
    case QsKindUpi:
        return "UPI payment";
    case QsKindSepa:
        return "Bank transfer";
    case QsKindCrypto:
        return "Crypto payment";
    case QsKindOtp:
        return "Two-factor secret";
    case QsKindContact:
        return "Contact card";
    case QsKindPlace:
        return "Map location";
    case QsKindEvent:
        return "Calendar event";
    case QsKindText:
        return "Plain text";
    case QsKindEmpty:
    default:
        return "Empty";
    }
}

/* ------------------------------------------------------------- grade */

static const char* qs_word(QsKind k, GkVerdict v) {
    if(v == GkVerdictDanger) {
        if(k == QsKindWifi) return "DO NOT JOIN";
        if(k == QsKindUpi || k == QsKindSepa || k == QsKindCrypto) return "DO NOT PAY";
    }
    return gk_verdict_name(v);
}

static const char* qs_action(QsKind k, GkVerdict v) {
    if(k == QsKindWifi) {
        switch(v) {
        case GkVerdictOrdinary:
        case GkVerdictCheck:
            return "Join only if the venue gave you this";
        case GkVerdictCaution:
            return "Do not sign in to anything over it";
        default:
            return "Do not join this network";
        }
    }
    if(k == QsKindUpi || k == QsKindSepa || k == QsKindCrypto) {
        switch(v) {
        case GkVerdictOrdinary:
        case GkVerdictCheck:
            return "Check the name in your app before paying";
        case GkVerdictCaution:
            return "Pay another way if you can";
        case GkVerdictSuspicious:
            return "Do not pay with this code";
        default:
            return "Do not pay. Report the code.";
        }
    }
    return gk_verdict_action(v);
}

/* Long addresses are unreadable on 320 pixels; show the ends, which is what a
 * person compares anyway. */
static void qs_abbrev(char* dst, size_t cap, const char* s) {
    size_t n = strlen(s);
    if(n <= 26 || cap < 24) {
        qs_copy(dst, cap, s, n);
        return;
    }
    qs_copy(dst, cap, s, 10);
    qs_cat(dst, cap, "...");
    qs_cat(dst, cap, s + n - 10);
}

static void qs_amount_line(const QsPayload* p, char* dst, size_t cap) {
    if(!p->amount[0]) return;
    if(p->currency[0]) {
        qs_cat(dst, cap, p->currency);
        qs_cat(dst, cap, " ");
    }
    qs_cat(dst, cap, p->amount);
}

void qs_grade(const QsPayload* p, uint8_t codes_in_view, QsResult* out) {
    if(!out) return;
    memset(out, 0, sizeof(*out));
    out->lead = "This code holds";
    out->verdict_word = gk_verdict_name(GkVerdictNothing);
    out->action = "";
    if(!p) return;

    GkExtra x;
    bool many = codes_in_view > 1;

    switch(p->kind) {
    case QsKindWifi: {
        gk_extra_init(&x, GkCapNetwork);
        const char* t = p->wifi_security;
        /* No type at all and no password is how generators write an open
         * network; a WPA code that forgot its password is broken, not open. */
        bool open = qs_starts_ci(t, strlen(t), "nopass") || (!t[0] && !p->wifi_password[0]);
        if(open)
            gk_extra_add(&x, GkSigWifiOpen, NULL);
        else if(qs_starts_ci(t, strlen(t), "WEP"))
            gk_extra_add(&x, GkSigWifiWep, NULL);
        if(p->wifi_hidden) gk_extra_add(&x, GkSigWifiHidden, NULL);
        gk_extra_add(&x, GkSigWifiRemembered, p->ssid);
        if(many) gk_extra_add(&x, GkSigManyCodes, NULL);
        gk_verdict_grade_ex(NULL, &x, &out->v);
        out->graded = true;
        out->lead = "You would join";
        qs_copy(out->headline, sizeof(out->headline), p->ssid[0] ? p->ssid : "(no name)", 60);
        qs_copy(out->subline, sizeof(out->subline), open ? "No password" : t, 32);
        if(!open && p->wifi_hidden) qs_cat(out->subline, sizeof(out->subline), ", hidden");
        break;
    }
    case QsKindUpi:
    case QsKindSepa:
    case QsKindCrypto: {
        gk_extra_init(&x, GkCapPayee);
        if(p->kind == QsKindCrypto) gk_extra_add(&x, GkSigCrypto, p->coin);
        if(p->kind == QsKindUpi) {
            char brand[24];
            if(!p->payee[0]) {
                gk_extra_add(&x, GkSigPayNoName, NULL);
            } else if(gk_text_names_brand(p->payee, brand, sizeof(brand)) &&
                      !gk_text_contains(p->account, brand)) {
                char ev[GK_EVIDENCE_MAX] = {0};
                qs_cat(ev, sizeof(ev), brand);
                qs_cat(ev, sizeof(ev), " vs ");
                qs_cat(ev, sizeof(ev), p->account);
                gk_extra_add(&x, GkSigPayNameMismatch, ev);
            }
        }
        if(p->kind == QsKindSepa && !p->payee[0]) gk_extra_add(&x, GkSigPayNoName, NULL);
        if(p->amount[0]) {
            char ev[GK_EVIDENCE_MAX] = {0};
            qs_amount_line(p, ev, sizeof(ev));
            gk_extra_add(&x, GkSigPayAmount, ev);
        }
        if(many) gk_extra_add(&x, GkSigManyCodes, NULL);
        gk_verdict_grade_ex(NULL, &x, &out->v);
        out->graded = true;
        out->lead = (p->kind == QsKindCrypto) ? "You would send crypto to" : "You would pay";
        if(p->payee[0] && p->kind != QsKindCrypto)
            qs_copy(out->headline, sizeof(out->headline), p->payee, 60);
        else
            qs_abbrev(out->headline, sizeof(out->headline), p->account[0] ? p->account : "(no account)");
        if(p->kind != QsKindCrypto && p->payee[0]) qs_abbrev(out->subline, sizeof(out->subline), p->account);
        if(p->amount[0]) {
            if(out->subline[0]) qs_cat(out->subline, sizeof(out->subline), "  ");
            qs_amount_line(p, out->subline, sizeof(out->subline));
        }
        break;
    }
    default:
        if(p->has_url) {
            gk_extra_init(&x, GkCapNoSite);
            if(many) gk_extra_add(&x, GkSigManyCodes, NULL);
            gk_verdict_grade_ex(p->url, &x, &out->v);
            out->graded = out->v.grade != GkGradeNone;

            GkUrl u;
            gk_url_parse(p->url, 0, &u);
            const char* lead = p->url_embedded ? "The text links to" : "Your phone goes to";
            switch(u.scheme) {
            case GkSchemeTel:
                lead = "Your phone would call";
                break;
            case GkSchemeSms:
                lead = "Your phone would text";
                break;
            case GkSchemeMailto:
                lead = "Your phone would email";
                break;
            case GkSchemeMarket:
                lead = "Opens the app store at";
                break;
            case GkSchemeJavascript:
            case GkSchemeData:
            case GkSchemeIntent:
            case GkSchemeFile:
                lead = "Your phone would run";
                break;
            default:
                break;
            }
            out->lead = lead;
            if(!gk_scheme_is_web(u.scheme) && u.scheme != GkSchemeNone) {
                char tmp[QS_FIELD_MAX];
                gk_span_copy(u.raw, u.path, tmp, sizeof(tmp));
                if(!tmp[0]) qs_copy(tmp, sizeof(tmp), gk_scheme_name(u.scheme), 16);
                qs_abbrev(out->headline, sizeof(out->headline), tmp);
            } else {
                qs_copy(
                    out->headline,
                    sizeof(out->headline),
                    out->v.registrable[0] ? out->v.registrable : out->v.host,
                    QS_FIELD_MAX);
            }
            qs_abbrev(out->subline, sizeof(out->subline), out->v.host);
        } else {
            /* Nothing that opens or pays. Say what it is and stop. */
            out->graded = false;
            out->lead = "This code holds";
            switch(p->kind) {
            case QsKindOtp:
                qs_copy(out->headline, sizeof(out->headline), "A two-factor secret", 40);
                qs_copy(out->subline, sizeof(out->subline), p->issuer[0] ? p->issuer : p->label, 60);
                out->action = "If it is yours, never show it again";
                break;
            case QsKindContact:
                qs_copy(out->headline, sizeof(out->headline), p->title[0] ? p->title : "A contact", 60);
                qs_copy(out->subline, sizeof(out->subline), "Contact card, no link", 40);
                out->action = "Nothing here opens anything";
                break;
            case QsKindPlace:
                qs_copy(out->headline, sizeof(out->headline), "A map location", 40);
                qs_copy(out->subline, sizeof(out->subline), p->title, 60);
                out->action = "Opens your maps app, nothing else";
                break;
            case QsKindEvent:
                qs_copy(out->headline, sizeof(out->headline), p->title[0] ? p->title : "An event", 60);
                qs_copy(out->subline, sizeof(out->subline), "Calendar entry, no link", 40);
                out->action = "Nothing here opens anything";
                break;
            case QsKindEmpty:
                qs_copy(out->headline, sizeof(out->headline), "Nothing", 8);
                out->action = "The code is empty";
                break;
            default:
                qs_abbrev(out->headline, sizeof(out->headline), p->title[0] ? p->title : "Text");
                qs_copy(out->subline, sizeof(out->subline), "Plain text, no link", 40);
                out->action = "Nothing here opens anything";
                break;
            }
            out->verdict_word = "NOT A LINK";
            return;
        }
        break;
    }

    out->verdict_word = qs_word(p->kind, out->v.verdict);
    out->action = qs_action(p->kind, out->v.verdict);
}
