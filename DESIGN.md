# LoRa Suite — Design

A multi-app LoRa toolkit (40 apps) for the **M5Stack Cardputer-Adv** + **Cap LoRa868**
(SX1262 radio + ATGM336H GPS), at `/home/vlad/workspace/my/lora-suite`. This document
is the maintainable companion to the rendered [design brief](docs/design-brief.html);
see [ROADMAP.md](ROADMAP.md) for the feature backlog and [README.md](README.md) for
the user-facing overview.

## Principles

- **Thin apps over shared services.** The hard parts — radio state machine, GPS,
  framing, crypto, mesh dedup, duty accounting — live in shared services. Adding
  an app means writing a screen, not a driver.
- **The portable core is host-tested.** Everything in `src/proto` and `src/crypto`
  is dependency-free C++ with native unit tests (`test/native/run.sh`, 174k checks incl. a 60-day virtual-clock soak),
  so protocol/codec/logic bugs are caught without hardware.
- **Respect the band.** Airtime is metered **per regulatory sub-band** — the limits
  are not uniform (868.0–868.6 is 1%, 869.4–869.65 is 10% at 500 mW) — and the
  Marshal scheduler gates every transmission, including the raw path used for
  foreign protocols.

## Layers

```
apps/      40 keyboard-driven screens (each an App subclass)
shell/     launcher · screen manager · context (ctx) · net glue · archive FIFO · ble_bridge
ui/        theme (RGB565 palette) · widgets (header/footer/status bar)
services/  lora (RadioLib SX1262) · gps (TinyGPSPlus) · storage (NVS+SD) · clock · audio · ir · uplink
           power (plans/blanking/sleep) · blackbox (watchdog + crash log) · worker (core 0)
proto/     frame · airtime · duty · bandplan · dedup · nodetable · geo · payloads · qos · txqueue
           roster · solar · ledger · rules · meshoverlay · meshtastic · protobuf_lite · nec
           base64 · mqtt · powerpolicy · crashlog · applist · bgsched · configbundle
           mstime (wrap-safe millis comparisons)
           squeeze · defrag · wavfmt · bmp · battlog · ircodes    (portable, tested)
crypto/    chacha20 · channel · aes · sha256 (HMAC/HKDF)          (portable, tested)
hal/       pins.h · spi_bus (shared radio+SD mutex)
```

### The `App` interface (`shell/app.h`)
Every screen implements: `name/callsign/category`, `onEnter/onExit`, `onKey`,
`onPacket` (channel-matched frames), `onRawPacket` (all frames — Monitor),
`update` (foreground only), **`background`** (every loop, foreground or not — the
hook that makes true background daemons cheap: Beacon, Mayday, Reactor, Chronos,
Countdown, Reflex, Archive-flush all use it), `consumesText` (gates global keys
during text entry), and `drawIcon` (a 20×20 vector glyph for the launcher).

### Shared state — `ctx` (`shell/context.h`)
One global `Context`: `NodeTable`, `MeshOverlay` (foreign Meshtastic nodes),
`MeshtasticCfg` (which Meshtastic network we join),
`Roster`, `ArchiveLog`, `RuleEngine`, active
`Channel`/`RadioCfg`, identity, power/presence, unread counter, a cross-app nav
intent (`navRequest`/`pendingPeer`), and countdown state. Apps read/write it;
services are wired in at boot.

## Wire protocol (`proto/frame.h`)

13-byte header + payload (≤200 B) + CRC-16, little-endian:

```
MAGIC VER TYPE FLAGS CHAN HOP SRC(2) DST(2) MSGID(2) LEN | PAYLOAD | CRC16(2)
```

- **Types:** TEXT, ACK, BEACON, PING, PONG, TELEMETRY, ALERT, NODEINFO,
  FILECHUNK, TIMESYNC, WAYPOINT, COUNTDOWN.
- **Flags:** ACK_REQ, ENCRYPTED, MESH, FRAGMENT, HEALTH, LOWPWR, MAC, SQUEEZE
  (all 8 bits are now allocated).
