"""One-shot: rewrite the vendored Gatekeeper v1.0 engine (a395d0b) for a printed code.

Every replacement must match exactly once, or the script stops: a str.replace
that matches nothing is a silent no-op, and a silent no-op here would leave
NFC wording on a QR scanner's screen.

Do not re-run over engine/: it has been edited in place since the fork
(lookalike brands in subdomains, the "one may be a sticker" ceiling, the
clamped gk_cat_n and the port formatter). Kept as the record of the fork.
"""
import pathlib, sys

P = pathlib.Path(sys.argv[1]) / "gk_verdict.c"
s = P.read_text()

R = [
 ('"Gatekeeper reads the tag, not the website. A perfectly ordinary address can still "\n'
  '         "lead to a page that asks for your card. The Flipper has no network connection and "\n'
  '         "never will, so the top of this scale is A. A+ is unreachable on purpose.",',
  '"Quish reads the code, not the website. A perfectly ordinary address can still lead "\n'
  '         "to a page that asks for your card, and Quish never opens it to find out -- "\n'
  '         "opening it is the thing you are trying not to do. So the top of this scale is A. "\n'
  '         "A+ is unreachable on purpose.",'),
 ('"The address you would actually visit is not stored on this tag. It lives on the "\n'
  '         "shortening service\'s server, can be pointed somewhere else after the tag is "\n'
  '         "printed, and cannot be looked up from here.',
  '"The address you would actually visit is not in this code. It lives on the "\n'
  '         "shortening service\'s server, can be pointed somewhere else after the code is "\n'
  '         "printed, and cannot be looked up from here.'),
 ('"Shortened link",\n         "The address you',
  '"Shortened or dynamic link",\n         "The address you'),
 ('"This link is not a page, it is a download. A tag on a wall has no business "',
  '"This link is not a page, it is a download. A code on a wall has no business "'),
 (' * walking the bands backwards: what combination *should* land a tag in D,',
  ' * walking the bands backwards: what combination *should* land a code in D,'),
 ('"The text stored on the tag names somebody other than the destination.",\n'
  '         "A Smart Poster carries a caption next to its link, and phones show the caption. "',
  '"The text in the code names somebody other than the destination.",\n'
  '         "Some codes carry a caption next to their link, and phones show the caption. "'),
 ('"No business puts an address like this on a poster.',
  '"No business prints an address like this on a sign.'),
 ('"There is no legitimate reason for a public tag to do this.",',
  '"There is no legitimate reason for a public code to do this.",'),
 ('"The host is a link-shortening service.",\n'
  '         "The tag does not contain the destination -- it contains a lookup key for one. The "\n'
  '         "owner can change where it points at any time, including after the tag has been "\n'
  '         "inspected and stuck to a wall.",',
  '"The host is a link-shortening or dynamic-QR service.",\n'
  '         "The code does not contain the destination -- it contains a lookup key for one. The "\n'
  '         "owner can change where it points at any time, including after the code has been "\n'
  '         "checked and stuck to a wall. Most \\"dynamic QR\\" generators work this way, and "\n'
  '         "they also count every scan.",'),
 ('"Nothing on a poster needs a domain that reads as an attachment.",',
  '"Nothing on a sign needs a domain that reads as an attachment.",'),
 ('"The tag leaves it to the phone to guess, and phones guess http. It is sloppy on an "\n'
  '         "honest tag and useful on a dishonest one,',
  '"The code leaves it to the phone to guess, and phones guess http. It is sloppy on an "\n'
  '         "honest code and useful on a dishonest one,'),
 ('"check. A tag on a wall has no honest use for any of them.",\n'
  '         "Do not tap this. There is no version of this that is fine.",',
  '"check. A code on a wall has no honest use for any of them.",\n'
  '         "Do not open this. There is no version of this that is fine.",'),
 ('"This tag does not open a page: it starts a call, a message or an email.",',
  '"This code does not open a page: it starts a call, a message or an email.",'),
 ('"A poster that hands you an .apk or an .exe is not offering you a menu.',
  '"A sign that hands you an .apk or an .exe is not offering you a menu.'),
 ('"that a tag is a strange way to be sent to a login page at all -- nobody signs in "\n'
  '         "to their bank because a sticker asked them to.",\n'
  '         "Reach a login page the way you normally would, not from a tag.",',
  '"that a code is a strange way to be sent to a login page at all -- nobody signs in "\n'
  '         "to their bank because a sticker asked them to.",\n'
  '         "Reach a login page the way you normally would, not from a code.",'),
 ('"The address on this tag is longer than Gatekeeper will hold.",',
  '"The address in this code is longer than Quish will hold.",'),
 ('"The domain is one Gatekeeper knows by name.",',
  '"The domain is one Quish knows by name.",'),
 ('"makes of this tag may not be what Gatekeeper made of it.",',
  '"makes of this code may not be what Quish made of it.",'),
 ('"point. These are the tags worth being certain about,',
  '"point. These are the codes worth being certain about,'),
 ('case GkFamTag:\n        return "The tag itself";',
  'case GkFamTag:\n        return "The code itself";'),
 ('return "DO NOT TAP";', 'return "DO NOT OPEN";'),
 ('return "Read the domain before you tap";', 'return "Read the domain before you open it";'),
 ('return "Walk away. Report the tag.";', 'return "Walk away. Report the code.";'),
 ('return "There is no link on this tag";', 'return "There is no link in this code";'),
 # Dynamic-QR generators redirect exactly like shorteners. Only hosts known to be
 # redirect services: a wrong entry here caps an honest code at C. Entries are
 # registrable domains (matched whole), so l.ead.me is listed as ead.me.
 ('"snip.ly",      "shrtco.de",   "1link.in",    "wa.link",',
  '"snip.ly",      "shrtco.de",   "1link.in",    "wa.link",\n'
  '    "ead.me",       "qr1.be",      "me-qr.com",   "scnv.io",'),
]
for old, new in R:
    n = s.count(old)
    if n != 1:
        sys.exit(f"expected 1 match, found {n}:\n{old[:120]}")
    s = s.replace(old, new)

left = [l for l in s.splitlines() if ('"' in l) and any(w in l for w in ("Gatekeeper", "Flipper", " tag", "Tag ", "tap"))]
P.write_text(s)
print(f"{len(R)} replacements applied")
print("remaining strings mentioning tag/tap/Gatekeeper (NFC-only signals are expected):")
for l in left: print("  ", l.strip()[:110])
