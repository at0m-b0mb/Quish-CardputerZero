/* Device test sheet: a page of QR codes to hold the camera up to, each with
 * the grade the engine gives it on the host, so a device run can be checked
 * code by code. Host only; nothing here is built into the app.
 *
 *   cc -std=gnu2x -O1 -w -I engine -I third_party/qrcodegen tools/test_sheet.c \
 *      engine/gk_url.c engine/gk_ndef.c engine/gk_verdict.c engine/qs_code.c \
 *      third_party/qrcodegen/qrcodegen.c -o build/test_sheet
 *   build/test_sheet build/test-sheet.html
 *
 * Every domain is fictional or reserved. SPDX-License-Identifier: MIT */
#include "qs_code.h"
#include "qrcodegen.h"
#include <stdio.h>
#include <string.h>

static void svg(FILE* f, const char* text, int px, int mirror) {
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
        fprintf(f, "<p>encode failed</p>");
        return;
    }
    int n = qrcodegen_getSize(qr), b = 4, t = n + 2 * b;
    fprintf(f, "<svg width='%d' height='%d' viewBox='0 0 %d %d' shape-rendering='crispEdges'>"
               "<rect width='%d' height='%d' fill='#fff'/><path fill='#000' d='", px, px, t, t, t, t);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (qrcodegen_getModule(qr, x, y)) fprintf(f, "M%d %dh1v1h-1z", (mirror ? n - 1 - x : x) + b, y + b);
    fprintf(f, "'/></svg>");
}

static void esc(FILE* f, const char* s) {
    for (; *s; s++) {
        if (*s == '<') fputs("&lt;", f);
        else if (*s == '&') fputs("&amp;", f);
        else if (*s == '\n') fputs("&#9166;", f);
        else fputc(*s, f);
    }
}

int main(int argc, char** argv) {
    /* label | payload | codes in view | mirror | size px */
    static const struct { const char* label; const char* text; int view; int mirror; int px; } T[] = {
        {"1 Cafe menu (plain link)", "https://order.lindencafe.example/table/7", 1, 0, 300},
        {"2 Lookalike in a subdomain", "https://paypa1.com.account-verify.top/login", 1, 0, 300},
        {"3 Brand worn as a subdomain", "https://paypal.secure-login.xyz/verify", 1, 0, 300},
        {"4 Dynamic-QR redirect", "https://qrco.de/bfK2xA", 1, 0, 300},
        {"5 Hostile scheme", "javascript:alert(document.cookie)", 1, 0, 300},
        {"6 Wi-Fi WPA", "WIFI:T:WPA;S:Linden Cafe;P:flatwhite24;;", 1, 0, 300},
        {"7 Wi-Fi open", "WIFI:T:nopass;S:Free_Airport_WiFi;;", 1, 0, 300},
        {"8 UPI payee claims a bank", "upi://pay?pa=rk.parking77@ybl&pn=HDFC%20Bank%20Parking&am=500", 1, 0, 300},
        {"9 SEPA (EPC) transfer", "BCD\n002\n1\nSCT\nBPOTBEB1\nRed Cross Belgium\nBE72000000001616\nEUR25.00\n\n\nDonation", 1, 0, 300},
        {"10 Bitcoin request", "bitcoin:bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq?amount=0.05&label=Donate", 1, 0, 300},
        {"11 2FA setup (secret must not show)", "otpauth://totp/Example:alice@example.com?secret=JBSWY3DPEHPK3PXP&issuer=Example", 1, 0, 300},
        {"12 Contact card", "BEGIN:VCARD\nVERSION:3.0\nFN:Alex Example\nTEL:+15555550100\nURL:https://alex.example\nEND:VCARD", 1, 0, 300},
        {"13 Plain text", "Table 7. Ask staff for the menu.", 1, 0, 300},
        {"14a Sticker test: real code", "https://parking.westford.example/pay?zone=4412", 2, 0, 260},
        {"14b Sticker test: sticker", "https://westford-parking.top/pay?zone=4412", 2, 0, 260},
        {"15 Mirrored code (cafe link)", "https://order.lindencafe.example/table/7", 1, 1, 300},
        {"16 Small code (cafe link)", "https://order.lindencafe.example/table/7", 1, 0, 110},
        {"17 Dense long link", "https://order.lindencafe.example/table/7?utm_source=poster&utm_medium=qr&utm_campaign=winter-menu-2026&session=8f3c2a91d7e64b0a9c1e5f7a3b2d4c6e8f0a1b3c5d7e9f", 1, 0, 300},
    };
    FILE* f = fopen(argc > 1 ? argv[1] : "sheet.html", "w");
    fprintf(f, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Quish test sheet</title><style>"
               "body{font:14px -apple-system,sans-serif;background:#fff;color:#111;margin:24px}"
               ".c{display:inline-block;vertical-align:top;width:330px;margin:0 18px 28px 0}"
               ".p{font:11px ui-monospace,monospace;color:#555;word-break:break-all}"
               ".pair{display:inline-block;border:2px dashed #bbb;padding:10px;margin-bottom:28px}"
               ".pair .c{width:280px}</style></head><body><h1>Quish test sheet</h1>"
               "<p>Hold the CardputerZero about 15-25 cm from the screen, one code at a time. "
               "Expected = what the engine gives on the Mac. Every domain is fictional; nothing here should be opened.</p>");
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        QsPayload p;
        QsResult r;
        memset(&p, 0, sizeof p);
        qs_payload_parse((const uint8_t*)T[i].text, strlen(T[i].text), &p);
        qs_grade(&p, (uint8_t)T[i].view, &r);
        char exp[160];
        if (r.graded)
            snprintf(exp, sizeof exp, "%s %u - %s", gk_grade_name(r.v.grade), r.v.score, r.verdict_word ? r.verdict_word : "");
        else
            snprintf(exp, sizeof exp, "not graded (%s)", qs_kind_name(p.kind));
        printf("%-38s kind=%-10s expected: %s | %s\n", T[i].label, qs_kind_name(p.kind), exp, r.headline);
        if (i == 13) fprintf(f, "<div class='pair'><b>14 Two codes in view: aim so both are in frame</b><br>");
        fprintf(f, "<div class='c'><b>%s</b><br>", T[i].label);
        svg(f, T[i].text, T[i].px, T[i].mirror);
        fprintf(f, "<div>Expected: <b>%s</b></div><div class='p'>", exp);
        esc(f, T[i].text);
        fprintf(f, "</div></div>");
        if (i == 14) fprintf(f, "</div><br>");
    }
    fprintf(f, "</body></html>\n");
    fclose(f);
    return 0;
}
