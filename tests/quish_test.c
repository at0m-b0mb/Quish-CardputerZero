/* Takes Quish's reading of QR codes apart.
 *
 * Gatekeeper's own suite (gk_regression_test.c) still runs against the forked
 * engine; this file covers what Quish added on top: the payload kinds, their
 * grades and ceilings, the camera path from pixels to payload, and fuzz.
 *
 * The round trip uses a real encoder (qrcodegen) and the real decoder
 * (quirc): codes are drawn into a greyscale frame the way the camera would
 * deliver one, then found and read back.
 */
#include "qs_code.h"
#include "qs_decode.h"

#include "qrcodegen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned g_checks, g_fail;

#define CHECK(cond, ...)                         \
    do {                                         \
        g_checks++;                              \
        if(!(cond)) {                            \
            g_fail++;                            \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                 \
            printf("\n");                        \
        }                                        \
    } while(0)

static void section(const char* s) {
    printf("\n== %s ==\n", s);
}

static void parse(const char* s, QsPayload* p) {
    qs_payload_parse((const uint8_t*)s, strlen(s), p);
}

static void grade(const char* s, uint8_t view, QsPayload* p, QsResult* r) {
    parse(s, p);
    qs_grade(p, view, r);
}

static bool has_sig(const QsResult* r, GkSignalId id) {
    for(uint8_t i = 0; i < r->v.find_count; i++)
        if(r->v.find[i].id == id) return true;
    return false;
}

static bool has_cap(const QsResult* r, GkCapId c) {
    for(uint8_t i = 0; i < r->v.cap_count; i++)
        if(r->v.caps[i] == c) return true;
    return false;
}

/* ------------------------------------------------------------ parsing */