- **Version 3** (`PROTO_VERSION`): v2 grew the Pulse health TLV to 7 bytes
  (+presence); v3 added authentication, compression and fragmentation together
  (one break instead of three). `decode()` rejects other versions → mixed-firmware
  fails closed.
- A non-wire `airTag` byte annotates each frame for Ledger attribution.
- Payloads on a keyed channel are ChaCha20-encrypted, nonce bound to (src, msgid),
  then authenticated — see below.

### v3: authenticate, compress, fragment

The three compose in a fixed order, and the order matters:

**TX** — compress (`squeeze`) → fragment if still over one frame → per fragment:
encrypt → MAC. **RX** — verify MAC → decrypt → reassemble → decompress.

- **Encrypt-then-MAC** (`crypto/channel.h seal`/`open`). The tag is a truncated
  8-byte HMAC-SHA256 over a canonical header image plus the length-prefixed
  ciphertext, under a MAC key derived from a *separate* HKDF info string. `hop` is
  deliberately excluded: relays rewrite it in flight. Verification is
  constant-time, happens before decryption, and a keyed frame lacking `FLAG_MAC`
  is refused outright so a v3 node can't be downgraded to unauthenticated v2
  behaviour.
- **Squeeze** (`proto/squeeze.h`) — fixed-dictionary codec, ~48% of original on
  representative traffic. Compressing *before* encrypting is the right order here
  (ciphertext is incompressible); the usual CRIME/BREACH caveat about compressing
  attacker-influenced secrets alongside secrets does not apply to a one-shot
  operator-composed message.
- **Defrag** (`proto/defrag.h`) — 4 slots keyed by (src, group), tolerant of
  out-of-order and duplicate fragments (relayed copies), oldest-slot eviction and
  a 60 s timeout sweep so a vanished peer can't wedge a slot. The receiver's slot
  size (`FRAG_BODY_MAX`) is the binding limit on fragment size — the sender clamps
  to it even on a cleartext channel where the frame itself would allow more.
- Reassembled messages can exceed one `Frame`, so completed text is delivered
  through `App::onTextMessage` rather than `onPacket`, and the ACK is sent from the
  RX choke (once per message, not per fragment) instead of from inside Courier.

## Key subsystems

- **Mesh relay + dedup** (`main.cpp onRadioFrame`) — the single RX choke point.
  Updates the node table, taps Monitor, relays `FLAG_MESH` frames (hop-limit +
  `relayDedup`, on the *still-encrypted* copy, alerts forwarded urgent, blocked
  contacts skipped), then channel-filters, decrypts, strips the health tail,
  routes by type, and feeds Reflex. A separate `rxDedup` gates archive/unread so
  relayed copies count once.
- **Marshal** (`services/lora_service`) — `sendFrame()` enqueues into a priority
  `TxQueue` (QoS by class, age-promotion capped below alerts); `pump()` (each
  loop) does CAD listen-before-talk + the duty gate, transmits one frame, and
  charges the sub-band's governor (`BandDuty`) + `AirLedger`. `cancel()` powers
  Recall. `transmitRaw()` — the foreign-protocol path — goes through the same duty
  gate, and refuses to run while an app owns the radio in receive-only mode.
- **Pulse + Presence** — a 7-byte health TLV (batt/uptime/heap/duty/temp/reboot/
  presence) piggybacks on BEACON/TELEMETRY/PONG behind `FLAG_HEALTH`, stripped
  centrally; Fleet renders it. Presence is one byte of that TLV.
- **Chronos + Countdown** — GPS-UTC disciplined `Clock` with `adopt()` (mesh
  TIMESYNC, source-ranked). Countdown broadcasts an absolute UTC fire-time so
  every node fires on the same second regardless of RX delay.
- **Ledger** — `airTag` (type, or a relay bucket) is charged in `pump()` to a
  pure `AirLedger`; the app shows the breakdown and logs a daily total to SD.
