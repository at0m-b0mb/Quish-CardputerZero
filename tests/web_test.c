/* The online check's parsers and grade, without a network. */
#include "qs_web.h"

#include <stdio.h>
#include <string.h>

static unsigned checks, fails;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if(!(c)) {                                                                                                     \
            fails++;                                                                                                   \
            printf("  FAIL line %d: %s\n", __LINE__, #c);                                                              \
        }                                                                                                              \
    } while(0)

static void offline_of(const char* url, QsResult* r) {
    QsPayload p;
    qs_payload_parse((const uint8_t*)url, strlen(url), &p);
    qs_grade(&p, 1, r);
}

static void facts_for(QsWebFacts* f, const char* start, const char* end, int status) {
    qs_web_facts_init(f);
    f->outcome = QsWebOk;
    snprintf(f->hop[0].url, sizeof(f->hop[0].url), "%s", start);
    f->hop_count = 1;
    if(end) {
        f->hop[0].status = 302;
        snprintf(f->hop[1].url, sizeof(f->hop[1].url), "%s", end);
        f->hop[1].status = status;
        f->hop_count = 2;
    } else {
        f->hop[0].status = status;
    }
}

static const QsWebFinding* find(const QsWebResult* r, const char* label) {
    for(uint8_t i = 0; i < r->find_count; i++) {
        if(strcmp(r->find[i].label, label) == 0) return &r->find[i];
    }
    return NULL;
}

static void test_html(void) {
    QsWebFacts f;
    char refresh[256];
    const char* page = "<html><head><TITLE>\n  PayPal &amp; you \n</title>"
                       "<meta http-equiv=\"Refresh\" content=\"0; URL='/next?a=1'\"></head>"
                       "<form method=post action=\"https://collect.evil-host.xyz/p.php\">"
                       "<input data-type=\"password\" name=user><INPUT type=password name=pw>"
                       "<input autocomplete=\"cc-number\"></form><script>window.location = 'x'</script>";
    qs_web_facts_init(&f);
    CHECK(qs_web_scan_html(page, strlen(page), "https://login.example.com/a", &f, refresh, sizeof(refresh)));
    CHECK(strcmp(refresh, "/next?a=1") == 0);
    CHECK(strcmp(f.title, "PayPal & you") == 0);
    CHECK(f.asks_password);
    CHECK(f.asks_card);
    CHECK(f.form_offsite);
    CHECK(strcmp(f.form_host, "evil-host.xyz") == 0);
    CHECK(f.script_redirect);

    /* data-type=password alone is not a password field; a same-site form is fine */
    const char* calm = "<title>Menu</title><form action=\"https://www.example.com/order\">"
                       "<input data-type=\"password\"><inputs type=password></form>"
                       "<meta http-equiv=\"refresh\" content=\"30\">";
    qs_web_facts_init(&f);
    CHECK(!qs_web_scan_html(calm, strlen(calm), "https://example.com/", &f, refresh, sizeof(refresh)));
    CHECK(!f.asks_password);
    CHECK(!f.form_offsite);
    CHECK(!f.script_redirect);
    CHECK(strcmp(f.title, "Menu") == 0);

    /* a page cut off inside a tag must not read past the end */
    const char* cut = "<title>Half";
    qs_web_facts_init(&f);
    qs_web_scan_html(cut, strlen(cut), "https://a.example/", &f, refresh, sizeof(refresh));
    CHECK(strcmp(f.title, "Half") == 0);
    const char* cut2 = "<input type=\"pass";
    qs_web_facts_init(&f);
    qs_web_scan_html(cut2, strlen(cut2), "https://a.example/", &f, refresh, sizeof(refresh));
    CHECK(!f.asks_password);
}

