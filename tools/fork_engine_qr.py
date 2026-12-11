"""One-shot, after fork_engine.py: add the printed-code evidence to the engine.

A QR code can carry things an NFC poster tag rarely does -- a Wi-Fi login, a
payment request -- and a camera sees things a reader cannot: two codes at once.
All of it goes through the same points-and-ceilings machinery, so a Wi-Fi code
and a link are graded on one scale and explained the same way.

Do not re-run over engine/: it has been edited in place since the fork
(lookalike brands in subdomains, the "one may be a sticker" ceiling, the
clamped gk_cat_n and the port formatter). Kept as the record of the fork.
"""
import pathlib, sys
D = pathlib.Path(sys.argv[1])

def edit(name, pairs):
    p = D / name; s = p.read_text()
    for old, new in pairs:
        n = s.count(old)
        if n != 1: sys.exit(f"{name}: expected 1 match, found {n}:\n{old[:140]}")
        s = s.replace(old, new)
    p.write_text(s); print(f"{name}: {len(pairs)} edits")

edit("gk_verdict.h", [
 ('/* The grader.\n',
  '/* The grader.\n *\n * Forked from Gatekeeper v1.0 (a395d0b) for Quish: the wording speaks of codes,\n'
  ' * and gk_verdict_grade_ex() grades evidence that lives outside a URL (a Wi-Fi\n'
  ' * login, a payment request, two codes in one picture) on the same scale.\n'),
 ('    GkSigUrlTruncated,\n',
  '    GkSigUrlTruncated,\n    GkSigManyCodes, /* the camera saw more than one code at once */\n\n'
  '    /* -------- Wi-Fi codes -------- */\n    GkSigWifiOpen,\n    GkSigWifiWep,\n    GkSigWifiHidden,\n\n'
  '    /* -------- payment codes -------- */\n    GkSigPayNameMismatch, /* payee name says a brand the account does not */\n'
  '    GkSigPayNoName,\n    GkSigCrypto,\n'),
 ('    GkSigMoneyContext,\n',
  '    GkSigMoneyContext,\n    GkSigWifiRemembered,\n    GkSigPayAmount,\n'),
 ('    GkCapHostile, /* it is not a web address at all */\n',
  '    GkCapHostile, /* it is not a web address at all */\n'
  '    GkCapNetwork, /* always on for Wi-Fi: you would join their network */\n'
  '    GkCapOpenAir, /* no encryption worth the name on the air */\n'
  '    GkCapPayee, /* always on for payments: who gets paid is not visible */\n'
  '    GkCapIrreversible, /* nobody can reverse it */\n'),
 ('/** Grade a bare URL with no tag context.',
  '/* ------------------------------------------------------- outside evidence */\n\n'
  '#define GK_EXTRA_MAX 8\n\n'
  'typedef struct {\n    GkSignalId id;\n    char evidence[GK_EVIDENCE_MAX];\n} GkExtraSignal;\n\n'
  '/* Evidence that is not in the URL. base_cap is the ceiling that is always in\n'
  ' * play for this kind of code: GkCapNoSite for a link, GkCapNetwork for Wi-Fi,\n'
  ' * GkCapPayee for a payment. Each is below the A+ floor, on purpose. */\n'
  'typedef struct {\n    GkCapId base_cap;\n    GkExtraSignal sig[GK_EXTRA_MAX];\n    uint8_t count;\n} GkExtra;\n\n'
  'void gk_extra_init(GkExtra* x, GkCapId base_cap);\n'
  '/** Adds a signal; silently ignores a full list or an id out of range. */\n'
  'void gk_extra_add(GkExtra* x, GkSignalId id, const char* evidence);\n\n'
  '/** Grade a link plus outside evidence. `url` may be NULL for a code that is\n'
  ' *  not a link: the grade then comes from `extra` alone, and with no extra\n'
  ' *  signals either the result is GkGradeNone. `extra` may be NULL. */\n'
  'void gk_verdict_grade_ex(const char* url, const GkExtra* extra, GkVerdictResult* out);\n\n'
  '/** Grade a bare URL with no tag context.'),
])