- **Reflex** (`proto/rules.h` + `apps/reflex.h`) — event→action rules. Frame
  events evaluate in `onRadioFrame`; timer/battery events on the app's
  `background()`. Actions route through the duty-gated send path; per-rule
  cooldowns + a self-src guard prevent runaway/loops. Rules persist to NVS.
- **Power** (`services/power` + `proto/powerpolicy`) — the plan table (CPU clock,
  brightness *percentage of the operator's setting*, screen-blank timeout, radio RX
  duty-cycling, light sleep, loop pacing) is pure and unit-tested; the service
  applies it. Blanking also skips compositing and the SPI push, so a dark screen
  costs neither backlight nor bus traffic. Light sleep is timer + DIO1 wake, gated
  by a pure predicate that vetoes on BLE, WiFi, queued TX, recent input or a
  foreign-protocol app owning the radio — and is **opt-in**, because a light sleep
  can drop the USB-Serial-JTAG debug console and the keyboard's interrupt line does
  not fire on this unit (wake is timer-driven, so the sleep quantum is also the
  worst-case key latency). Two consequences are accepted rather than solved: the
  GPS UART loses NMEA bytes while asleep (the FIFO is smaller than 60 ms of
  115200-baud traffic), which costs a sentence here and there and no fix, since
  they repeat every second; and a DIO1 edge arriving *during* sleep is consumed by
  the wake logic, so the radio line is re-checked by level (`pollIrq()`) on wake
  rather than trusting the edge-triggered ISR.
- **Watchdog interaction.** Arming the task watchdog made every long blocking call
  a reset risk, because the framework default timeout is 5 s and several legitimate
  operations exceed it. The timeout is therefore set explicitly to 20 s, the NTP
  sync feeds from inside its wait loops, and the unbounded SD format brackets
  itself with `blackbox::pause()/resume()`.
- **Blackbox** (`services/blackbox` + `proto/crashlog`) — a breadcrumb in
  `RTC_DATA_ATTR` memory (uptime, foreground app, free heap) survives panic,
  watchdog and software resets. At boot the reset reason decides whether the last
  run ended badly; if so the breadcrumb becomes a `CrashLog` entry in NVS. The
  Arduino loop task is registered with the task watchdog, so a wedged loop resets
  and is recorded rather than hanging. Three abnormal boots in the last four enter
  **safe mode**, which leaves the network-facing extras (the MQTT uplink) off.
  External resets deliberately do not count — flashing the device would otherwise
  trip it.
- **Launcher at scale** (`shell/launcher` + `proto/applist`) — forty apps outgrew a
  plain grid, so it gained type-to-filter, favourites (persisted by callsign, not
  index) and a recents view. The main grid is deliberately *not* reordered by
  recency: muscle memory is the value of a fixed grid, and favourites move only
  because the operator asked.
- **Background cadence** (`proto/bgsched` + `App::backgroundPeriodMs`) — apps
  declare how often they want a tick; period 0 (the default) means never. Forty
  virtual calls per loop was free at ten apps and stopped being free once light
  sleep made every wake cost something. Ten apps declare a period; thirty are
  skipped by a comparison.
- **Core-0 worker** (`services/worker`) — a single-slot job queue on the second
  CPU, which was entirely unused. Screenshots (65 KB of pixel conversion plus an
  SD write) now cost the loop one memcpy. Deliberately narrow: a general threading
  layer would need every service to be thread-safe; self-contained jobs need only
  the SPI mutex that already exists.
- **Neighbour-aware backoff** — peers report their duty in the Pulse TLV, which
  until now only ever reached the Fleet display. CAD asks "is the channel busy
  this instant"; `peakNeighbourDuty()` asks "is the cell saturated", and Marshal
  holds non-urgent traffic when it is.
- **Key rotation** (`Channel::setPSKEpoch`) — the key becomes a function of
  (PSK, epoch = UTC / period), so a captured key expires without any exchange.
  Off by default, since enabling it changes the derived key and the channel id.
  `open()` also accepts the previous epoch, which is what makes it survivable:
  without that grace every boundary would drop in-flight frames and lock out any
  node whose clock lags.