static void test_parse(void) {
    section("Parsing: every kind a phone recognises");
    QsPayload p;

    parse("https://menu.example.com/table/4", &p);
    CHECK(p.kind == QsKindLink && p.has_url && !p.url_embedded, "https is a link");

    parse("  https://example.com  \n", &p);
    CHECK(p.kind == QsKindLink && strcmp(p.url, "https://example.com") == 0, "whitespace trimmed: [%s]", p.url);

    parse("www.example.com", &p);
    CHECK(p.kind == QsKindLink, "www. is a link");

    parse("paypa1-login.top/verify", &p);
    CHECK(p.kind == QsKindLink, "bare domain with path is a link");

    parse("example.com", &p);
    CHECK(p.kind == QsKindLink, "bare domain is a link");

    parse("3.14", &p);
    CHECK(p.kind == QsKindText, "a number with a dot is not a domain");

    parse("Order no. 42. Thanks", &p);
    CHECK(p.kind == QsKindText && !p.has_url, "a sentence is text");

    parse("WIFI:T:WPA;S:Cafe Guest;P:latte\\;art;H:false;;", &p);
    CHECK(p.kind == QsKindWifi, "WIFI: is Wi-Fi");
    CHECK(strcmp(p.ssid, "Cafe Guest") == 0, "ssid [%s]", p.ssid);
    CHECK(strcmp(p.wifi_password, "latte;art") == 0, "escaped ; in password [%s]", p.wifi_password);
    CHECK(strcmp(p.wifi_security, "WPA") == 0 && !p.wifi_hidden, "security and hidden");

    parse("WIFI:S:My\\:Net;T:nopass;H:true;;", &p);
    CHECK(strcmp(p.ssid, "My:Net") == 0 && p.wifi_hidden, "escaped colon, hidden");

    parse("wifi:s:lower;t:WEP;p:abc;;", &p);
    CHECK(p.kind == QsKindWifi && strcmp(p.ssid, "lower") == 0, "lower-case keys");

    parse("upi://pay?pa=cornershop@okaxis&pn=Corner%20Shop&am=120.00&cu=INR&tn=Table+4", &p);
    CHECK(p.kind == QsKindUpi, "upi is a payment");
    CHECK(strcmp(p.account, "cornershop@okaxis") == 0, "pa [%s]", p.account);
    CHECK(strcmp(p.payee, "Corner Shop") == 0, "pn decoded [%s]", p.payee);
    CHECK(strcmp(p.amount, "120.00") == 0 && strcmp(p.currency, "INR") == 0, "amount and currency");
    CHECK(strcmp(p.note, "Table 4") == 0, "+ is a space [%s]", p.note);

    parse("upi://pay?pa=x@ybl&am=50", &p);
    CHECK(strcmp(p.currency, "INR") == 0, "UPI currency defaults to INR");

    parse("BCD\n002\n1\nSCT\nBFSWDE33BER\nWikimedia Foerdergesellschaft\nDE33100205000001194700\nEUR10.50\n\n\nDonation", &p);
    CHECK(p.kind == QsKindSepa, "BCD is a SEPA transfer");
    CHECK(strcmp(p.payee, "Wikimedia Foerdergesellschaft") == 0, "name [%s]", p.payee);
    CHECK(strcmp(p.account, "DE33100205000001194700") == 0, "iban [%s]", p.account);
    CHECK(strcmp(p.currency, "EUR") == 0 && strcmp(p.amount, "10.50") == 0, "amount [%s %s]", p.currency, p.amount);
    CHECK(strcmp(p.note, "Donation") == 0, "text [%s]", p.note);

    parse("BCD\r\n002\r\n1\r\nSCT\r\n\r\nName\r\nIBAN1\r\n", &p);
    CHECK(p.kind == QsKindSepa && strcmp(p.account, "IBAN1") == 0, "CRLF lines [%s]", p.account);

    parse("bitcoin:bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq?amount=0.01&label=Tips", &p);
    CHECK(p.kind == QsKindCrypto && strcmp(p.coin, "bitcoin") == 0, "bitcoin uri");
    CHECK(strcmp(p.amount, "0.01") == 0 && strcmp(p.payee, "Tips") == 0, "bitcoin amount/label");

    parse("ethereum:0x52908400098527886E0F7030069857D2E4169EE7?value=1e18", &p);
    CHECK(p.kind == QsKindCrypto && strcmp(p.amount, "1e18") == 0, "ethereum value");

    parse("0x52908400098527886E0F7030069857D2E4169EE7", &p);
    CHECK(p.kind == QsKindCrypto && strcmp(p.coin, "ethereum") == 0, "bare eth address");

    parse("0x52908400098527886E0F7030069857D2E4169EEZ", &p);
    CHECK(p.kind != QsKindCrypto, "non-hex is not an address");

    const char* otp = "otpauth://totp/Example:alice%40example.com?secret=JBSWY3DPEHPK3PXP&issuer=Example";
    parse(otp, &p);
    CHECK(p.kind == QsKindOtp, "otpauth");
    CHECK(strcmp(p.issuer, "Example") == 0, "issuer");
    CHECK(strcmp(p.label, "Example:alice@example.com") == 0, "label decoded [%s]", p.label);
    CHECK(p.secret_len == 16, "secret length only (%u)", p.secret_len);
    {
        const char* needle = "JBSWY3DPEHPK3PXP";
        bool found = false;
        const unsigned char* b = (const unsigned char*)&p;
        size_t nl = strlen(needle);
        for(size_t i = 0; i + nl <= sizeof(p); i++)
            if(memcmp(b + i, needle, nl) == 0) found = true;
        CHECK(!found, "the 2FA secret appears nowhere in the payload struct");
    }

    parse("BEGIN:VCARD\nVERSION:3.0\nFN:Jane Doe\nURL;type=WORK:https://jane.example.org\nEND:VCARD", &p);
    CHECK(p.kind == QsKindContact && strcmp(p.title, "Jane Doe") == 0, "vcard name [%s]", p.title);
    CHECK(p.has_url && p.url_embedded && strcmp(p.url, "https://jane.example.org") == 0, "vcard url [%s]", p.url);

    parse("MECARD:N:Doe,John;TEL:123;URL:http://x.example;;", &p);
    CHECK(p.kind == QsKindContact && strcmp(p.title, "Doe,John") == 0, "mecard name");
    CHECK(p.has_url && strcmp(p.url, "http://x.example") == 0, "mecard url [%s]", p.url);

    parse("BEGIN:VEVENT\nSUMMARY:Launch party\nDESCRIPTION:RSVP at https://rsvp.example.com/x.\nEND:VEVENT", &p);
    CHECK(p.kind == QsKindEvent && strcmp(p.title, "Launch party") == 0, "event summary");
    CHECK(p.has_url && strcmp(p.url, "https://rsvp.example.com/x") == 0, "trailing dot dropped [%s]", p.url);

    parse("geo:51.5007,-0.1246", &p);
    CHECK(p.kind == QsKindPlace && strcmp(p.title, "51.5007,-0.1246") == 0, "geo [%s]", p.title);

    parse("SMSTO:+447700900123:STOP", &p);
    CHECK(p.kind == QsKindLink && strcmp(p.url, "sms:+447700900123") == 0, "SMSTO rewritten [%s]", p.url);

    parse("MATMSG:TO:help@example.com;SUB:Hi;BODY:x;;", &p);
    CHECK(p.kind == QsKindLink && strcmp(p.url, "mailto:help@example.com") == 0, "MATMSG rewritten [%s]", p.url);

    parse("Scan failed? Visit https://parking-pay.top/meter now.", &p);
    CHECK(p.kind == QsKindText && p.has_url && p.url_embedded, "link inside text");
    CHECK(strcmp(p.url, "https://parking-pay.top/meter") == 0, "embedded link [%s]", p.url);

    parse("   \n\t ", &p);
    CHECK(p.kind == QsKindEmpty, "whitespace only is empty");

    {
        const uint8_t bin[] = {'a', 0x01, 'b', 0x00, 'c'};
        qs_payload_parse(bin, sizeof(bin), &p);
        CHECK(p.raw_binary && p.raw_len == 3, "control byte flagged, NUL ends string");
    }
    {
        static uint8_t big[3000];
        memset(big, 'a', sizeof(big));
        qs_payload_parse(big, sizeof(big), &p);
        CHECK(p.raw_truncated && p.raw_len == QS_RAW_MAX - 1, "long payload truncated");
    }
    CHECK(!qs_payload_parse((const uint8_t*)"", 0, &p), "zero length is nothing");
}

