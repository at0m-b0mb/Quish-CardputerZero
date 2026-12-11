/* See qs_web.h. */
#include "qs_web.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------- helpers */

static int lc(int c) {
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static bool is_space(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static bool is_digit(int c) {
    return c >= '0' && c <= '9';
}

/* case-insensitive search of `n` in the first `hl` bytes of `h` */
static const char* ci_find(const char* h, size_t hl, const char* n) {
    const size_t nl = strlen(n);
    if(nl == 0 || hl < nl) return NULL;
    for(size_t i = 0; i + nl <= hl; i++) {
        size_t j = 0;
        while(j < nl && lc((unsigned char)h[i + j]) == lc((unsigned char)n[j])) j++;
        if(j == nl) return h + i;
    }
    return NULL;
}

static bool ci_eq(const char* a, const char* b) {
    while(*a && *b) {
        if(lc((unsigned char)*a) != lc((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == *b;
}

static void copy_str(char* dst, size_t cap, const char* src, size_t len) {
    if(cap == 0) return;
    if(len >= cap) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}

/* The value of attribute `name` inside one tag (from '<' to '>'). The name
 * must start a word, so "type" does not match "data-type". */
static bool tag_attr(const char* tag, size_t tl, const char* name, char* out, size_t cap) {
    const size_t nl = strlen(name);
    size_t pos = 0;
    while(pos < tl) {
        const char* hit = ci_find(tag + pos, tl - pos, name);
        if(!hit) return false;
        const size_t at = (size_t)(hit - tag);
        pos = at + nl;
        if(at == 0 || !is_space((unsigned char)tag[at - 1])) continue;
        size_t i = at + nl;
        while(i < tl && is_space((unsigned char)tag[i])) i++;
        if(i >= tl || tag[i] != '=') continue;
        i++;
        while(i < tl && is_space((unsigned char)tag[i])) i++;
        if(i >= tl) return false;
        size_t start, end;
        if(tag[i] == '"' || tag[i] == '\'') {
            const char q = tag[i];
            start = i + 1;
            end = start;
            while(end < tl && tag[end] != q) end++;
        } else {
            start = i;
            end = start;
            while(end < tl && !is_space((unsigned char)tag[end]) && tag[end] != '>') end++;
        }
        copy_str(out, cap, tag + start, end - start);
        return true;
    }
    return false;
}

/* Calls `fn` for every <name ...> tag. Stops early if fn returns false. */
typedef bool (*tag_fn)(const char* tag, size_t len, void* ctx);
static void each_tag(const char* html, size_t len, const char* name, tag_fn fn, void* ctx) {
    char open[16];
    snprintf(open, sizeof(open), "<%s", name);
    size_t pos = 0;
    while(pos < len) {
        const char* hit = ci_find(html + pos, len - pos, open);
        if(!hit) return;
        const size_t at = (size_t)(hit - html);
        const size_t after = at + strlen(open);
        /* "<input" must not match "<inputs" */
        if(after < len && !is_space((unsigned char)html[after]) && html[after] != '>' && html[after] != '/') {
            pos = after;
            continue;
        }
        const char* end = memchr(html + at, '>', len - at);
        const size_t tl = end ? (size_t)(end - (html + at)) + 1 : len - at;
        if(!fn(html + at, tl, ctx)) return;
        pos = at + tl;
    }
}

/* registrable domain of a URL, lower case; "" if none */
static void registrable_of(const char* url, char* out, size_t cap) {
    out[0] = 0;
    GkUrl u;
    if(!url || !gk_url_parse(url, 0, &u) || u.registrable.len == 0) return;
    gk_span_copy(url, u.registrable, out, cap);
    for(char* p = out; *p; p++) *p = (char)lc((unsigned char)*p);
}

/* ------------------------------------------------------------- facts */

void qs_web_facts_init(QsWebFacts* f) {
    memset(f, 0, sizeof(*f));
    f->cert_age_days = -1;
    f->domain_age_days = -1;
}

const char* qs_web_final_url(const QsWebFacts* f) {
    if(f->hop_count == 0) return "";
    return f->hop[f->hop_count - 1].url;
}

/* ------------------------------------------------------------- html */

typedef struct {
    QsWebFacts* f;
    const char* page_reg;
} HtmlCtx;

static bool on_input(const char* tag, size_t tl, void* vctx) {
    HtmlCtx* c = vctx;
    char v[64];
    if(tag_attr(tag, tl, "type", v, sizeof(v)) && ci_eq(v, "password")) c->f->asks_password = true;
    static const char* const card[] = {"cc-number", "cc-csc", "cc-exp", "cardnumber", "card-number", "card_number",
                                       "ccnumber", "cvv", "cvc"};
    const char* attrs[] = {"autocomplete", "name", "id"};
    for(size_t a = 0; a < 3; a++) {
        if(!tag_attr(tag, tl, attrs[a], v, sizeof(v))) continue;
        for(size_t k = 0; k < sizeof(card) / sizeof(card[0]); k++) {
            if(ci_find(v, strlen(v), card[k])) c->f->asks_card = true;
        }
    }
    return true;
}

static bool on_form(const char* tag, size_t tl, void* vctx) {
    HtmlCtx* c = vctx;
    char action[GK_URL_MAX];
    if(!tag_attr(tag, tl, "action", action, sizeof(action))) return true;
    char abs[GK_URL_MAX];
    if(action[0] == '/' && action[1] == '/') {
        snprintf(abs, sizeof(abs), "https:%s", action);
    } else if(ci_find(action, 8, "http://") == action || ci_find(action, 8, "https://") == action) {
        snprintf(abs, sizeof(abs), "%s", action);
    } else {
        return true; /* relative: the same site */
    }
    char reg[64];
    registrable_of(abs, reg, sizeof(reg));
    if(reg[0] && c->page_reg[0] && strcmp(reg, c->page_reg) != 0) {
        c->f->form_offsite = true;
        snprintf(c->f->form_host, sizeof(c->f->form_host), "%s", reg);
        return false;
    }
    return true;
}

typedef struct {
    char* out;
    size_t cap;
    bool found;
} RefreshCtx;

static bool on_meta(const char* tag, size_t tl, void* vctx) {
    RefreshCtx* c = vctx;
    char v[32];
    if(!tag_attr(tag, tl, "http-equiv", v, sizeof(v)) || !ci_eq(v, "refresh")) return true;
    char content[GK_URL_MAX];
    if(!tag_attr(tag, tl, "content", content, sizeof(content))) return true;
    const char* u = ci_find(content, strlen(content), "url");
    if(!u) return true; /* a timed reload of the same page */
    u += 3;
    while(is_space((unsigned char)*u)) u++;
    if(*u != '=') return true;
    u++;
    while(is_space((unsigned char)*u) || *u == '\'' || *u == '"') u++;
    size_t n = strlen(u);
    while(n > 0 && (is_space((unsigned char)u[n - 1]) || u[n - 1] == '\'' || u[n - 1] == '"')) n--;
    if(n == 0) return true;
    copy_str(c->out, c->cap, u, n);
    c->found = true;
    return false;
}

static void read_title(const char* html, size_t len, char* out, size_t cap) {
    out[0] = 0;
    const char* t = ci_find(html, len, "<title");
    if(!t) return;
    const char* gt = memchr(t, '>', len - (size_t)(t - html));
    if(!gt) return;
    gt++;
    const size_t rest = len - (size_t)(gt - html);
    const char* end = ci_find(gt, rest, "</title");
    const size_t tl = end ? (size_t)(end - gt) : rest;
    size_t o = 0;
    bool space = false;
    for(size_t i = 0; i < tl && o + 1 < cap; i++) {
        unsigned char ch = (unsigned char)gt[i];
        if(is_space(ch)) {
            space = o > 0;
            continue;
        }
        if(space && o + 1 < cap) out[o++] = ' ';
        space = false;
        if(ch == '&') {
            static const struct {
                const char* ent;
                char ch;
            } ents[] = {{"&amp;", '&'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&apos;", '\''}, {"&lt;", '<'}, {"&gt;", '>'},
                        {"&nbsp;", ' '}};
            bool done = false;
            for(size_t e = 0; e < sizeof(ents) / sizeof(ents[0]); e++) {
                const size_t el = strlen(ents[e].ent);
                if(i + el <= tl && ci_find(gt + i, el, ents[e].ent) == gt + i) {
                    out[o++] = ents[e].ch;
                    i += el - 1;
                    done = true;
                    break;
                }
            }
            if(done) continue;
        }
        if(ch < 32) continue;
        out[o++] = (char)ch;
    }
    while(o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

bool qs_web_scan_html(const char* html, size_t len, const char* page_url, QsWebFacts* f, char* refresh,
                      size_t refresh_cap) {
    if(refresh && refresh_cap) refresh[0] = 0;
    if(!html || len == 0) return false;
    f->html = true;
    read_title(html, len, f->title, sizeof(f->title));

    char page_reg[64];
    registrable_of(page_url, page_reg, sizeof(page_reg));
    HtmlCtx hc = {f, page_reg};
    each_tag(html, len, "input", on_input, &hc);
    each_tag(html, len, "form", on_form, &hc);

    static const char* const moves[] = {"location.href", "location.replace(", "location.assign(", "window.location=",
                                        "window.location =", "document.location", "top.location"};
    for(size_t k = 0; k < sizeof(moves) / sizeof(moves[0]); k++) {
        if(ci_find(html, len, moves[k])) f->script_redirect = true;
    }

    if(!refresh || refresh_cap == 0) return false;
    RefreshCtx rc = {refresh, refresh_cap, false};
    each_tag(html, len, "meta", on_meta, &rc);
    return rc.found;
}

/* ------------------------------------------------------------- dates */

long qs_web_days(int y, int m, int d) {
    /* days from civil, proleptic Gregorian */
    y -= m <= 2;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static bool valid_date(int y, int m, int d) {
    return y >= 1985 && y <= 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

bool qs_web_parse_date(const char* s, int* y, int* m, int* d) {
    if(!s) return false;
    while(is_space((unsigned char)*s)) s++;
    if(is_digit((unsigned char)s[0]) && is_digit((unsigned char)s[1]) && is_digit((unsigned char)s[2]) &&
       is_digit((unsigned char)s[3]) && s[4] == '-') {
        int yy = 0, mm = 0, dd = 0;
        if(sscanf(s, "%4d-%2d-%2d", &yy, &mm, &dd) != 3 || !valid_date(yy, mm, dd)) return false;
        *y = yy;
        *m = mm;
        *d = dd;
        return true;
    }
    static const char* const mon[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                      "jul", "aug", "sep", "oct", "nov", "dec"};
    int mm = 0;
    for(int i = 0; i < 12; i++) {
        if(lc((unsigned char)s[0]) == mon[i][0] && lc((unsigned char)s[1]) == mon[i][1] &&
           lc((unsigned char)s[2]) == mon[i][2]) {
            mm = i + 1;
        }
    }
    if(!mm) return false;
    int dd = 0, hh = 0, mi = 0, ss = 0, yy = 0;
    if(sscanf(s + 3, " %d %d:%d:%d %d", &dd, &hh, &mi, &ss, &yy) != 5 || !valid_date(yy, mm, dd)) return false;
    *y = yy;
    *m = mm;
    *d = dd;
    return true;
}

bool qs_web_rdap_registered(const char* json, size_t len, int* y, int* m, int* d) {
    if(!json) return false;
    size_t pos = 0;
    while(pos < len) {
        const char* hit = ci_find(json + pos, len - pos, "\"registration\"");
        if(!hit) return false;
        const size_t at = (size_t)(hit - json);
        pos = at + 14;
        /* the event object around it: eventDate may come before or after */
        size_t lo = at;
        while(lo > 0 && json[lo] != '{') lo--;
        size_t hi = at;
        while(hi < len && json[hi] != '}') hi++;
        const char* ed = ci_find(json + lo, hi - lo, "\"eventDate\"");
        if(!ed) continue;
        const char* q = memchr(ed + 11, '"', (size_t)(json + hi - (ed + 11)));
        if(!q) continue;
        char buf[32];
        const char* qe = memchr(q + 1, '"', (size_t)(json + hi - (q + 1)));
        if(!qe) continue;
        copy_str(buf, sizeof(buf), q + 1, (size_t)(qe - q - 1));
        if(qs_web_parse_date(buf, y, m, d)) return true;
    }
    return false;
}

/* ------------------------------------------------------------- grade */

static GkGrade grade_of(uint8_t s) {
    if(s >= gk_grade_floor(GkGradeAPlus)) return GkGradeAPlus;
    if(s >= gk_grade_floor(GkGradeA)) return GkGradeA;
    if(s >= gk_grade_floor(GkGradeB)) return GkGradeB;
    if(s >= gk_grade_floor(GkGradeC)) return GkGradeC;
    if(s >= gk_grade_floor(GkGradeD)) return GkGradeD;
    return GkGradeF;
}

static GkVerdict verdict_of(GkGrade g) {
    switch(g) {
    case GkGradeAPlus:
    case GkGradeA: return GkVerdictOrdinary;
    case GkGradeB: return GkVerdictCheck;
    case GkGradeC: return GkVerdictCaution;
    case GkGradeD: return GkVerdictSuspicious;
    case GkGradeF: return GkVerdictDanger;
    default: return GkVerdictNothing;
    }
}

static void add(QsWebResult* r, const char* label, uint8_t points, const char* detail) {
    if(r->find_count >= QS_WEB_FIND_MAX) return;
    QsWebFinding* x = &r->find[r->find_count++];
    x->label = label;
    x->points = points;
    snprintf(x->detail, sizeof(x->detail), "%s", detail ? detail : "");
}

/* does the registrable domain carry the brand's name? letters and digits only */
static bool domain_has_brand(const char* reg, const char* brand) {
    char b[40];
    size_t o = 0;
    for(const char* p = brand; *p && o + 1 < sizeof(b); p++) {
        const int c = lc((unsigned char)*p);
        if((c >= 'a' && c <= 'z') || is_digit(c)) b[o++] = (char)c;
    }
    b[o] = 0;
    return o > 0 && strstr(reg, b) != NULL;
}

void qs_web_grade(const QsResult* off, const QsWebFacts* f, QsWebResult* out) {
    memset(out, 0, sizeof(*out));
    out->score = off->v.score;
    out->grade = off->v.grade;
    out->word = off->verdict_word;
    out->action = off->action;
    snprintf(out->headline, sizeof(out->headline), "%s", off->headline);
    char d[96];

    switch(f->outcome) {
    case QsWebNotWeb:
        add(out, "Not a web address", 0, "Only http and https links can be followed");
        return;
    case QsWebNoNetwork:
        add(out, "Not online", 0, "Join a Wi-Fi network, then try again");
        return;
    case QsWebNoAnswer:
        add(out, "Nothing answered", 0, f->error[0] ? f->error : "The link may have been taken down");
        add(out, "Why that can happen", 0, "The address never existed, was taken down, or is not answering now");
        return;
    case QsWebTlsFailed:
    case QsWebTooManyHops:
    case QsWebOk: break;
    }

    const char* final_url = qs_web_final_url(f);
    char start_reg[64], final_reg[64];
    registrable_of(f->hop_count ? f->hop[0].url : "", start_reg, sizeof(start_reg));
    registrable_of(final_url, final_reg, sizeof(final_reg));
    if(final_reg[0]) snprintf(out->headline, sizeof(out->headline), "%s", final_reg);

    uint8_t base = off->v.score;
    uint16_t minus = 0;

    if(f->outcome == QsWebTlsFailed) {
        add(out, "Its certificate did not check out", 40, final_reg);
        minus += 40;
    } else if(f->outcome == QsWebTooManyHops) {
        snprintf(d, sizeof(d), "more than %d addresses, and still going", QS_WEB_HOPS);
        add(out, "It kept redirecting", 15, d);
        minus += 15;
    } else {
        out->reached = true;
        gk_verdict_grade_url(final_url, &out->final_v);
        if(out->final_v.grade != GkGradeNone && out->final_v.score < base) base = out->final_v.score;
    }

    /* where it went */
    const int redirects = f->hop_count > 0 ? f->hop_count - 1 : 0;
    if(final_reg[0] && start_reg[0] && strcmp(final_reg, start_reg) != 0) {
        snprintf(d, sizeof(d), "%s, not %s", final_reg, start_reg);
        add(out, "Ends at another domain", 0, d);
    }
    if(out->reached && out->final_v.grade != GkGradeNone && out->final_v.score < off->v.score) {
        snprintf(d, sizeof(d), "%s %u on its own", gk_grade_name(out->final_v.grade), out->final_v.score);
        add(out, "The address it ends on grades lower", 0, d);
    }
    if(redirects > 0 && f->outcome != QsWebTooManyHops) {
        snprintf(d, sizeof(d), "%d time%s%s", redirects, redirects == 1 ? "" : "s",
                 f->via_meta_refresh ? ", once by the page itself" : "");
        const uint8_t pts = redirects >= 4 ? 5 : 0;
        add(out, "Redirected", pts, d);
        minus += pts;
    }

    /* who owns it, and since when */
    if(f->domain_age_days >= 0 && f->domain_age_days < 30) {
        snprintf(d, sizeof(d), "%s, %d day%s ago", final_reg, f->domain_age_days, f->domain_age_days == 1 ? "" : "s");
        add(out, "Domain registered this month", 30, d);
        minus += 30;
    } else if(f->domain_age_days >= 0 && f->domain_age_days < 180) {
        snprintf(d, sizeof(d), "%s, %d days ago", final_reg, f->domain_age_days);
        add(out, "Domain registered recently", 12, d);
        minus += 12;
    } else if(f->domain_year > 0) {
        snprintf(d, sizeof(d), "%s, in %d", final_reg, f->domain_year);
        add(out, "Domain registered years ago", 0, d);
    } else if(out->reached) {
        GkUrl fu;
        if(gk_url_parse(final_url, 0, &fu) && fu.host_form == GkHostName && fu.label_count > 1) {
            add(out, "Domain age not found", 0, "the registry did not say");
        }
    }

    /* what the page wants */
    if(out->reached) {
        char brand[40];
        if(f->title[0] && gk_text_names_brand(f->title, brand, sizeof(brand)) && !domain_has_brand(final_reg, brand)) {
            const uint8_t pts = f->asks_password || f->asks_card ? 35 : 15;
            if(brand[0] >= 'a' && brand[0] <= 'z') brand[0] = (char)(brand[0] - 32);
            snprintf(d, sizeof(d), "says %s, the address is %s", brand, final_reg);
            add(out, "The page names someone else", pts, d);
            minus += pts;
        }
        const bool plain = strncmp(final_url, "http://", 7) == 0;
        if(f->asks_password) {
            const uint8_t pts = plain ? 25 : 8;
            add(out, plain ? "Asks for a password over plain http" : "Asks for a password", pts,
                plain ? "anyone on the network can read it" : "a sign-in form");
            minus += pts;
        }
        if(f->asks_card) {
            add(out, "Asks for card details", 15, "a card number or security code field");
            minus += 15;
        }
        if(f->form_offsite) {
            snprintf(d, sizeof(d), "what you type goes to %s", f->form_host);
            add(out, "Sends its form to another site", 15, d);
            minus += 15;
        }
        if(f->script_redirect) add(out, "Moves on by script", 0, "Quish does not run scripts, so it stopped here");
        const int status = f->hop_count ? f->hop[f->hop_count - 1].status : 0;
        if(status >= 400) {
            snprintf(d, sizeof(d), "HTTP %d", status);
            add(out, "The page answered with an error", 0, d);
        }
        if(f->title[0]) add(out, "Page title", 0, f->title);
        if(f->tls && f->cert_age_days >= 0 && f->cert_age_days <= 2) {
            snprintf(d, sizeof(d), "%d day%s old", f->cert_age_days, f->cert_age_days == 1 ? "" : "s");
            add(out, "Brand-new certificate", 0, d);
        }
        if(f->tls && f->cert_issuer[0]) add(out, "Certificate from", 0, f->cert_issuer);
    }

    int s = (int)base - (int)minus;
    if(s < 0) s = 0;
    if(s > off->v.score) s = off->v.score; /* online can only lower it */
    out->score = (uint8_t)s;
    out->grade = grade_of(out->score);
    out->word = gk_verdict_name(verdict_of(out->grade));
    out->action = gk_verdict_action(verdict_of(out->grade));

    /* worst first, notes last; stable */
    for(uint8_t i = 1; i < out->find_count; i++) {
        QsWebFinding x = out->find[i];
        int j = i - 1;
        while(j >= 0 && out->find[j].points < x.points) {
            out->find[j + 1] = out->find[j];
            j--;
        }
        out->find[j + 1] = x;
    }
}
