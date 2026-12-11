/*
 * SPDX-License-Identifier: MIT
 */
#include "link_probe.h"

#include <cstdio>
#include <cstring>
#include <ctime>

#if QUISH_HAVE_CURL
#include <curl/curl.h>
#endif

namespace platform {

LinkProbe::~LinkProbe() {
    cancel_.store(true);
    if (worker_.joinable()) worker_.join();
}

/* Does not wait: the run notices within a moment and drops its result. */
void LinkProbe::cancel() {
    gen_.fetch_add(1);
    cancel_.store(true);
    std::lock_guard<std::mutex> lock(mutex_);
    ready_ = false;
}

void LinkProbe::start(const std::string& url) {
    cancel();
    if (worker_.joinable()) worker_.join();
    cancel_.store(false);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ready_ = false;
    }
    busy_.store(true);
    set_stage("Following the link");
    worker_ = std::thread(&LinkProbe::run, this, url, gen_.load());
}

bool LinkProbe::take(QsWebFacts& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ready_) return false;
    ready_ = false;
    out = facts_;
    return true;
}

std::string LinkProbe::stage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stage_;
}

void LinkProbe::set_stage(const char* s) {
    std::lock_guard<std::mutex> lock(mutex_);
    stage_ = s;
}

#if QUISH_HAVE_CURL

namespace {

constexpr size_t kBodyCap = 256 * 1024;
/* Ask as the phone browser the code was printed for: some phishing pages
 * show a harmless page to anything that does not look like a phone. */
constexpr const char* kUserAgent =
    "Mozilla/5.0 (iPhone; CPU iPhone OS 17_5 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) "
    "Version/17.5 Mobile/15E148 Safari/604.1";

struct Body {
    std::string data;
    bool capped{false};
};

size_t on_body(char* p, size_t size, size_t n, void* user) {
    auto* b = static_cast<Body*>(user);
    const size_t len = size * n;
    const size_t room = kBodyCap - b->data.size();
    if (len > room) {
        b->data.append(p, room);
        b->capped = true;
        return 0; /* enough: abort the transfer */
    }
    b->data.append(p, len);
    return len;
}

int on_progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<std::atomic<bool>*>(user)->load() ? 1 : 0;
}

curl_slist* g_test_resolve = nullptr; /* quish-probe's --resolve, never set on the device */

CURL* new_handle(const char* url, Body* body, std::atomic<bool>* cancel) {
    CURL* h = curl_easy_init();
    if (!h) return nullptr;
    if (g_test_resolve) curl_easy_setopt(h, CURLOPT_RESOLVE, g_test_resolve);
    curl_easy_setopt(h, CURLOPT_URL, url);
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L); /* every hop is recorded */
    curl_easy_setopt(h, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, cancel);
    curl_easy_setopt(h, CURLOPT_CERTINFO, 1L);
    return h;
}

bool is_web(const char* url) {
    return std::strncmp(url, "http://", 7) == 0 || std::strncmp(url, "https://", 8) == 0 ||
           std::strncmp(url, "HTTP://", 7) == 0 || std::strncmp(url, "HTTPS://", 8) == 0;
}

bool resolve(const char* base, const char* rel, char* out, size_t cap) {
    CURLU* u = curl_url();
    if (!u) return false;
    bool ok = curl_url_set(u, CURLUPART_URL, base, 0) == CURLUE_OK &&
              curl_url_set(u, CURLUPART_URL, rel, CURLU_NON_SUPPORT_SCHEME) == CURLUE_OK;
    char* full = nullptr;
    if (ok) ok = curl_url_get(u, CURLUPART_URL, &full, 0) == CURLUE_OK;
    if (ok) std::snprintf(out, cap, "%s", full);
    curl_free(full);
    curl_url_cleanup(u);
    return ok;
}

