/* Test scenes: QR codes set where real quishing codes turn up -- a sticker on
 * a parking meter, a missed-delivery card, a fine on a windscreen -- each with
 * the grade the engine gives it on the host and the findings to look for, so
 * a device run can be checked scene by scene. Host only; nothing here is
 * built into the app.
 *
 *   cc -std=gnu2x -O1 -w -I engine -I third_party/qrcodegen tools/test_scenes.c \
 *      engine/gk_url.c engine/gk_ndef.c engine/gk_verdict.c engine/qs_code.c \
 *      third_party/qrcodegen/qrcodegen.c -o build/test_scenes
 *   build/test_scenes build/test-scenes.html
 *
 * Every company, place and person is invented, and no scene copies any real
 * brand's look. Domains are fictional, reserved (.example) or documentation
 * addresses (203.0.113.0/24) -- but a made-up name on a real ending (.top,
 * .xyz) may still be registered by someone, which is why the sheet says to
 * run the online check only on the scene marked for it.
 *
 * SPDX-License-Identifier: MIT */
#include "qs_code.h"
#include "qrcodegen.h"
#include <stdio.h>
#include <string.h>

static void svg(FILE* f, const char* text, int px) {
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                              qrcodegen_Mask_AUTO, true)) {
        fprintf(f, "<p>encode failed</p>");
        return;
    }
    int n = qrcodegen_getSize(qr), b = 3, t = n + 2 * b;
    fprintf(f,
            "<svg class='qr' width='%d' height='%d' viewBox='0 0 %d %d' shape-rendering='crispEdges'>"
            "<rect width='%d' height='%d' fill='#fff'/><path fill='#111' d='",
            px, px, t, t, t, t);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (qrcodegen_getModule(qr, x, y)) fprintf(f, "M%d %dh1v1h-1z", x + b, y + b);
    fprintf(f, "'/></svg>");
}

static void esc(FILE* f, const char* s) {
    for (; *s; s++) {
        if (*s == '<') fputs("&lt;", f);
        else if (*s == '>') fputs("&gt;", f);
        else if (*s == '&') fputs("&amp;", f);
        else if (*s == '\n') fputs("&#9166;", f);
        else fputc(*s, f);
    }
}

/* A scene: its look (a CSS class), the object drawn around the code (HTML
 * with a %s where the code goes), the payload, how many codes are in view,
 * and what a person should notice. */
typedef struct {
    const char* title;
    const char* cls;
    const char* html; /* contains exactly one %s: the QR */
    const char* text;
    int view;
    int px;
    const char* tell; /* what gives it away */
} Scene;