- **Node provisioning** (`proto/configbundle`) — a CRC-checked, tagged container
  holding meshcfg, radio profile, PSK, roster, rules and IR codes, written to SD
  by the SD screen. The node address is deliberately excluded: cloning it would
  put two identical identities on the air.
- **Warp** (`test/native/test_warp.cpp`) — a virtual clock over the eight cores
  that take an explicit `now`, running sixty simulated days in milliseconds. It
  exists because of the 49.7-day `millis()` rollover, and it found the real bug on
  first run: `MeshOverlay` compared timestamps by magnitude, so after the wrap a
  node's last-heard froze for seven weeks. `proto/mstime.h` now holds the
  wrap-safe comparisons both tables use.
- **Archive** — text captured on the hot paths into a RAM FIFO (`ctx.archive`),
  drained to `/archive.csv` from `background()` (never on the RX path); a viewer
  reads the file tail.
- **BLE companion bridge** (`shell/ble_bridge` + `apps/bt.h`) — an opt-in NimBLE
  Nordic-UART GATT peripheral. Commands from the phone arrive on the BLE host task
  and are queued to a single-slot mailbox drained on the main loop (radio access
  stays single-threaded); events are notified as newline-delimited JSON. The command
  surface mirrors much of the firmware: `tx`, `get nodes|mesh|status|roster|ir|
  meshcfg|meshopts`, `cfg` (identity/region/brightness/volume/PSK/WiFi), `pres`,
  `beacon`, `ping`, `alert`, `distress`, `countdown`, `gw`, `meshtx`, `meshcfg`,
  `nodeinfo`, `ir*`, `ntp`. The `android/` companion app (Kotlin/Compose) groups
  these into a bottom-nav (Link/Messages/Fleet/Mesh/Ops/Remote) + Config, with the
  **Mesh** tab split into Nodes / Chat / Network — the last being a full mirror of
  the on-device MeshCfg screen. Two details keep the two sides from drifting: the
  region/preset/role labels are served by the device (`meshopts`) rather than
  duplicated in Kotlin, and every `meshcfg` write echoes the whole config back, so
  the phone renders what the device *accepted* rather than what was typed (a
  rejected PSK arrives as `merr` and leaves the key untouched). Meshtastic text
  heard on the air is mirrored to the phone as `mtxt`, but only while MeshScan or
  MeshChat owns the radio.
  BLE + WiFi share the 2.4 GHz radio, so they're not run simultaneously.