/* ------------------------------------------------------------ grading */

static void test_grades(void) {
    section("Grading: links");
    QsPayload p;
    QsResult r;

    grade("https://www.wikipedia.org/", 1, &p, &r);
    CHECK(r.graded && r.v.grade == GkGradeA, "plain honest link is A (got %s)", gk_grade_name(r.v.grade));
    CHECK(r.v.score <= 92 && has_cap(&r, GkCapNoSite), "and capped below A+ by 'cannot see the site'");
    CHECK(strcmp(r.headline, "wikipedia.org") == 0, "headline is the registrable domain [%s]", r.headline);
    CHECK(strcmp(r.lead, "Your phone goes to") == 0, "lead");

    grade("https://www.wikipedia.org/", 2, &p, &r);
    CHECK(has_sig(&r, GkSigManyCodes) && r.v.grade == GkGradeA, "two codes cost points, decide nothing (%s)", gk_grade_name(r.v.grade));

    /* Two codes on something that takes money: one may be a sticker, and no
     * clean URL makes up for not knowing which one was printed. */
    grade("https://parking.westford.example/pay?zone=4412", 2, &p, &r);
    CHECK(has_cap(&r, GkCapStacked) && r.v.grade == GkGradeC, "two codes on a parking link -> C, stacked (%s)", gk_grade_name(r.v.grade));
    grade("https://parking.westford.example/pay?zone=4412", 1, &p, &r);
    CHECK(!has_cap(&r, GkCapStacked) && r.v.grade <= GkGradeA, "the same link alone is not held down (%s)", gk_grade_name(r.v.grade));
    grade("upi://pay?pa=lindencafe@okaxis&pn=Linden%20Cafe&am=240", 2, &p, &r);
    CHECK(has_cap(&r, GkCapStacked) && r.v.score <= 64, "two UPI codes at a till are held at 64 (%d)", r.v.score);
    grade("https://order.lindencafe.example/table/7", 2, &p, &r);
    CHECK(!has_cap(&r, GkCapStacked), "two codes on a menu are not a money sign");

    /* A lookalike of the brand in the subdomain, not just the brand itself. */
    grade("https://paypa1.com.account-verify.top/login", 1, &p, &r);
    CHECK(has_sig(&r, GkSigBrandSubdomain) && r.v.grade >= GkGradeD, "paypa1 in the subdomain reads as paypal (%s)", gk_grade_name(r.v.grade));
    grade("https://arnazon.orders.example/track", 1, &p, &r);
    CHECK(has_sig(&r, GkSigBrandSubdomain), "arnazon as a label reads as amazon");
    grade("https://mail.example.org/", 1, &p, &r);
    CHECK(!has_sig(&r, GkSigBrandSubdomain) && r.v.grade == GkGradeA, "an ordinary subdomain is not a brand (%s)", gk_grade_name(r.v.grade));

    grade("https://qrco.de/bcXyZ1", 1, &p, &r);
    CHECK(has_sig(&r, GkSigShortener) && r.v.grade == GkGradeC, "dynamic QR service is a shortener -> C (%s)", gk_grade_name(r.v.grade));
    grade("https://l.ead.me/abc", 1, &p, &r);
    CHECK(has_sig(&r, GkSigShortener), "l.ead.me is a dynamic QR redirect");

    grade("https://paypal.com.secure-verify.top/login", 1, &p, &r);
    CHECK(r.v.grade >= GkGradeD, "brand subdomain on bargain TLD is D or worse (%s)", gk_grade_name(r.v.grade));
    CHECK(strcmp(r.headline, "secure-verify.top") == 0, "headline shows where it really goes [%s]", r.headline);
    CHECK(strcmp(r.verdict_word, gk_verdict_name(r.v.verdict)) == 0, "links use the engine's words");

    grade("javascript:alert(1)", 1, &p, &r);
    CHECK(r.v.grade == GkGradeF && strcmp(r.verdict_word, "DO NOT OPEN") == 0, "javascript: is F, DO NOT OPEN");
    CHECK(strcmp(r.lead, "Your phone would run") == 0, "lead for script [%s]", r.lead);

    grade("SMSTO:+447700900123:STOP", 1, &p, &r);
    CHECK(has_sig(&r, GkSigNonWebAction) && strcmp(r.lead, "Your phone would text") == 0, "sms code");
    CHECK(strcmp(r.headline, "+447700900123") == 0, "headline is the number [%s]", r.headline);

    grade("tel:+19005550100", 1, &p, &r);
    CHECK(strcmp(r.lead, "Your phone would call") == 0, "tel lead");

    grade("Scan failed? Visit https://parking-pay.top/meter now.", 1, &p, &r);
    CHECK(r.graded && strcmp(r.lead, "The text links to") == 0, "embedded link graded, lead says so");

    grade("http://198.51.100.7/pay", 1, &p, &r);
    CHECK(r.v.grade >= GkGradeD, "plain http to an IP is D or worse (%s)", gk_grade_name(r.v.grade));

    section("Grading: Wi-Fi");
    grade("WIFI:T:WPA;S:Cafe Guest;P:latte;;", 1, &p, &r);
    CHECK(r.graded && r.v.grade == GkGradeB, "WPA network is B, never higher (%s)", gk_grade_name(r.v.grade));
    CHECK(has_cap(&r, GkCapNetwork), "held by 'you would join their network'");
    CHECK(has_sig(&r, GkSigWifiRemembered), "notes that the phone will remember it");
    CHECK(strcmp(r.action, "Join only if the venue gave you this") == 0, "Wi-Fi action [%s]", r.action);
    CHECK(strcmp(r.headline, "Cafe Guest") == 0 && strcmp(r.lead, "You would join") == 0, "headline/lead");

    grade("WIFI:T:nopass;S:Free Airport WiFi;;", 1, &p, &r);
    CHECK(r.v.grade == GkGradeC && has_cap(&r, GkCapOpenAir), "open network is C (%s)", gk_grade_name(r.v.grade));
    CHECK(strcmp(r.subline, "No password") == 0, "subline [%s]", r.subline);

    grade("WIFI:S:NoType;;", 1, &p, &r);
    CHECK(has_sig(&r, GkSigWifiOpen), "no type and no password is open");

    grade("WIFI:T:WPA;S:Broken;;", 1, &p, &r);
    CHECK(!has_sig(&r, GkSigWifiOpen), "WPA without a password is broken, not open");

    grade("WIFI:T:WEP;S:Old;P:12345;H:true;;", 1, &p, &r);
    CHECK(has_sig(&r, GkSigWifiWep) && has_sig(&r, GkSigWifiHidden) && r.v.grade == GkGradeC, "WEP hidden is C");

    section("Grading: payments");
    grade("upi://pay?pa=cornershop@okaxis&pn=Corner%20Shop&am=120.00", 1, &p, &r);
    CHECK(r.v.grade == GkGradeB && has_cap(&r, GkCapPayee), "ordinary UPI is B, held by 'cannot see who gets paid' (%s)", gk_grade_name(r.v.grade));
    CHECK(has_sig(&r, GkSigPayAmount), "amount noted");
    CHECK(strcmp(r.headline, "Corner Shop") == 0, "headline is the payee [%s]", r.headline);
    CHECK(strstr(r.subline, "INR 120.00") != NULL, "subline has the amount [%s]", r.subline);
    CHECK(strcmp(r.action, "Check the name in your app before paying") == 0, "payment action [%s]", r.action);

    grade("upi://pay?pa=rahul.k98@ybl&pn=HDFC%20Bank%20Parking&am=500", 1, &p, &r);
    CHECK(has_sig(&r, GkSigPayNameMismatch), "brand in the name, not in the account");
    CHECK(r.v.grade >= GkGradeD, "mismatch is D or worse (%s)", gk_grade_name(r.v.grade));
    CHECK(strcmp(r.action, "Do not pay with this code") == 0 || strcmp(r.action, "Do not pay. Report the code.") == 0, "action [%s]", r.action);

    grade("upi://pay?pa=hdfcparking@hdfcbank&pn=HDFC%20Parking", 1, &p, &r);
    CHECK(!has_sig(&r, GkSigPayNameMismatch), "brand in both is consistent");

    grade("upi://pay?pa=backups4u@okaxis&pn=Backups%20Store", 1, &p, &r);
    CHECK(!has_sig(&r, GkSigPayNameMismatch), "'ups' inside 'Backups' is not UPS");

    grade("upi://pay?pa=x@ybl", 1, &p, &r);
    CHECK(has_sig(&r, GkSigPayNoName) && strcmp(r.headline, "x@ybl") == 0, "no payee name");

    grade("BCD\n002\n1\nSCT\n\nCity Parking\nDE89370400440532013000\nEUR3.50", 1, &p, &r);
    CHECK(r.v.grade == GkGradeB && strcmp(r.headline, "City Parking") == 0, "SEPA is B");

    grade("bitcoin:bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq?amount=0.01", 1, &p, &r);
    CHECK(r.v.grade == GkGradeC && has_cap(&r, GkCapIrreversible), "crypto is capped at C (%s)", gk_grade_name(r.v.grade));
    CHECK(strstr(r.headline, "...") != NULL, "long address abbreviated [%s]", r.headline);

    section("Grading: things that open nothing");
    grade("otpauth://totp/x?secret=ABC", 1, &p, &r);
    CHECK(!r.graded && strcmp(r.verdict_word, "NOT A LINK") == 0, "otp is not graded");
    grade("geo:1,2", 1, &p, &r);
    CHECK(!r.graded, "place not graded");
    grade("BEGIN:VCARD\nFN:A\nEND:VCARD", 1, &p, &r);
    CHECK(!r.graded && strcmp(r.headline, "A") == 0, "contact without a link not graded");
    grade("Hello there", 1, &p, &r);
    CHECK(!r.graded && r.action[0], "plain text not graded, still says something");
}