static const Scene S[] = {
    {"Sticker over a parking meter", "meter",
     "<div class='plate'><div class='emb'>PAY BY PHONE</div><div class='zone'>ZONE <b>4412</b></div>"
     "<div class='printed'>%s</div><div class='emb small'>WESTFORD BOROUGH PARKING</div></div>",
     "https://parking.westford.example/pay?zone=4412", 2, 150,
     "The printed code on the plate is the borough's own. Scan the plate and the sticker together; see the next "
     "scene."},
    {"...and the sticker on it", "meter",
     "<div class='plate'><div class='emb'>PAY BY PHONE</div><div class='zone'>ZONE <b>4412</b></div>"
     "<div class='sticker'><div class='new'>NEW! FASTER PAYMENT</div>%s<div class='new2'>scan here</div></div>"
     "<div class='emb small'>WESTFORD BOROUGH PARKING</div></div>",
     "https://westford-parking.top/pay?zone=4412", 2, 150,
     "Glossy, slightly crooked, a little too eager. A second code on something that takes money is the "
     "classic sticker attack: Quish holds both at 64 and shows the worse one first."},
    {"Missed-delivery card", "parcel",
     "<div class='card'><div class='hd'>Sorry we missed you</div><div class='sub'>SwiftParcel &middot; "
     "redelivery</div><div class='row'><div class='hand'>Item: small packet<br>Fee due: 1.99</div>%s</div>"
     "<div class='fine'>Unpaid parcels are returned after 48 hours.</div></div>",
     "https://swiftparcel-redelivery.top/fee?id=SP-77310", 1, 150,
     "A small fee, a deadline, a cheap .top domain that is not the courier's. Couriers do not charge "
     "redelivery fees by QR. Offline Quish sees only the bargain ending, so the grade stays high: this is the "
     "case the online check is for, and why A never means safe."},
    {"Fine on a windscreen", "fine",
     "<div class='notice'><div class='hd'>PENALTY CHARGE NOTICE</div><div class='amt'>70.00 &rarr; 35.00 if paid "
     "within 48 h</div><div class='row'>%s<div class='ref'>Ref WX-4412-9931<br>Vehicle seen in zone 4412"
     "<br><b>Pay now to avoid doubling</b></div></div></div>",
     "https://westford-pcn-pay.icu/fine?ref=WX-4412-9931", 1, 150,
     "Urgency and a discount for paying fast, on a throwaway .icu domain. A real council fine names its "
     "own site and gives you time. Like the parcel card, the address alone looks ordinary; the words around "
     "the code are the warning."},
    {"Account letter", "letter",
     "<div class='paper'><div class='hd'>Account notice</div><p>We noticed unusual sign-in activity. Your "
     "account has been <b>limited</b> until you confirm your details.</p><div class='row'>%s<p class='sm'>Scan "
     "to restore full access. Ignoring this notice may lead to permanent suspension.</p></div></div>",
     "https://paypa1.com.account-verify.top/login", 1, 150,
     "The address starts with a brand's name spelled with a 1, but the domain it really goes to is "
     "account-verify.top. The inverted box on the device shows exactly that."},
    {"Bank-statement insert", "letter blue",
     "<div class='paper'><div class='hd'>Statement ready</div><p>View your December statement securely "
     "online.</p><div class='row'>%s<p class='sm'>Northgate Savings never asks for your PIN.</p></div></div>",
     "https://xn--northgte-1xa.example/statement", 1, 150,
     "Punycode: the name is written in another alphabet and only looks like the bank's when a browser "
     "renders it."},
    {"Crypto giveaway flyer", "crypto",
     "<div class='flyer'><div class='big'>DOUBLE<br>YOUR COINS</div><div class='sub'>Limited airdrop &middot; "
     "first 500 wallets</div>%s<div class='sm'>connect wallet &middot; claim instantly</div></div>",
     "https://claim-airdrop.xyz/connect-wallet?promo=x2", 1, 150,
     "Wallet, claim, connect, on a .xyz. Nobody doubles your coins."},
    {"Free airport Wi-Fi", "wifi",
     "<div class='sign'><div class='hd'>FREE Wi-Fi</div><div class='sub'>Terminal 2 &middot; no password</div>"
     "%s<div class='sm'>Scan to join</div></div>",
     "WIFI:T:nopass;S:Free_Airport_WiFi;;", 1, 150,
     "An open network: anyone nearby can read what you send, and anyone can name a network this."},
    {"Scooter unlock sticker", "scoot",
     "<div class='tag'><div class='hd'>UNLOCK &amp; RIDE</div>%s<div class='sm'>Get the ScootPay app to start"
     "</div></div>",
     "https://scoot-unlock.top/app/ScootPay.apk", 1, 150,
     "The code hands you a file to install, not a page. Apps come from your phone's store."},
    {"Office notice: password reset", "office",
     "<div class='memo'><div class='hd'>IT SERVICE DESK</div><p>All staff must re-validate their mailbox "
     "password by Friday.</p>%s<p class='sm'>Plain address &middot; no login page name</p></div>",
     "http://203.0.113.7/mail/login?reset=1", 1, 150,
     "A raw number instead of a name, plain http, and a login. A real IT desk uses its company domain."},
    {"Market stall payment standee", "upi",
     "<div class='standee'><div class='hd'>PAY HERE</div><div class='sub'>Scan with any UPI app</div>%s"
     "<div class='sm'>Fresh fruit &amp; veg</div></div>",
     "upi://pay?pa=rk.parking77@ybl&pn=HDFC%20Bank%20Parking&am=500", 1, 150,
     "The payee name claims a bank and a car park, the account is a personal handle, and the amount is "
     "already filled in."},
    {"Event poster with a script", "poster",
     "<div class='gig'><div class='hd'>LATE SHOW</div><div class='sub'>tickets &amp; line-up</div>%s</div>",
     "javascript:alert(document.cookie)", 1, 150,
     "Not a web address at all: a script. Quish grades it F and never runs it."},
    {"Cafe table tent (the calm control)", "cafe",
     "<div class='tent'><div class='hd'>Linden Cafe</div><div class='sub'>Order from your table</div>%s"
     "<div class='sm'>Table 7</div></div>",
     "https://order.lindencafe.example/table/7", 1, 150,
     "An ordinary address on the cafe's own domain. The best Quish can say is A, nothing odd: it still "
     "cannot see the page."},
    {"Online-check practice", "practice",
     "<div class='plain'><div class='hd'>Try the online check here</div>%s<div class='sm'>example.com is "
     "reserved for testing and safe to open</div></div>",
     "https://example.com/", 1, 150,
     "The one code on this sheet to press O on. It should follow no redirects, find the domain registered in "
     "the 1990s, and leave the grade where it was."},
};

