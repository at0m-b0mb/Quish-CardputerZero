# Quish

**Read a QR code before your phone does.**

Quish is a QR-phishing ("quishing") checker for the M5Stack CardputerZero. Point the camera at a code and it shows what the code says *before anything opens it*: the domain a link really lands on, the network a Wi-Fi code would join, the account a payment code would pay. Then it grades it, A to F, and says why, one finding at a time.

<p>
  <img src="screenshot/02-sticker-over-meter.png" width="320" alt="Two codes on a parking meter: graded C, one of them may be a sticker">
  <img src="screenshot/15-typed-dark.png" width="320" alt="A typed link: paypa1.com.account-verify.top graded F, do not open">
</p>
<p>
  <img src="screenshot/03-why.png" width="320" alt="Why the grade: findings and ceilings, worst first">
  <img src="screenshot/06-upi-parking.png" width="320" alt="A UPI parking code whose payee name claims a bank its account does not">
</p>

## What it can and cannot tell you

By default Quish reads the code, never the website: it opens nothing and sends nothing. That sets hard limits, and the grades are built around them:

- **The best grade is A, never A+.** A link is held at 92 or below ("cannot see the site"), a Wi-Fi code at 84 ("you would join their network"), a payment at 84 ("cannot see who gets paid"). A clean address can still lead to a bad page.
- **The word *safe* does not appear.** The top verdict is *nothing odd*, which is all a reader of addresses can honestly say.
- **Every ceiling says what held the score down**, and every finding says what it saw, why it matters and what to do.

### The online check (opt-in)

On a link's verdict, **O** offers an online check, and nothing goes out until you press **Enter** on the screen that explains it. Then the device follows the link the way a phone would:

- **The route.** Every redirect, up to ten, plus a page that moves on by `<meta refresh>`. Short links and dynamic-QR services stop being a mystery: the final address is graded with the same rules as the code.
- **The page.** Its title (does it name a brand the address does not belong to?), whether it asks for a password or card details, and whether its form sends what you type to another site. Only the first 256 KB is read, and no script runs.
- **The site.** Who issued its certificate and how new it is, and when the domain was registered (RDAP, via rdap.org). A domain registered this month is one of the strongest signs of a phishing page.

What it costs, said plainly on the device before you agree:

- **Opening a link can tell its owner the code was scanned.** Many phishing codes carry a tracking id.
- **The online grade can only go down.** A site can show a harmless page to one visitor and the real one to the next (cloaking), and Quish never runs scripts, so a clean look earns nothing. A shortener stays held at C even when it lands somewhere ordinary, because where it points can change tomorrow.
- **No cookies, no logins, nothing typed in, nothing stored.** The domain name is sent to rdap.org and the registry it points to.

`quish-probe` runs the same check from a computer, for testing links in bulk: `cmake --build --preset <preset> --target quish-probe`, then `quish-probe <url>...`. It opens every link it is given; use it only on links you are allowed to open.

## What it catches

| Attack | How it shows |
| --- | --- |
| A sticker over the real code | Two codes in view on something that takes money: held at 64, *one of them may be a sticker*. Results are listed worst first, so the likelier sticker is the one you see. |
| Lookalike domains | `paypa1`, `arnazon`, `pay-pal`, in the domain *or* in a subdomain (`paypa1.com.account-verify.top`). |
| A brand worn as a subdomain | `paypal.secure-login.xyz`: the inverted box shows `secure-login.xyz`, where the phone really goes. |
| Hidden destinations | Link shorteners and dynamic-QR redirect services (`qrco.de`, `qr1.be`, `me-qr.com` and others) hold the grade at C: the destination is not in the code. |
| Cheap throwaway domains | `.top`, `.xyz`, `.icu` and the other endings abuse concentrates in. |
| Credential bait | `login`, `verify`, `account`, `suspended` in the address. |
| Hostile schemes | `javascript:`, `data:`, `intent:`: *DO NOT OPEN*. |
| Wi-Fi codes | Open and WEP networks (anyone nearby can listen), hidden networks. The password is masked until you ask for it. |
| Payment codes (UPI, EPC/SEPA) | A payee name that claims a bank or company the account does not mention; a missing name; a pre-filled amount. |
| Crypto requests | Bitcoin, Ethereum and Lightning addresses: held at 58, *cannot be undone*. |
| Links from texts and emails | Press **T** and type the link; it is graded exactly like a scanned one. |

Contacts, calendar events, places, plain text and 2FA setup codes are shown and explained but not graded (text with a link inside is graded by the link); a 2FA secret is never shown at all, only its length.

## Keys

| Screen | Keys |
| --- | --- |
| Scan | **D** run the next demo code, **T** type a link, **I** about, **L** light/dark, hold **Esc** to quit |
| Verdict | **Enter** why, **R** raw text, **C** next code (when there are several), **Esc** back to scanning |
| Why | **F**/**X** move, **Enter** read a finding |
| Finding | **F**/**X** scroll, **Z**/**C** previous/next finding |
| Raw | **F**/**X** scroll, **P** show a Wi-Fi password |
| Type a link | type, **Enter** check, **Del** delete |

**PrtSc** saves a screenshot. The theme choice is kept in `~/.config/quish/quish.conf`.

## Demo codes