long today_days() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    gmtime_r(&now, &t);
    return qs_web_days(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

/* "C = US, O = Let's Encrypt, CN = R11" or "/C=US/O=Let's Encrypt/CN=R11" -> "Let's Encrypt" */
void issuer_org(const char* s, char* out, size_t cap) {
    out[0] = 0;
    const char* o = std::strstr(s, "O = ");
    size_t skip = 4;
    if (!o) {
        o = std::strstr(s, "O=");
        skip = 2;
    }
    if (!o) {
        std::snprintf(out, cap, "%s", s);
        return;
    }
    o += skip;
    size_t n = 0;
    while (o[n] && o[n] != ',' && o[n] != '/') n++;
    std::snprintf(out, cap, "%.*s", static_cast<int>(n), o);
}

void read_cert(CURL* h, QsWebFacts& f) {
    curl_certinfo* ci = nullptr;
    if (curl_easy_getinfo(h, CURLINFO_CERTINFO, &ci) != CURLE_OK || !ci || ci->num_of_certs < 1) return;
    for (curl_slist* s = ci->certinfo[0]; s; s = s->next) {
        if (std::strncmp(s->data, "Issuer:", 7) == 0) {
            issuer_org(s->data + 7, f.cert_issuer, sizeof(f.cert_issuer));
        } else if (std::strncmp(s->data, "Start date:", 11) == 0) {
            int y, m, d;
            if (qs_web_parse_date(s->data + 11, &y, &m, &d)) {
                f.cert_age_days = static_cast<int>(today_days() - qs_web_days(y, m, d));
            }
        }
    }
}

bool host_resolves(const char* url, std::atomic<bool>* cancel) {
    Body b;
    CURL* h = new_handle(url, &b, cancel);
    if (!h) return false;
    curl_easy_setopt(h, CURLOPT_CONNECT_ONLY, 1L);
    const CURLcode rc = curl_easy_perform(h);
    curl_easy_cleanup(h);
    return rc != CURLE_COULDNT_RESOLVE_HOST;
}

void lookup_domain(const char* final_url, QsWebFacts& f, std::atomic<bool>* cancel) {
    GkUrl u;
    if (!gk_url_parse(final_url, 0, &u) || u.registrable.len == 0 || u.host_form != GkHostName) return;
    char reg[128];
    gk_span_copy(final_url, u.registrable, reg, sizeof(reg));
    char url[192];
    std::snprintf(url, sizeof(url), "https://rdap.org/domain/%s", reg);
    Body b;
    CURL* h = new_handle(url, &b, cancel);
    if (!h) return;
    /* rdap.org sends each domain on to its own registry */
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(h, CURLOPT_USERAGENT, "Quish");
    curl_slist* hdr = curl_slist_append(nullptr, "Accept: application/rdap+json, application/json");
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdr);
    const CURLcode rc = curl_easy_perform(h);
    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(h);
    curl_slist_free_all(hdr);
    if ((rc != CURLE_OK && rc != CURLE_WRITE_ERROR) || status != 200) return;
    int y, m, d;
    if (qs_web_rdap_registered(b.data.data(), b.data.size(), &y, &m, &d)) {
        f.domain_year = y;
        f.domain_age_days = static_cast<int>(today_days() - qs_web_days(y, m, d));
    }
}

} // namespace

void LinkProbe::test_resolve(const std::string& entry) {
    g_test_resolve = curl_slist_append(g_test_resolve, entry.c_str());
}