static const char* CSS =
    ":root{--ink:#1c1a17;--ink2:#55504a;--rule:#d9d3c7;--brass:#7a5a12;--ok:#245840;--warn:#7a5a12;--bad:#9b2c2c}"
    "*{box-sizing:border-box}body{margin:0;background:#f3f1ec;color:var(--ink);font:15px/1.45 Georgia,serif}"
    "header{max-width:1180px;margin:0 auto;padding:28px 24px 8px}h1{font-size:34px;margin:0 0 2px}"
    "h1+.rule{height:2px;background:var(--brass);box-shadow:0 4px 0 -3px var(--brass);margin:6px 0 14px}"
    ".warn{border-left:3px solid var(--bad);padding:6px 12px;background:#f5e2de;font:14px/1.4 system-ui,sans-serif}"
    "main{max-width:1180px;margin:0 auto;padding:12px 24px 40px;display:grid;"
    "grid-template-columns:repeat(auto-fill,minmax(360px,1fr));gap:26px}"
    "figure{margin:0;background:#fff;border:1px solid var(--rule);border-radius:6px;overflow:hidden}"
    ".stage{height:300px;display:flex;align-items:center;justify-content:center;padding:14px}"
    "figcaption{padding:12px 14px 14px;border-top:1px dashed var(--rule);font:14px/1.4 system-ui,sans-serif}"
    "figcaption h2{font:600 17px Georgia,serif;margin:0 0 6px;display:flex;justify-content:space-between;gap:8px}"
    ".mark{white-space:nowrap;flex-shrink:0;font:600 15px Georgia,serif;padding:2px 9px;border:1px solid;"
    "clip-path:polygon(6px 0,calc(100% - 6px) 0,100% 6px,100% calc(100% - 6px),calc(100% - 6px) 100%,6px 100%,0 "
    "calc(100% - 6px),0 6px)}"
    ".g-ok{color:var(--ok);background:#e3ede5}.g-warn{color:var(--warn);background:#f2e9d3}"
    ".g-bad{color:var(--bad);background:#f5e2de}.g-none{color:var(--ink2);background:#eee}"
    ".finds{margin:4px 0 6px;padding-left:18px;color:var(--ink2)}.tell{margin:6px 0}"
    "details{color:var(--ink2)}code{font:12px ui-monospace,Menlo,monospace;word-break:break-all}"
    ".qr{display:block;flex-shrink:0;margin:6px auto;background:#fff}"
    /* parking meter */
    ".meter .plate{width:250px;padding:14px;border-radius:10px;background:linear-gradient(#b9bdc1,#8d9296);"
    "box-shadow:inset 0 2px 0 #d7dadc,inset 0 -3px 0 #6e7378;text-align:center;color:#2b2f33;position:relative}"
    ".meter .emb{font:700 13px system-ui;letter-spacing:2px;text-shadow:0 1px 0 #d9dcde}.meter .small{font-size:9px;"
    "margin-top:6px}.meter .zone{font:12px system-ui;margin:2px 0 6px}.meter .zone b{font-size:20px}"
    ".meter .printed{display:inline-block;padding:6px;background:#fff;border-radius:3px}"
    ".meter .sticker{display:inline-block;padding:7px 7px 4px;background:#fff8d6;border-radius:4px;"
    "transform:rotate(-4deg) translateX(6px);box-shadow:2px 3px 0 rgba(0,0,0,.25),inset 0 0 0 2px #f2c230;"
    "background-image:linear-gradient(120deg,rgba(255,255,255,.7),rgba(255,255,255,0) 40%)}"
    ".meter .new{font:800 11px system-ui;color:#c0261b}.meter .new2{font:italic 11px system-ui;color:#444}"
    /* parcel card */
    ".parcel .card{width:300px;background:#ffd84d;border-radius:4px;padding:12px 14px;color:#2a2206;"
    "box-shadow:0 2px 6px rgba(0,0,0,.18)}.parcel .hd{font:800 20px system-ui}.parcel .sub{font:12px system-ui;"
    "margin-bottom:6px}.parcel .row{display:flex;align-items:center;gap:10px}.parcel .hand{font:16px/1.3 "
    "'Bradley Hand','Segoe Print',cursive;flex:1}.parcel .fine{font:10px system-ui;margin-top:4px}"
    /* fine */
    ".fine .notice{width:310px;background:#fff;border:3px solid #e2711d;padding:10px 12px;font:12px system-ui;"
    "transform:rotate(1.5deg);box-shadow:0 3px 8px rgba(0,0,0,.2)}.fine .hd{background:#e2711d;color:#fff;"
    "font:800 15px system-ui;text-align:center;padding:4px;margin:-10px -12px 8px}.fine .amt{font-weight:700;"
    "margin-bottom:6px}.fine .row{display:flex;gap:10px;align-items:center}.fine .ref{flex:1}"
    /* letters */
    ".letter .paper{width:320px;background:#fff;padding:14px 16px;font:12px/1.45 Georgia,serif;"
    "box-shadow:0 1px 3px rgba(0,0,0,.2);border-top:6px solid #3b4652}.letter.blue .paper{border-top-color:#2f5d4a}"
    ".letter .hd{font:700 16px Georgia,serif;margin-bottom:4px}.letter p{margin:4px 0}.letter .row{display:flex;"
    "gap:10px;align-items:center}.letter .sm{font-size:11px;color:#555}"
    /* crypto flyer */
    ".crypto .flyer{width:270px;background:#120c1f;color:#fff;text-align:center;padding:12px;border-radius:6px;"
    "border:2px solid #f7c948}.crypto .big{font:900 26px/1 system-ui;color:#f7c948;letter-spacing:1px}"
    ".crypto .sub{font:11px system-ui;margin:4px 0}.crypto .sm{font:10px system-ui;color:#cbbcf0}"
    /* wifi sign */
    ".wifi .sign{width:240px;background:#0f5c8a;color:#fff;text-align:center;padding:12px;border-radius:8px}"
    ".wifi .hd{font:800 24px system-ui}.wifi .sub,.wifi .sm{font:12px system-ui}"
    /* scooter tag */
    ".scoot .tag{width:220px;background:#1fbf75;color:#06331d;text-align:center;padding:10px;border-radius:16px;"
    "transform:rotate(-2deg)}.scoot .hd{font:900 18px system-ui}.scoot .sm{font:11px system-ui}"
    /* office memo */
    ".office .memo{width:300px;background:#fffef7;border:1px solid #ccc;padding:12px;font:12px system-ui;"
    "box-shadow:2px 2px 0 #ddd}.office .hd{font:800 14px system-ui;letter-spacing:1px;border-bottom:2px solid "
    "#333;margin-bottom:6px}.office .sm{font-size:10px;color:#777}"
    /* upi standee */
    ".upi .standee{width:220px;background:#fff;border:2px solid #333;border-radius:6px;text-align:center;"
    "padding:10px}.upi .hd{font:900 20px system-ui}.upi .sub,.upi .sm{font:11px system-ui;color:#444}"
    /* poster */
    ".poster .gig{width:230px;background:#e94f37;color:#fff;text-align:center;padding:12px}.poster .hd{font:900 "
    "26px/1 Impact,system-ui;letter-spacing:2px}.poster .sub{font:12px system-ui;margin:4px 0}"
    /* cafe */
    ".cafe .tent{width:220px;background:#f6efe3;border:1px solid #d8c9ad;text-align:center;padding:12px;"
    "border-radius:4px}.cafe .hd{font:italic 600 22px Georgia,serif;color:#5b3a1e}.cafe .sub,.cafe .sm{font:12px "
    "Georgia,serif;color:#7a5a3a}"
    ".practice .plain{width:240px;text-align:center;padding:12px;border:2px dashed var(--ok);border-radius:6px}"
    ".practice .hd{font:600 16px Georgia,serif;color:var(--ok)}.practice .sm{font:11px system-ui;color:#555}"
    "@media print{body{background:#fff}main{gap:12px}figure{break-inside:avoid}}";