/* ------------------------------------------------- pixels to payload */

typedef struct {
    uint8_t* px;
    int w, h;
} Img;

static Img img_new(int w, int h) {
    Img im = {calloc((size_t)w * (size_t)h, 1), w, h};
    memset(im.px, 235, (size_t)w * (size_t)h); /* paper is never pure white */
    return im;
}

/* Draw a code with `scale` pixels per module at (ox, oy). */
static bool img_draw_code(Img* im, const char* text, int ox, int oy, int scale, bool mirror) {
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
    if(!qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                             qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return false;
    int size = qrcodegen_getSize(qr);
    for(int y = 0; y < size; y++)
        for(int x = 0; x < size; x++) {
            int sx = mirror ? (size - 1 - x) : x;
            if(!qrcodegen_getModule(qr, sx, y)) continue;
            for(int dy = 0; dy < scale; dy++)
                for(int dx = 0; dx < scale; dx++) {
                    int px = ox + x * scale + dx, py = oy + y * scale + dy;
                    if(px >= 0 && py >= 0 && px < im->w && py < im->h) im->px[py * im->w + px] = 25;
                }
        }
    return true;
}

/* Our own generator, not rand(): glibc and macOS seed rand() to different
 * sequences, and a case at the decoder's edge passed on one and failed on
 * the other. The same seed must make the same picture everywhere. */
static uint32_t img_rng(uint32_t* state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

static void img_noise(Img* im, unsigned seed, int amp) {
    uint32_t st = seed * 2654435761u + 1u;
    for(int i = 0; i < im->w * im->h; i++) {
        int v = im->px[i] + (int)(img_rng(&st) % (uint32_t)(2 * amp + 1)) - amp;
        im->px[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
}

/* Box blur: what a fixed-focus lens does to a code held too close. */
static void img_blur(Img* im, int r) {
    uint8_t* out = malloc((size_t)im->w * (size_t)im->h);
    for(int y = 0; y < im->h; y++)
        for(int x = 0; x < im->w; x++) {
            int sum = 0, cnt = 0;
            for(int dy = -r; dy <= r; dy++)
                for(int dx = -r; dx <= r; dx++) {
                    int px = x + dx, py = y + dy;
                    if(px < 0 || py < 0 || px >= im->w || py >= im->h) continue;
                    sum += im->px[py * im->w + px];
                    cnt++;
                }
            out[y * im->w + x] = (uint8_t)(sum / cnt);
        }
    free(im->px);
    im->px = out;
}

/* Squash the range: a code under a dim street light. */
static void img_contrast(Img* im, int lo, int hi) {
    for(int i = 0; i < im->w * im->h; i++) im->px[i] = (uint8_t)(lo + (im->px[i] * (hi - lo)) / 255);
}

static void test_roundtrip(void) {
    section("Camera path: pixels to payload");
    QsDecoder* d = qs_decoder_new();
    CHECK(d != NULL, "decoder created");
    QsScan s;

    const char* samples[] = {
        "https://menu.example.com/table/4",
        "WIFI:T:WPA;S:Cafe Guest;P:latte\\;art;;",
        "upi://pay?pa=cornershop@okaxis&pn=Corner%20Shop&am=120.00",
        "BCD\n002\n1\nSCT\n\nCity Parking\nDE89370400440532013000\nEUR3.50",
        "https://example.com/" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
    };
    for(size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        Img im = img_new(640, 480);
        CHECK(img_draw_code(&im, samples[i], 120, 60, 4, false), "encode %zu", i);
        img_noise(&im, (unsigned)i + 1, 18);
        int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
        CHECK(n == 1 && s.seen == 1, "sample %zu decodes, counted once (n=%d, seen %u)", i, n, s.seen);
        if(n == 1) {
            CHECK(s.code[0].len == strlen(samples[i]) &&
                      memcmp(s.code[0].data, samples[i], s.code[0].len) == 0,
                  "sample %zu payload matches", i);
            CHECK(s.code[0].x0 >= 110 && s.code[0].y0 >= 50, "sample %zu located (%d,%d)", i, s.code[0].x0, s.code[0].y0);
        }
        free(im.px);
    }

    {
        Img im = img_new(640, 480);
        img_draw_code(&im, "https://parking.example.gov/pay", 20, 120, 4, false);
        img_draw_code(&im, "https://parking-pay.top/meter", 340, 120, 4, false);
        int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
        CHECK(n == 2 && s.seen == 2, "two codes side by side: decoded %d, seen %u", n, s.seen);
        free(im.px);
    }

    {
        /* Close together and level, finders of one code pair up with finders
         * of the other; quirc reports a third candidate that is no code at
         * all. Two codes must still be two. Across placements and gaps. */
        int wrong = 0;
        for(int gap = 8; gap <= 80; gap += 8) {
            Img im = img_new(640, 480);
            img_draw_code(&im, "https://order.lindencafe.example/table/7", 30, 100, 4, false);
            img_draw_code(&im, "https://lindencafe-order.top/t7", 30 + 170 + gap, 100, 4, false);
            img_noise(&im, (unsigned)gap, 10);
            int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
            if(n == 2 && s.seen != 2) wrong++;
            free(im.px);
        }
        CHECK(wrong == 0, "two codes are never counted as three (%d placements wrong)", wrong);
    }

    {
        /* A code whose data is damaged is still a code in view: a sticker
         * that will not read is exactly what should not vanish from the count. */
        Img im = img_new(640, 480);
        img_draw_code(&im, "https://parking.example.gov/pay", 20, 120, 4, false);
        img_draw_code(&im, "https://parking-pay.top/meter", 340, 120, 4, false);
        for(int y = 175; y < 215; y++)
            for(int x = 400; x < 470; x++) im.px[(size_t)y * im.w + x] = (uint8_t)((x * 7 + y * 13) % 255);
        int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
        CHECK(n == 1 && s.seen == 2, "an unreadable second code still counts: decoded %d, seen %u", n, s.seen);
        free(im.px);
    }

    {
        Img im = img_new(640, 480);
        img_draw_code(&im, "https://mirror.example.com", 150, 100, 5, true);
        int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
        CHECK(n == 1 && memcmp(s.code[0].data, "https://mirror.example.com", 26) == 0, "mirrored code read");
        free(im.px);
    }

    {
        /* A frame wider than its pixels: the stride path. */
        Img im = img_new(704, 480);
        img_draw_code(&im, "https://stride.example.com", 100, 100, 4, false);
        int n = qs_decoder_scan(d, im.px, 640, 480, 704, &s);
        CHECK(n == 1, "stride larger than width (n=%d)", n);
        free(im.px);
    }

    {
        Img im = img_new(320, 240);
        int n = qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s);
        CHECK(n == 0 && s.seen == 0, "blank frame finds nothing, after a resize");
        free(im.px);
    }

    {
        /* Blur, measured as a rate over 20 placements and noise seeds rather
         * than one lucky picture (a single seed once made "half a module"
         * look solid; over 40 seeds it reads 14-31 times in 40). What the
         * README promises, and what this holds it to:
         *   blur of a fifth of a module or less  -> every time
         *   blur of about 0.4 of a module        -> usually: measured 32-37
         *                                           in 40, held to 12 in 20
         * Each picture gets two frames, as it would from the camera: empty
         * frames take turns between two sharpenings. */
        const char* t = "https://parking.example.gov/pay?zone=12";
        const struct { int scale, blur, need; } cases[] = {
            {5, 1, 20}, {6, 1, 20}, {7, 1, 20}, {8, 1, 20},
            {5, 2, 12}, {7, 3, 12}, {8, 3, 12},
        };
        for(size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
            int ok = 0;
            for(int k = 0; k < 20; k++) {
                Img im = img_new(640, 480);
                img_draw_code(&im, t, 40 + (k * 7) % 60, 20 + (k * 11) % 40, cases[c].scale, false);
                img_blur(&im, cases[c].blur);
                img_noise(&im, 500u + (unsigned)(k * 31 + cases[c].scale), 12);
                ok += qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s) == 1 ||
                      qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s) == 1;
                free(im.px);
            }
            CHECK(ok >= cases[c].need, "blurred code, %d px/module, blur %d: read %d/20, need %d",
                  cases[c].scale, cases[c].blur, ok, cases[c].need);
        }
        Img im = img_new(640, 480);
        img_draw_code(&im, t, 100, 60, 4, false);
        img_contrast(&im, 90, 150);
        img_noise(&im, 99, 8);
        CHECK(qs_decoder_scan(d, im.px, im.w, im.h, im.w, &s) == 1, "low-contrast code (90..150) reads");
        free(im.px);
    }

    CHECK(qs_decoder_scan(d, NULL, 10, 10, 10, &s) == -1, "null frame refused");
    CHECK(qs_decoder_scan(d, (const uint8_t*)"x", 10, 10, 5, &s) == -1, "stride < width refused");
    qs_decoder_free(d);
    qs_decoder_free(NULL);
}

/* ------------------------------------------------------- invariants */

static void test_invariants_and_fuzz(void) {
    section("Invariants over fuzz: no grade ever claims more than it can see");
    static const char* const heads[] = {
        "", "WIFI:", "WIFI:S:", "upi://pay?", "upi://pay?pa=", "BCD\n", "otpauth://totp/",
        "BEGIN:VCARD\n", "MECARD:", "BEGIN:VEVENT\n", "geo:", "SMSTO:", "MATMSG:TO:",
        "bitcoin:", "ethereum:", "https://", "http://", "javascript:", "www.", "0x", "bc1", "lnbc",
    };
    static const char alphabet[] = "abcXYZ019:;/?&=%+.@\\-_ \n\r\t#'\"<>";
    srand(1234);
    unsigned rounds = 30000, bad = 0, aplus = 0, overcap = 0;
    QsPayload p;
    QsResult r;
    uint8_t buf[600];
    for(unsigned i = 0; i < rounds; i++) {
        const char* h = heads[rand() % (int)(sizeof(heads) / sizeof(heads[0]))];
        size_t hl = strlen(h);
        memcpy(buf, h, hl);
        size_t n = hl + (size_t)(rand() % 200);
        for(size_t k = hl; k < n; k++)
            buf[k] = (rand() % 9 == 0) ? (uint8_t)(rand() % 256) : (uint8_t)alphabet[rand() % (int)(sizeof(alphabet) - 1)];
        qs_payload_parse(buf, n, &p);
        qs_grade(&p, (uint8_t)(rand() % 3), &r);
        if(r.lead == NULL || r.verdict_word == NULL || r.action == NULL) bad++;
        if(memchr(r.headline, '\0', sizeof(r.headline)) == NULL) bad++;
        if(r.graded && r.v.grade == GkGradeAPlus) aplus++;
        if(r.graded && r.v.score > 92) overcap++;
        if(r.graded && (p.kind == QsKindWifi || p.kind == QsKindUpi || p.kind == QsKindSepa ||
                        p.kind == QsKindCrypto) && r.v.score > 84)
            overcap++;
    }
    CHECK(bad == 0, "every result is presentable (%u bad)", bad);
    CHECK(aplus == 0, "A+ never awarded (%u)", aplus);
    CHECK(overcap == 0, "no score above its kind's ceiling (%u)", overcap);
    g_checks += rounds;
}

static void test_metadata(void) {
    section("Metadata: Quish's new signals and ceilings are presentable");
    const GkSignalId added[] = {
        GkSigManyCodes, GkSigWifiOpen, GkSigWifiWep, GkSigWifiHidden, GkSigPayNameMismatch,
        GkSigPayNoName, GkSigCrypto, GkSigWifiRemembered, GkSigPayAmount,
    };
    for(size_t i = 0; i < sizeof(added) / sizeof(added[0]); i++) {
        const GkSignalInfo* s = gk_signal_info(added[i]);
        CHECK(s->label[0] && s->what[0] && s->why[0], "signal %d has label/what/why", (int)added[i]);
        CHECK(strlen(s->label) <= 28, "signal %d label fits one row (%zu)", (int)added[i], strlen(s->label));
    }
    const GkCapId caps[] = {GkCapNetwork, GkCapOpenAir, GkCapPayee, GkCapIrreversible};
    for(size_t i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
        CHECK(gk_cap_label(caps[i])[0] && gk_cap_reason(caps[i])[0], "cap %d has words", (int)caps[i]);
        CHECK(gk_cap_value(caps[i]) < gk_grade_floor(GkGradeAPlus), "cap %d keeps A+ out of reach", (int)caps[i]);
    }
    /* No user-facing text may still speak of tags or the Flipper. Signals
     * that only an NFC tag can raise are exempt: Quish never passes a tag. */
    for(int id = GkSigNone + 1; id < GkSigCount; id++) {
        if(id >= GkSigRewritable && id <= GkSigUrlTruncated) continue;
        if(id == GkSigLocked) continue;
        const GkSignalInfo* s = gk_signal_info((GkSignalId)id);
        const char* texts[] = {s->label, s->what, s->why, s->advice};
        for(int t = 0; t < 4; t++) {
            CHECK(!strstr(texts[t], "Flipper") && !strstr(texts[t], "Gatekeeper"), "signal %d text names the old app", id);
            CHECK(!strstr(texts[t], " tag ") && !strstr(texts[t], " tag.") && !strstr(texts[t], " tag,"),
                  "signal %d text still says tag: %s", id, texts[t]);
        }
    }
    for(int c = 0; c < GkCapCount; c++) {
        if(c == GkCapRewritable) continue;
        CHECK(!strstr(gk_cap_reason((GkCapId)c), "Flipper") && !strstr(gk_cap_reason((GkCapId)c), " tag"),
              "cap %d reason still NFC-worded", c);
    }
}

int main(void) {
    test_parse();
    test_grades();
    test_roundtrip();
    test_invariants_and_fuzz();
    test_metadata();
    printf("\n%u checks, %u failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