edit("gk_verdict.c", [
 ('         "that is the whole reason it was written this way.",\n         14},\n',
  '         "that is the whole reason it was written this way.",\n         14},\n'
  '    [GkCapNetwork] =\n        {"You would join their network",\n'
  '         "Whoever runs a network sees which sites every device on it visits, and can put a "\n'
  '         "page of their choosing in front of you before you reach the one you asked for. "\n'
  '         "Quish can read the login in the code; it cannot read the intentions of whoever "\n'
  '         "owns the router.",\n         84},\n'
  '    [GkCapOpenAir] =\n        {"Anyone nearby can listen",\n'
  '         "This network has no encryption, or encryption that was broken years ago. Anyone "\n'
  '         "within range can read what goes over it and can run a network of the same name.",\n'
  '         66},\n'
  '    [GkCapPayee] =\n        {"Cannot see who gets paid",\n'
  '         "The code holds an account and a name, and both were typed by whoever printed it. "\n'
  '         "Nothing here can confirm the account belongs to the business in front of you. "\n'
  '         "Your payment app shows the registered name before you confirm: that line, not "\n'
  '         "this grade, is the check that matters.",\n         84},\n'
  '    [GkCapIrreversible] =\n        {"Cannot be undone",\n'
  '         "A cryptocurrency payment has no bank, no chargeback and no one to call. If this "\n'
  '         "code was swapped, the money is gone the moment you confirm.",\n         58},\n'),
 ('         GkFamTag, 10, GkCapCount},\n\n    /* -------------------------------------------------------------- notes */\n',
  '         GkFamTag, 10, GkCapCount},\n'
  '    [GkSigManyCodes] =\n        {"More than one code in view",\n'
  '         "The camera saw more than one QR code in the same picture.",\n'
  '         "Scam codes are usually stickers printed to sit over a real one, and the two often "\n'
  '         "end up side by side or overlapping. Signs sometimes carry two honest codes too, "\n'
  '         "which is why this costs points and decides nothing.",\n'
  '         "Run a fingernail along the edge of the code. A sticker lifts; print does not.",\n'
  '         GkFamTag, 10, GkCapCount},\n\n'
  '    /* ------------------------------------------------------------- Wi-Fi */\n'
  '    [GkSigWifiOpen] =\n        {"Open network",\n'
  '         "The code joins a Wi-Fi network with no password.",\n'
  '         "Nothing on an open network is encrypted between your device and the router, and "\n'
  '         "anyone can start a network with the same name. Your phone cannot tell the two "\n'
  '         "apart.",\n'
  '         "Fine for a map. Not for anything you would sign in to.",\n'
  '         GkFamRoute, 18, GkCapOpenAir},\n'
  '    [GkSigWifiWep] =\n        {"Broken encryption (WEP)",\n'
  '         "The network uses WEP.",\n'
  '         "WEP was broken in 2001 and can be cracked in minutes with free tools. It is open "\n'
  '         "Wi-Fi with extra steps.",\n'
  '         "Treat it exactly as an open network.",\n'
  '         GkFamRoute, 18, GkCapOpenAir},\n'
  '    [GkSigWifiHidden] =\n        {"Hidden network",\n'
  '         "The code joins a network that does not announce its name.",\n'
  '         "Hiding a network does not hide it. It makes every device that has joined it call "\n'
  '         "out its name everywhere it goes, looking for it, which is the opposite of private.",\n'
  '         "Forget this network on your phone when you leave.",\n'
  '         GkFamRoute, 4, GkCapCount},\n\n'
  '    /* ----------------------------------------------------------- payments */\n'
  '    [GkSigPayNameMismatch] =\n        {"Name and account disagree",\n'
  '         "The payee name names a company the account does not.",\n'
  '         "The name in a payment code is free text: anyone can type a bank or a parking "\n'
  '         "company into it. The account is where the money goes, and it does not mention "\n'
  '         "that company at all.",\n'
  '         "Pay at the counter, or through the company\'s own app.",\n'
  '         GkFamDeception, 30, GkCapImpersonation},\n'
  '    [GkSigPayNoName] =\n        {"No payee name",\n'
  '         "The payment request gives an account but no name.",\n'
  '         "Payment apps show the name from the code first. Without one you are paying a "\n'
  '         "string of characters, and only your app\'s registered-name line says whose.",\n'
  '         "Read the registered name in your payment app before confirming.",\n'
  '         GkFamIntent, 8, GkCapCount},\n'
  '    [GkSigCrypto] =\n        {"Asks for cryptocurrency",\n'
  '         "The code is a request to send cryptocurrency to an address.",\n'
  '         "A wallet address is a long random string that nobody checks character by "\n'
  '         "character, which is why swapping one is the whole scam. A printed code in a "\n'
  '         "public place asking for crypto has every property a scammer wants.",\n'
  '         "Get the address from the person or business directly, not from a sticker.",\n'
  '         GkFamIntent, 22, GkCapIrreversible},\n\n'
  '    /* -------------------------------------------------------------- notes */\n'),
 ('         "where being wrong costs something.",\n         "",\n         GkFamNote, 0, GkCapCount},\n};',
  '         "where being wrong costs something.",\n         "",\n         GkFamNote, 0, GkCapCount},\n'
  '    [GkSigWifiRemembered] =\n        {"Your phone will remember it",\n'
  '         "Joining saves this network name on your device.",\n'
  '         "From then on your phone joins any network with this name by itself, anywhere -- "\n'
  '         "including one somebody set up to be joined.",\n'
  '         "",\n         GkFamNote, 0, GkCapCount},\n'
  '    [GkSigPayAmount] =\n        {"Amount already filled in",\n'
  '         "The code sets how much you pay.",\n'
  '         "Normal for a bill or a ticket machine. Compare it with the price on the sign: a "\n'
  '         "swapped code does not always change the amount, but it sometimes does.",\n'
  '         "",\n         GkFamNote, 0, GkCapCount},\n};'),
 ('    bool brand_hit; /* some brand signal already fired */\n} GkCtx;',
  '    bool brand_hit; /* some brand signal already fired */\n'
  '    GkCapId base_cap; /* the ceiling always in play for this kind of code */\n} GkCtx;'),
 ('    active[GkCapNoSite] = true;\n', '    active[c->base_cap < GkCapCount ? c->base_cap : GkCapNoSite] = true;\n'),
 ('static void gk_grade_common(const GkTag* tag, const char* url, GkVerdictResult* out) {\n'
  '    memset(out, 0, sizeof(*out));\n'
  '    out->status = GkTagOk;\n'
  '    out->grade = GkGradeNone;\n'
  '    out->verdict = GkVerdictNothing;\n'
  '    out->raw_score = 100;\n'
  '    out->score = 0;\n\n'
  '    if(!url || url[0] == \'\\0\') {\n',
  'static void gk_pass_extra(GkCtx* c, const GkExtra* x) {\n'
  '    if(!x) return;\n'
  '    for(uint8_t i = 0; i < x->count && i < GK_EXTRA_MAX; i++) {\n'
  '        GkSignalId id = x->sig[i].id;\n'
  '        if(id <= GkSigNone || id >= GkSigCount) continue;\n'
  '        gk_add(c, id, x->sig[i].evidence[0] ? x->sig[i].evidence : NULL);\n'
  '    }\n}\n\n'
  'static void gk_grade_common(\n'
  '    const GkTag* tag,\n    const char* url,\n    const GkExtra* extra,\n    GkVerdictResult* out) {\n'
  '    memset(out, 0, sizeof(*out));\n'
  '    out->status = GkTagOk;\n'
  '    out->grade = GkGradeNone;\n'
  '    out->verdict = GkVerdictNothing;\n'
  '    out->raw_score = 100;\n'
  '    out->score = 0;\n\n'
  '    /* Not a link, but evidence of its own: a Wi-Fi login or a payment. */\n'
  '    if((!url || url[0] == \'\\0\') && extra && extra->count) {\n'
  '        GkCtx c;\n        memset(&c, 0, sizeof(c));\n        c.out = out;\n        c.base_cap = extra->base_cap;\n'
  '        gk_pass_extra(&c, extra);\n        gk_finish(&c);\n        return;\n    }\n\n'
  '    if(!url || url[0] == \'\\0\') {\n'),
 ('    c.out = out;\n    c.u = &u;\n',
  '    c.out = out;\n    c.u = &u;\n    c.base_cap = extra ? extra->base_cap : GkCapNoSite;\n'),
 ('    gk_pass_tag(&c, tag);\n    gk_finish(&c);\n', '    gk_pass_tag(&c, tag);\n    gk_pass_extra(&c, extra);\n    gk_finish(&c);\n'),
 ('    gk_grade_common(tag, tag->has_url ? tag->url : NULL, out);',
  '    gk_grade_common(tag, tag->has_url ? tag->url : NULL, NULL, out);'),
 ('void gk_verdict_grade_url(const char* url, GkVerdictResult* out) {\n    if(!out) return;\n    gk_grade_common(NULL, url, out);\n}',
  'void gk_verdict_grade_url(const char* url, GkVerdictResult* out) {\n    if(!out) return;\n    gk_grade_common(NULL, url, NULL, out);\n}\n\n'
  'void gk_extra_init(GkExtra* x, GkCapId base_cap) {\n    if(!x) return;\n    memset(x, 0, sizeof(*x));\n'
  '    x->base_cap = base_cap < GkCapCount ? base_cap : GkCapNoSite;\n}\n\n'
  'void gk_extra_add(GkExtra* x, GkSignalId id, const char* evidence) {\n'
  '    if(!x || id <= GkSigNone || id >= GkSigCount || x->count >= GK_EXTRA_MAX) return;\n'
  '    GkExtraSignal* s = &x->sig[x->count++];\n    s->id = id;\n    s->evidence[0] = \'\\0\';\n'
  '    if(evidence) gk_cat(s->evidence, sizeof(s->evidence), evidence);\n}\n\n'
  'void gk_verdict_grade_ex(const char* url, const GkExtra* extra, GkVerdictResult* out) {\n'
  '    if(!out) return;\n    gk_grade_common(NULL, url, extra, out);\n}'),
])