- **Meshtastic interop** — observing *and* joining the foreign Meshtastic world on
  the shared 868 band. **`MeshtasticCfg` (`proto/meshtastic.h`, edited by the
  MeshCfg app, persisted in NVS) is the single source of truth** for region, modem
  preset, channel name, PSK and announced identity; every path below reads it
  rather than hardcoding the public channel. Discovered nodes feed a
  `MeshOverlay` kept apart from `NodeTable`
  (situational-awareness only — never relayed/ACKed/addressed; keyed by 32-bit
  node numbers; source-tagged `SRC_IMPORT`/`SRC_SCAN`):
  - **Import (A)** — `tools/meshpull` trims the ~3.7 MB meshmap.net feed to an SD
    CSV; the **Mesh** app parses it (comma-tolerant long names, `# generated`
    time, rows dim by last-heard) and **Radar** plots distinct markers.
  - **Config** — **MeshCfg** edits `ctx.meshCfg`. Frequency is *derived*, not
    hardcoded: a 13-entry region table (freq range + spacing + power ceiling) and a
    9-entry preset table (SF/BW/CR — bandwidth is **not** constant, which is why a
    single-bandwidth scanner is deaf to the narrowband presets) feed the firmware's
    own formula `freqStart + bw/2 + slot*bw`, with `slot = hash(name) % slots`. For
    EU_868 + a 250 kHz preset that reproduces 869.525 MHz. The header channel hash
    stays `xorHash(name) ^ xorHash(key)`. PSKs are parsed from base64 with
    Meshtastic's shorthand (1 byte: 0 = off, n = default key offset by n-1), taking
    16-byte (AES-128) or 32-byte (AES-256) keys.
  - **Scan (B, RX)** — **MeshScan** retunes the SX1262 and sweeps all nine presets,
    starting on the configured one, sets `LoRaService` receive-only (so no app airs
    our frames on their channel), and decodes raw packets via `proto/meshtastic`
    (16-byte header + AES-CTR + `protobuf_lite` → Text/Position/NodeInfo/Telemetry)
    into `SRC_SCAN` entries. A raw-RX tap (`onRawReceive`) delivers the bytes;
    `crypto/aes` does the decrypt.
  - **Scan (B, TX)** — **MeshTX** encodes a text or a Position (protobuf writer +
    AES-CTR + per-preset channel hash) and `LoRaService::transmitRaw`s it onto the
    configured channel; **MeshChat** is a full RX+TX conversation on it. All three
    encoders share one `buildFrame` helper.
  - **Identity** — `meshtasticSendNodeInfo()` broadcasts a User protobuf (id /
    long+short name / hw_model `PRIVATE_HW` / role, default `CLIENT_MUTE` since we
    never rebroadcast their traffic). Without it we appear as a bare `!xxxxxxxx`
    everywhere. MeshCfg's `a` sends one; `MeshCfg::background()` repeats it on an
    opt-in timer (off by default — each announce retunes the radio, so we go
    briefly deaf to our own channel).
  - **Uplink (C2)** — **Gateway** re-encodes every heard frame and streams it out
    the USB serial console as JSON from the RX chokepoint (background, any app
    open); `tools/lorakit` (a byte-compatible Go codec + `dissect` CLI) consumes
    it toward a self-hosted fleet map.

## Constraints & conventions

- **No PSRAM (~512 KB RAM):** fixed-capacity tables (NodeTable 32, Roster 48,
  TxQueue 12, MeshOverlay 96), no heap in the hot paths. `const` icon/data tables
  live in flash.
- **Shared SPI bus:** radio + microSD share SCK/MOSI/MISO; all transfers take
  `SpiBus::Guard` (recursive mutex). SD-heavy apps buffer in RAM and flush from
  `background()` so writes never stall the radio.
- **Keyboard:** `;` `.` `,` `/` are arrows, `` ` `` is ESC/back, `\` is the global
  distress hotkey — apps cannot receive those as characters.
- **No RTC:** timestamps/log names key off GPS-UTC (via Chronos), falling back to
  uptime before a fix.

## Testing & build

- Host: `bash test/native/run.sh` — frame codec, airtime, duty (+next-TX),
  Marshal queue, dedup, node table + geo, roster, solar, ChaCha20/channel crypto,
  the **Canon golden wire vectors** (frozen on-air hex per message type — the one
  check that catches a silent layout change, since every other test is a
  round-trip and moves with the code), the **per-sub-band band plan** and its duty
  accounting, the **MQTT 3.1.1 packet builder**,
  **AES-128 and AES-256 (FIPS-197) + CTR**, base64 (RFC 4648, both alphabets), the
  **Meshtastic frame decode** (header + AES-CTR + protobuf →
  Text/Position/NodeInfo/Telemetry) + the text/position/**nodeinfo** encoders
  round-trip, the region/preset tables and frequency derivation (EU_868 LongFast
  must land on 869.525 MHz), PSK parsing incl. an end-to-end AES-256 private
  channel, the Meshtastic overlay + CSV parser, ledger, rules, and all payload
  codecs. Pure C++, no board required.
  The Go host tools `tools/meshpull` and `tools/lorakit` have their own `go test`s.
- Device: `pio run -e cardputer-adv` builds the full firmware clean (RadioLib 6.x,
  TinyGPSPlus, M5Cardputer; ~18% RAM / ~20% flash on the StampS3). `-t upload` to
  flash + `pio device monitor`. On-air behaviour still needs the hardware; adjust
  the board id / TCXO / GPS RX-TX per your module (see README caveats).
