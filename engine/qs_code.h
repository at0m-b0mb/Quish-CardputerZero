/* What a QR code says, and what Quish makes of it.
 *
 * A QR code is only a string. Phones decide what to do with it by its first
 * few characters: "https://" opens a page, "WIFI:" joins a network,
 * "upi://pay" opens a payment app with the payee already filled in. Quish
 * reads the string the same way a phone does, then hands each kind to the
 * grader with the evidence that matters for that kind.
 *
 * No allocation and no I/O: this file and the engine under it are built for
 * the host tests first and the device second.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gk_url.h"
#include "gk_verdict.h"

#ifdef __cplusplus
extern "C" {
#endif

#define QS_RAW_MAX 1024
#define QS_FIELD_MAX 96

typedef enum {
    QsKindEmpty = 0,
    QsKindLink, /* opens something: a page, a call, a text, an email */
    QsKindWifi, /* joins a network */
    QsKindUpi, /* Indian UPI payment request */
    QsKindSepa, /* European EPC "girocode" bank transfer */
    QsKindCrypto, /* cryptocurrency payment request or bare address */
    QsKindOtp, /* otpauth:// -- a two-factor secret */
    QsKindContact, /* vCard or MECARD */
    QsKindPlace, /* geo: coordinates */
    QsKindEvent, /* calendar entry */
    QsKindText, /* anything else */
} QsKind;

typedef struct {
    QsKind kind;

    char raw[QS_RAW_MAX]; /* the decoded bytes, NUL-terminated, truncated if needed */
    uint16_t raw_len;
    bool raw_truncated;
    bool raw_binary; /* control bytes other than tab and newline */

    /* The link that will be graded, when there is one. For a link code this
     * is the whole code (with SMSTO:/MATMSG: rewritten to sms:/mailto:); for
     * text, a contact or an event it is the first link found inside. */
    char url[GK_URL_MAX];
    bool has_url;
    bool url_embedded;

    /* Wi-Fi */
    char ssid[QS_FIELD_MAX];
    char wifi_security[16]; /* as written: WPA, WEP, nopass, SAE ... */
    char wifi_password[72]; /* shown only when the user asks */
    bool wifi_hidden;

    /* Payments */
    char payee[QS_FIELD_MAX]; /* UPI pn, EPC beneficiary name */
    char account[QS_FIELD_MAX]; /* UPI pa, IBAN, wallet address */
    char amount[24];
    char currency[8];
    char note[QS_FIELD_MAX]; /* UPI tn, EPC remittance text */
    char coin[16]; /* bitcoin, ethereum, lightning ... */

    /* otpauth -- the secret itself is never copied, only its length */
    char issuer[QS_FIELD_MAX];
    char label[QS_FIELD_MAX];
    uint16_t secret_len;

    /* Contact, place, event, text: a one-line title */
    char title[QS_FIELD_MAX];
} QsPayload;

/** Read a decoded QR payload. Returns false only when there is nothing at all
 *  (len 0); everything else is classified, falling back to QsKindText. */
bool qs_payload_parse(const uint8_t* data, size_t len, QsPayload* out);

const char* qs_kind_name(QsKind k);

typedef struct {
    GkVerdictResult v; /* grade, score, findings, ceilings */
    bool graded; /* false for kinds with nothing to grade (a contact, a 2FA secret) */
    const char* lead; /* "Your phone goes to", "You would join", "You would pay" */
    char headline[QS_FIELD_MAX]; /* the one thing to read: domain, network, payee */
    char subline[QS_FIELD_MAX]; /* account, security, amount */
    const char* verdict_word; /* big word under the grade */
    const char* action; /* one imperative line */
} QsResult;

/** Grade a parsed payload. codes_in_view is how many codes the camera saw in
 *  the same frame; 0 or 1 means just this one. */
void qs_grade(const QsPayload* p, uint8_t codes_in_view, QsResult* out);

#ifdef __cplusplus
}
#endif