void LinkProbe::run(std::string start, unsigned gen) {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

    QsWebFacts f;
    qs_web_facts_init(&f);
    std::snprintf(f.hop[0].url, sizeof(f.hop[0].url), "%s", start.c_str());
    f.hop_count = 1;

    if (!is_web(start.c_str())) {
        f.outcome = QsWebNotWeb;
    } else {
        while (!cancel_.load()) {
            QsWebHop& hop = f.hop[f.hop_count - 1];
            Body body;
            CURL* h = new_handle(hop.url, &body, &cancel_);
            if (!h) {
                f.outcome = QsWebNoAnswer;
                break;
            }
            const CURLcode rc = curl_easy_perform(h);
            long status = 0;
            curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
            hop.status = static_cast<int>(status);
            if (rc != CURLE_OK && !(rc == CURLE_WRITE_ERROR && body.capped)) {
                std::snprintf(f.error, sizeof(f.error), "%s", curl_easy_strerror(rc));
                if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CONNECT_ERROR ||
                    rc == CURLE_SSL_CERTPROBLEM || rc == CURLE_SSL_CACERT_BADFILE) {
                    f.outcome = QsWebTlsFailed;
                } else if (rc == CURLE_COULDNT_RESOLVE_HOST) {
                    /* the device offline, or the name gone? ask about one that exists */
                    f.outcome = host_resolves("https://rdap.org/", &cancel_) ? QsWebNoAnswer : QsWebNoNetwork;
                    if (f.outcome == QsWebNoAnswer) std::snprintf(f.error, sizeof(f.error), "No such name on the internet");
                } else {
                    f.outcome = QsWebNoAnswer;
                }
                curl_easy_cleanup(h);
                break;
            }
            if (std::strncmp(hop.url, "https", 5) == 0 || std::strncmp(hop.url, "HTTPS", 5) == 0) {
                f.tls = true;
                f.cert_issuer[0] = 0;
                f.cert_age_days = -1;
                read_cert(h, f);
            } else {
                f.tls = false;
            }

            char next[GK_URL_MAX] = "";
            char* location = nullptr;
            if (status >= 300 && status < 400 && curl_easy_getinfo(h, CURLINFO_REDIRECT_URL, &location) == CURLE_OK &&
                location) {
                std::snprintf(next, sizeof(next), "%s", location);
            }
            /* the content type belongs to the handle: read it before cleanup */
            char* type = nullptr;
            curl_easy_getinfo(h, CURLINFO_CONTENT_TYPE, &type);
            const bool html = type && std::strstr(type, "html");
            curl_easy_cleanup(h);

            if (!next[0] && status < 300 && html) {
                set_stage("Reading the page");
                char refresh[GK_URL_MAX];
                f.html = false;
                f.title[0] = 0;
                f.asks_password = f.asks_card = f.form_offsite = f.script_redirect = false;
                if (qs_web_scan_html(body.data.data(), body.data.size(), hop.url, &f, refresh, sizeof(refresh))) {
                    if (resolve(hop.url, refresh, next, sizeof(next))) f.via_meta_refresh = true;
                }
            }
            if (!next[0] || std::strcmp(next, hop.url) == 0) {
                f.outcome = QsWebOk;
                break;
            }
            if (f.hop_count > QS_WEB_HOPS) {
                f.outcome = QsWebTooManyHops;
                break;
            }
            std::snprintf(f.hop[f.hop_count].url, sizeof(f.hop[0].url), "%s", next);
            f.hop_count++;
            if (!is_web(next)) {
                /* it hands off to an app or a call: the grade reads the address */
                f.outcome = QsWebOk;
                f.html = false;
                break;
            }
        }
        if (!cancel_.load() && (f.outcome == QsWebOk || f.outcome == QsWebTlsFailed)) {
            set_stage("Looking up the domain");
            lookup_domain(qs_web_final_url(&f), f, &cancel_);
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!cancel_.load() && gen == gen_.load()) {
            facts_ = f;
            ready_ = true;
        }
    }
    busy_.store(false);
}

#else

void LinkProbe::test_resolve(const std::string&) {}

void LinkProbe::run(std::string start, unsigned gen) {
    (void)gen;
    QsWebFacts f;
    qs_web_facts_init(&f);
    std::snprintf(f.hop[0].url, sizeof(f.hop[0].url), "%s", start.c_str());
    f.hop_count = 1;
    f.outcome = QsWebNoNetwork;
    std::snprintf(f.error, sizeof(f.error), "This build has no network support");
    std::lock_guard<std::mutex> lock(mutex_);
    facts_ = f;
    ready_ = true;
    busy_.store(false);
}

#endif

} // namespace platform