static void test_dates(void) {
    int y, m, d;
    CHECK(qs_web_parse_date("Jan  2 03:04:05 2025 GMT", &y, &m, &d) && y == 2025 && m == 1 && d == 2);
    CHECK(qs_web_parse_date("2024-11-30T10:00:00Z", &y, &m, &d) && y == 2024 && m == 11 && d == 30);
    CHECK(!qs_web_parse_date("Foo 2 03:04:05 2025", &y, &m, &d));
    CHECK(!qs_web_parse_date("2025-13-01", &y, &m, &d));
    CHECK(qs_web_days(1970, 1, 1) == 0);
    CHECK(qs_web_days(2000, 3, 1) == 11017);
    CHECK(qs_web_days(2026, 12, 10) - qs_web_days(2026, 11, 30) == 10);

    const char* rdap = "{\"events\":[{\"eventAction\":\"last changed\",\"eventDate\":\"2026-01-01T00:00:00Z\"},"
                       "{\"eventDate\":\"1997-09-15T04:00:00Z\",\"eventAction\":\"registration\"},"
                       "{\"eventAction\":\"expiration\",\"eventDate\":\"2028-09-14T04:00:00Z\"}]}";
    CHECK(qs_web_rdap_registered(rdap, strlen(rdap), &y, &m, &d) && y == 1997 && m == 9 && d == 15);
    const char* none = "{\"events\":[{\"eventAction\":\"expiration\",\"eventDate\":\"2028-09-14\"}]}";
    CHECK(!qs_web_rdap_registered(none, strlen(none), &y, &m, &d));
}

static void test_grade(void) {
    QsResult off;
    QsWebFacts f;
    QsWebResult r;

    /* an old, quiet page: nothing changes, and it never rises */
    offline_of("https://www.example.com/menu", &off);
    facts_for(&f, "https://www.example.com/menu", NULL, 200);
    f.domain_age_days = 9000;
    f.domain_year = 2001;
    qs_web_grade(&off, &f, &r);
    CHECK(r.reached);
    CHECK(r.score == off.v.score);
    CHECK(r.grade == off.v.grade);
    CHECK(find(&r, "Domain registered years ago") != NULL);

    /* a short link that lands on a week-old domain asking for a password
     * under someone else's name */
    offline_of("https://qrco.de/bfK2xA", &off);
    facts_for(&f, "https://qrco.de/bfK2xA", "https://secure-parking-pay.top/login", 200);
    f.domain_age_days = 6;
    snprintf(f.title, sizeof(f.title), "PayPal - Log in");
    f.asks_password = true;
    qs_web_grade(&off, &f, &r);
    CHECK(r.score < off.v.score);
    CHECK(r.grade == GkGradeF);
    CHECK(strcmp(r.headline, "secure-parking-pay.top") == 0);
    CHECK(find(&r, "Domain registered this month") != NULL);
    CHECK(find(&r, "The page names someone else") != NULL);
    CHECK(find(&r, "Ends at another domain") != NULL);
    CHECK(r.find[0].points >= r.find[r.find_count - 1].points); /* worst first */

    /* the brand's own site, with a password, is not someone else */
    offline_of("https://www.paypal.com/signin", &off);
    facts_for(&f, "https://www.paypal.com/signin", NULL, 200);
    snprintf(f.title, sizeof(f.title), "Log in to your PayPal account");
    f.asks_password = true;
    f.domain_age_days = 9000;
    qs_web_grade(&off, &f, &r);
    CHECK(find(&r, "The page names someone else") == NULL);
    CHECK(find(&r, "Asks for a password") != NULL);

    /* offline outcomes leave the grade alone and say why */
    offline_of("https://www.example.com/", &off);
    qs_web_facts_init(&f);
    f.outcome = QsWebNoNetwork;
    qs_web_grade(&off, &f, &r);
    CHECK(!r.reached);
    CHECK(r.score == off.v.score);
    CHECK(find(&r, "Not online") != NULL);

    /* a failed certificate costs */
    facts_for(&f, "https://www.example.com/", NULL, 0);
    f.outcome = QsWebTlsFailed;
    qs_web_grade(&off, &f, &r);
    CHECK(r.score + 40 <= off.v.score || r.score == 0);

    /* a password over plain http costs more than one over https */
    offline_of("http://example.org/login", &off);
    facts_for(&f, "http://example.org/login", NULL, 200);
    f.asks_password = true;
    f.domain_age_days = 9000;
    qs_web_grade(&off, &f, &r);
    CHECK(find(&r, "Asks for a password over plain http") != NULL);
}

int main(void) {
    test_html();
    test_dates();
    test_grade();
    printf("%u web checks, %u failures\n", checks, fails);
    return fails ? 1 : 0;
}