**D** cycles through ten codes: a cafe menu, a parking meter, a sticker over a meter, a parcel redelivery text, a dynamic-QR poster, two Wi-Fi codes, two UPI payments and a crypto donation. Each is drawn into a camera-sized frame with grain and read back through the same decoder the camera uses, so a demo exercises the whole path. Every domain is fictional or reserved, and nothing is ever opened.

## Camera

On the device Quish reads frames from `rpicam-vid` (640x480, greyscale from the Y plane, 10 fps), which the CardputerZero image ships as `rpicam-apps-lite`. Codes are decoded with [quirc](https://github.com/dlbeer/quirc). A frame that reads nothing gets a sharpened retry, and empty frames alternate between two sharpenings, so a slightly out-of-focus code still reads without slowing the camera down.

Measured on synthetic codes with sensor-like noise, 40 placements per row (`tests/quish_test.c` holds the decoder to these):

| Blur, in modules | Codes read |
| --- | --- |
| up to 0.2 | 40 of 40, at every size |
| about 0.3 to 0.4 | 32 to 40 of 40 |
| 0.5 | 14 to 32 of 40 |
| 0.6 and beyond | none |

If a code will not read, move back until it is sharp: a fixed-focus lens held too close is the usual cause.

> [!NOTE]
> **Not yet verified on hardware:** the camera's focus distance, its frame stride from `rpicam-vid`, and the keyboard's symbol keys. The keyboard map is the device's own (`tca8418_keypad_m5stack_keymap.map`, read at start-up when present), but it has only been compiled, not typed on. Everything else is tested on the desktop simulator and in the host tests.

## Building

Quish is built on the [CardputerZero application template](https://github.com/CardputerZero/Template): LVGL 9.5, CMake presets, a desktop SDL2 simulator and CPack Debian packaging.

### Desktop simulator (macOS)

```shell
brew install cmake ninja libpng jpeg fmt sdl2 freetype
cmake --preset darwin-arm64
cmake --build build/darwin-arm64 --config Debug
./build/darwin-arm64/Debug/quish
```

The simulator has no camera; press **D** for the demo codes. `QUISH_SHOTS=<dir>` makes the store screenshots into `<dir>` and quits.

### Device package

Cross-build with the template's toolchain:

```shell
cmake --workflow --preset cp0-cross-package
```

or build natively in a Debian trixie arm64 container (the same release and architecture as the device, so the container's root is the sysroot):

```shell
cmake --preset cp0-native -DCM0_SDK_ROOT=/
cmake --build --preset cp0-native-rel
cd build/cp0-native && cpack -G DEB -C Release
```

The package lands in `dist/Quish_<version>_rev1_arm64.deb`.

### Tests

```shell
make -C tests
```

Three suites, under AddressSanitizer and UBSan:

- `gk_regression_test` is Gatekeeper's own suite, run unchanged against the forked engine, so the fork cannot quietly break a decision Gatekeeper made.
- `quish_test` covers payload parsing, every grade path, the camera path from pixels to payload (mirrored, blurred, low-contrast and multiple codes), fuzz invariants (no grade ever claims more than it can see) and the metadata wording.
- `theme_test` checks WCAG contrast for every text colour on every surface, in both themes.

### Store pre-check

```shell
python3 tools/store_precheck.py <checkout of CardputerZero/packages>
```

This runs the store's own `store_meta_policy.py` and `install_path_policy.py` against `app-builder.json` and the built `.deb`, staged the way `czdev publish` stages them.

## Layout

| Path | What |
| --- | --- |
| `engine/gk_*` | URL parser and grading engine, forked from Gatekeeper (Flipper Zero) with QR, Wi-Fi and payment signals added |
| `engine/qs_code.*` | What a QR payload is (link, Wi-Fi, UPI, EPC, crypto, OTP, vCard, ...) and how it is graded |
| `engine/qs_decode.*` | quirc wrapper: dedupe, mirrored codes, sharpened retries, codes-in-view count |
| `src/view/` | The screens, the theme tokens and the demo codes |
| `src/platform/camera_source.*` | `rpicam-vid` reader thread |
| `tools/` | Engine fork scripts, icon generator, store pre-check |

## Test scenes

`docs/test-scenes.html` is a page of fourteen scenes to hold the device up to: a sticker over a parking
meter, a missed-delivery card, a fine on a windscreen, an account letter, a punycode bank insert, a crypto
flyer, open Wi-Fi, a scooter sticker that hands you an app file, an IT memo pointing at a bare IP, a
payment standee, a script, a calm cafe control and one code that is safe for the online check. Each scene
shows the grade the engine gives it and what to look for. Every company, place and person is invented.
Rebuild it after an engine change:

```
cc -std=gnu2x -O1 -w -I engine -I third_party/qrcodegen tools/test_scenes.c \
   engine/gk_url.c engine/gk_ndef.c engine/gk_verdict.c engine/qs_code.c \
   third_party/qrcodegen/qrcodegen.c -o build/test_scenes
build/test_scenes docs/test-scenes.html
```

## Licence

MIT; see [LICENSE](LICENSE). Bundled: Source Serif 4, Inter and JetBrains Mono (SIL OFL 1.1), quirc (ISC), QR Code generator by Project Nayuki (MIT). See `assets/fonts/LICENSE.txt`.