static const char* tone(GkGrade g) {
    switch (g) {
    case GkGradeAPlus:
    case GkGradeA:
    case GkGradeB: return "g-ok";
    case GkGradeC: return "g-warn";
    case GkGradeD:
    case GkGradeF: return "g-bad";
    default: return "g-none";
    }
}

int main(int argc, char** argv) {
    FILE* f = fopen(argc > 1 ? argv[1] : "test-scenes.html", "w");
    if (!f) return 1;
    fprintf(f, "<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'><title>Quish test scenes</title>"
               "<meta name='viewport' content='width=device-width,initial-scale=1'><style>%s</style></head><body>"
               "<header><h1>Quish test scenes</h1><div class='rule'></div>"
               "<p class='warn'><b>Test material.</b> Every company, place and person here is invented. Hold the "
               "device about 25 cm from the screen, one scene at a time. <b>Run the online check (O) only on the "
               "last scene.</b> The others use made-up names, and a made-up name on a real ending such as "
               ".top or .xyz may still belong to someone.</p></header><main>",
            CSS);
    const size_t n = sizeof(S) / sizeof(S[0]);
    for (size_t i = 0; i < n; i++) {
        const Scene* s = &S[i];
        QsPayload p;
        qs_payload_parse((const uint8_t*)s->text, strlen(s->text), &p);
        QsResult r;
        qs_grade(&p, (uint8_t)s->view, &r);

        fprintf(f, "<figure class='%s'><div class='stage'>", s->cls);
        /* the scene's HTML has one %s for the code */
        const char* at = strstr(s->html, "%s");
        fwrite(s->html, 1, (size_t)(at - s->html), f);
        svg(f, s->text, s->px);
        fputs(at + 2, f);
        fprintf(f, "</div><figcaption><h2><span>%zu &middot; %s</span>", i + 1, s->title);
        if (r.graded) {
            fprintf(f, "<span class='mark %s'>%s %u</span>", tone(r.v.grade), gk_grade_name(r.v.grade), r.v.score);
        } else {
            fprintf(f, "<span class='mark g-none'>not graded</span>");
        }
        fprintf(f, "</h2><div><b>%s</b> &middot; %s", r.verdict_word, r.lead);
        if (r.headline[0]) {
            fputs(" <code>", f);
            esc(f, r.headline);
            fputs("</code>", f);
        }
        fputs("</div>", f);
        if (r.graded && (r.v.cap_count || r.v.find_count)) {
            fputs("<ul class='finds'>", f);
            int shown = 0;
            for (uint8_t c = 0; c < r.v.cap_count && shown < 3; c++, shown++) {
                fprintf(f, "<li>held at %u: %s</li>", gk_cap_value(r.v.caps[c]), gk_cap_label(r.v.caps[c]));
            }
            for (uint8_t k = 0; k < r.v.find_count && shown < 4; k++) {
                if (!r.v.find[k].points) continue;
                fprintf(f, "<li>&minus;%u %s</li>", r.v.find[k].points, gk_signal_info(r.v.find[k].id)->label);
                shown++;
            }
            fputs("</ul>", f);
        }
        fprintf(f, "<p class='tell'>%s</p><details><summary>What the code says</summary><code>", s->tell);
        esc(f, s->text);
        fputs("</code></details></figcaption></figure>\n", f);
        printf("%2zu %-38s %s %3u  %s\n", i + 1, s->title, r.graded ? gk_grade_name(r.v.grade) : "-", r.v.score,
               r.verdict_word);
    }
    fputs("</main></body></html>\n", f);
    fclose(f);
    return 0;
}
