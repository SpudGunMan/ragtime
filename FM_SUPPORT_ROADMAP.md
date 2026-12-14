# Ragtime FM Channel Support Roadmap (`dev/fm_support`)

> [!IMPORTANT]
> **Temporary working document on `dev/fm_support` only.** Delete this file before merging `dev/fm_support` into `main` (per [CLAUDE.md](CLAUDE.md), *"No development-only documents: no handoffs, roadmaps, work logs or dated test reports"*). Permanent protocol and behaviour documentation belongs in [docs/DATA2G.md](docs/DATA2G.md), [docs/GEARBOX.md](docs/GEARBOX.md), [docs/PROTOCOL.md](docs/PROTOCOL.md), [docs/CONTROL_SOCKET.md](docs/CONTROL_SOCKET.md), and [README.md](README.md) in the same PRs as the code changes.

> [!NOTE]
> Grounded in [Issue #188](https://github.com/baitisj/ragtime/issues/188), `baitisj/ragtime` (`main` at `5f82b51`), and Data2G's FM implementation read at `arodland/Data2G@5bd22dd` (`v1.0.0-beta3`, 2026-12-11). Never copy Data2G code or figures into Ragtime; unit tests must use placeholder figures.

---

## 1. Ground-Truth Summary: What Data2G FM Actually Does (`5bd22dd`)

Reading `arodland/Data2G` directly surfaced several FM behaviours beyond Issue #188 that would otherwise break Ragtime silently:

| Area | Data2G HF (`PROFILE=hf`) | Data2G FM (`PROFILE=fm`, `data2g-host-fm`) | Impact on Ragtime Today |
| :--- | :--- | :--- | :--- |
| **Audio sample rate** | 8 kHz | **16 kHz** (carriers stay on 50 Hz grid) | Ear `Spectrum` supports up to 12 kHz, but `AutoSpan` stays at 4 kHz without a rig reporting FM. |
| **Bands & passbands** | `n4` (200 Hz), `n10` (500 Hz), `w` (1200 Hz), `w48` (2400 Hz), CPM FSK (500/2300 Hz) | `n10` (500 Hz, 1275–1775 Hz), `w` (1200 Hz, 925–2125 Hz), **`f55`** (2700 Hz, **450–3150 Hz**), **`f108`** (5350 Hz, **300–5650 Hz**). No `n4`, no `w48`, no CPM. | Gearshift only knows up to 2400 Hz (`Width::Hz2400`). Ear only draws HF 500/2300 Hz passbands. |
| **Bandwidth caps (`CAP_HZ` / `BW_NAME`)** | `0: 500 ("500")`, `1: 1200 ("1200")`, `2: 2400 ("2300")` | `0: 500 ("500")`, `1: 2700 ("NARROW")`, `2: 5350 ("WIDE")` | `CONNECTED src dst NARROW` / `WIDE` fails `toInt()` in [core/src/link/Data2GLink.cpp](core/src/link/Data2GLink.cpp#L482-L488). Connection bar sends `BW500`/`BW2300` instead of `NARROW` (`BW1200`) / `WIDE` (`BW2300`). |
| **Command-port BW verbs** | `BW500` (0), `BW1200` (1), `BW2300`/`BW2750` (2) | Same in `5bd22dd` (`BW1200` = NARROW, `BW2300`/`BW2750` = WIDE; standalone `NARROW`/`WIDE` verbs not yet added to `host.cpp`/`host.py`) | Ragtime can use `BW1200`/`BW2300` today and optionally probe/support `NARROW`/`WIDE` if Data2G adds them. |
| **`MODES` threshold channels** | `CHANNELS awgn mpg mpp mpd` | **`CHANNELS static flutter mobile worst`** (`codes_data/fm/mode_thresholds.json`) | **Critical bug:** `pathFromKey()` in [core/src/gearbox/Submodes.cpp](core/src/gearbox/Submodes.cpp#L39-L47) only recognizes HF keys and silently drops **all** FM thresholds from `MODES`. |
| **Speeds & SNR ceiling** | 29–8,222 bit/s; thresholds −12.5 to +18.5 dB | Up to **12,712 bit/s** (`f55-256l-r88`, +27.85 dB static) and **25,102 bit/s** (`f108-256l-r87`, +28.72 dB static / +31.89 dB mobile) | Map X-axis & speedometer cap at 10k bps; short-name letter `Z` caps at +18.75 dB so high FM modes collide and lose short names. |
| **Burst capacity** | `w48-256l-r5/8` ~8 KB/burst | `f108-256l-r87`: 472 B/cw × 64 cw ≈ **29–30 KB/burst** (more pre-compression) | Session `FileTraffic::MAX_WINDOW` in [core/include/ragtime/files/FileTraffic.h](core/include/ragtime/files/FileTraffic.h#L58) = 8192 B starves ARQ; broadcast `MAX_FRAMES_PER_BURST` in [core/include/ragtime/broadcast/Airtime.h](core/include/ragtime/broadcast/Airtime.h#L31) = 8 caps broadcasts at ~2 KB/burst. |
| **Hands (Show of Hands)** | 40 freq channels (60 Hz pitch), 10.56 s simultaneous, ±0.6 s search, capped by `BW` (8/20/40) | **64 time slots** at any BW, **0.66 s** 100 Bd 8-FSK (1200–1900 Hz), **1.5 s/slot** (`SLOT_MS`), ±0.25 s search, max PTT delay 300 ms, up to 96 s window | `HostLink::handEnded` ([core/src/link/HostLink.cpp](core/src/link/HostLink.cpp#L1210-L1255)), [core/src/broadcast/BroadcastChat.cpp](core/src/broadcast/BroadcastChat.cpp#L519-L708), and [core/src/broadcast/Seals.cpp](core/src/broadcast/Seals.cpp#L1920-L1955) hardcode 10.56 s HF timing & 8/40 channels. |
| **FM Level / Path Probe** | Not supported (`WRONG`) | `PING call [NARROW|WIDE]` → `PINGACK ...` + `PINGVERDICT call <advice>` | Currently ignored (`CommandEvent::Type::Other`); huge UX win because Auto ALC is invalid on FM. |
| **Universal front / busy sense** | Front on every burst; `--busy-sense` on | No front; `--busy-sense` off by default | `MODES` airtimes already reflect this automatically. |

---

## 2. Architecture & Phase Dependency Graph

```mermaid
flowchart TD
    FM0["FM-0: Host Profile, BW Semantics & FakeHost --fm"]
    FM1["FM-1: Gearshift, Submode Map & Short Names"]
    FM2["FM-2: Buffer Control & Broadcast Burst Packing"]
    FM3["FM-3: Rigctl Mode Awareness (PKTFM/PKTUSB/PKTLSB)"]
    FM4["FM-4: The Ear Wideband FM Passbands & Diagnostics"]
    FM5["FM-5: FM Time-Slotted Hands & FM PING Calibration"]
    FM6["FM-6: Seat/Android, ragtimectl, Prefs, Translations & Docs"]

    FM0 --> FM1
    FM0 --> FM2
    FM0 --> FM4
    FM0 --> FM5
    FM3 --> FM4
    FM1 --> FM6
    FM2 --> FM6
    FM3 --> FM6
    FM4 --> FM6
    FM5 --> FM6
```

Each phase is designed to land as **one clean, self-contained PR into `dev/fm_support`** with full `ctest` coverage and zero regressions on HF. Phases **FM-1, FM-2, FM-3, and FM-5** can proceed in parallel once **FM-0** is in place.

---

## 3. Open Design Questions & Decisions (Confirm Before Implementing Affected Phases)

| # | Phase | Question | Recommended Default | Status / Decision |
| :--- | :--- | :--- | :--- | :--- |
| **D1** | FM-0 | Data2G `5bd22dd` maps `BW1200` → `NARROW` and `BW2300` → `WIDE` (no standalone `NARROW`/`WIDE` commands yet on `host.py`/`host.cpp`). Should we ask Andrew whether standalone `NARROW`/`WIDE` verbs are planned? | Send `BW1200` / `BW2300` now when `profile == Fm` (works with Data2G today); probe or adopt `NARROW`/`WIDE` if Andrew adds them. | _Open_ |
| **D2** | FM-1 | FM thresholds reach +28.7 dB static (past HF's `Z` = +18.75 dB), and speeds reach `25k` (4-char name like `V25k`). How should FM short names map S/N → letter? | Keep HF unchanged (`A = -12.5 dB`, `1.25 dB/step`). On FM, use a wider step (`A = -10.0 dB`, `1.75 dB/step` → `Z = +33.75 dB`, or `2.0 dB/step` → `Z = +40 dB`) and verify 4-char labels (`25k`) fit [app/src/GearshiftIcon.cpp](app/src/GearshiftIcon.cpp). | _Open_ |
| **D3** | FM-2 | Should FM raise the 300 KB file size cap (`MAX_FILE_BYTES` in `SessionFiles` / `BroadcastFiles`)? | Keep 300 KB on HF; raise or make profile-dependent (e.g. 1–2 MB on FM sessions) *only* if acceptable that older 0.6.0 receivers enforce 300 KB. | _Open_ |
| **D4** | FM-3 | When picking a hot frequency that names a mode (`145.050 PKTFM narrow`), should Ragtime send `M <mode> 0` automatically on operator dial pick, or gate it behind a Settings > Rig checkbox? | Send `F <hz>` then `M <mode> 0` on explicit operator dial pick when `frequencies.txt` names a mode (matching Jeff's rule: only act when the operator picks a frequency), with a clear refusal notice if the rig lacks `PKTFM` (e.g. suggest `FM`). | _Open_ |
| **D5** | FM-5 | For FM Roll Calls, should Ragtime keep its own SHA-256 `rollCallChannel(call, round, m)` or adopt Data2G's FNV-1a+murmur3 `hand.slot(call, tag, m)` + `clean_tags`? | Adopting Data2G's `slot()` + `clean_tags` on FM avoids collisions on known rosters and aligns with Data2G's `docs/hand-burst.md`; both ends are FM-only so no HF interop break. | _Open_ |

---

## 4. Detailed Implementation Phases

### Phase FM-0: Host Profile Detection, Bandwidth Semantics & `FakeHost --fm`

**Goal:** Give Ragtime a first-class concept of HF vs FM host profile, fix command-port bandwidth commands & `CONNECTED` parsing, and build the FM test bench so every subsequent phase is verifiable headlessly.

#### Core & Link Changes
1. **Profile enum & detection** — [core/include/ragtime/link/Data2GLink.h](core/include/ragtime/link/Data2GLink.h), [core/src/link/Data2GLink.cpp](core/src/link/Data2GLink.cpp), [core/include/ragtime/link/HostLink.h](core/include/ragtime/link/HostLink.h), [core/src/link/HostLink.cpp](core/src/link/HostLink.cpp):
   - Add `enum class HostProfile { Hf, Fm };` and `HostProfile detectHostProfile(const std::vector<ModeInfo>& modes, const std::vector<std::string>& channels)`.
   - Detect `HostProfile::Fm` when any `ModeInfo` has `bandwidthHz > 2400` or name prefix `f55-`/`f108-`, **or** `CHANNELS` contains `"static"`, `"flutter"`, `"mobile"`, or `"worst"`. Default to `HostProfile::Hf` until `MODES` proves FM (and reset on disconnect).
   - Expose `HostLink::profile()`, `HostLink::isFm()`, and `HostLink::narrowMaxHz()` (`500` on HF, `2700` on FM).
2. **`CONNECTED` bandwidth parsing** — [core/src/link/Data2GLink.cpp](core/src/link/Data2GLink.cpp#L482-L488):
   - Parse `w[3]` when non-numeric: `"NARROW"` → `2700` (and store bandwidth token in `CommandEvent`), `"WIDE"` → `5350`, `"500"` → `500`, `"1200"` → `1200`, `"2300"`/`"2750"` → `2300`/`2750`.
   - Ensure session banners/tooltips format FM session widths cleanly (`NARROW` / `WIDE` / `500 Hz`).
3. **Bandwidth command mapping** — [core/src/link/HostLink.cpp](core/src/link/HostLink.cpp#L76-L87), [core/src/link/HostLink.cpp](core/src/link/HostLink.cpp#L798-L805):
   - Define `HostLink::bwCommand(bool narrow, HostProfile profile)`:
     - `Hf`: `narrow ? "BW500" : "BW2300"`
     - `Fm`: `narrow ? "BW1200" : "BW2300"` (maps to Data2G's cap 1 `NARROW` = 2700 Hz and cap 2 `WIDE` = 5350 Hz; revisit if D1 adds standalone `NARROW`/`WIDE`).
   - **Ordering subtlety on connect:** In `openTheRest()`, `BW...` is sent *before* `MODES`. Once `MODES` returns and reveals `HostProfile::Fm` while `narrow == true` (meaning Ragtime sent `BW500` during opening), automatically re-issue `BW1200` and re-query `MODES` once so an FM host isn't stranded at cap 0 (500 Hz `n10` only).
4. **Connection bar & menu relabelling** — [app/src/ConnectionBar.h](app/src/ConnectionBar.h), [app/src/ConnectionBar.cpp](app/src/ConnectionBar.cpp#L56-L58), [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L642), [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L4104), [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L4807):
   - Add `ToggleSwitch::setLabel(const wxString&)` (if absent) and `ConnectionBar::setFmProfile(bool fm)`:
     - HF: `"500 Hz"` — tooltip: *"On: data2g-host uses only 500 Hz modes (BW500). Off: any width (BW2300)"*.
     - FM: `"Narrow"` — tooltip: *"On: NARROW FM modes up to 2.7 kHz (f55, for mic/AF audio paths). Off: WIDE FM up to 5.4 kHz (f108, needs 9600/flat/IF path)"*.
   - Update Settings menu item `ID_NARROW` label dynamically (`&500 Hz only` vs `&Narrow FM only`).
   - Fix [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L4104) (`PictureDialog` `maxWidthHz`) and [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L4807) (`adoptGear` narrow cap) to use `link_.narrowMaxHz()` instead of hardcoded `500`.
5. **FM Fake Host & Bench** — [tests/FakeHost.h](tests/FakeHost.h), [tests/FakeHost.cpp](tests/FakeHost.cpp), [tests/FakeAirMain.cpp](tests/FakeAirMain.cpp):
   - Add `FakeHost::setFmProfile(bool on)` and CLI flag `ragtime_fake_air --fm`:
     - Accept `BW500`, `BW1200`, `BW2300`, `BW2750` (track `int cap_` = 0, 1, 2 instead of `bool narrow_`).
     - In FM mode, `MODES` emits placeholder `n10-*` (500 Hz), `w` (1200 Hz), `f55-*` (2700 Hz, e.g. up to 241 B/cw), and `f108-*` (5350 Hz, e.g. up to 472 B/cw, 64 cw) — using **made-up placeholder thresholds** per `CLAUDE.md`, never Data2G's copied numbers — plus `CHANNELS static flutter mobile worst` and `THRESHOLD ...` lines.
     - Emit `CONNECTED <caller> <callee> NARROW` (cap 1) / `WIDE` (cap 2) / `500` (cap 0).
     - Support `PING <call> [NARROW|WIDE]` → `PINGACK` + `PINGVERDICT` lines.

#### Verification (`FM-0`)
- Add unit tests in [tests/Data2GLinkTest.cpp](tests/Data2GLinkTest.cpp): `CONNECTED CALL1 CALL2 NARROW`, `CONNECTED CALL1 CALL2 WIDE`, `detectHostProfile()` for HF vs FM.
- Add unit tests in [tests/HostLinkTest.cpp](tests/HostLinkTest.cpp): connecting to an FM `MODES` response switches `profile()` to `Fm`, re-sends `BW1200` when `narrow == true`, and `setNarrow(true/false)` sends `BW1200` / `BW2300`.
- Add unit tests in [tests/FakeHostTest.cpp](tests/FakeHostTest.cpp): two FM `FakeHost` instances connect (`NARROW`/`WIDE`) and exchange broadcasts.
- Run: `cmake --build build -j$(nproc) && ctest --test-dir build --output-on-failure`.

---

### Phase FM-1: Gearshift, Submode Map, Paths, Short Names & Speedometer (Issue #188 #2)

**Goal:** Make the entire Gearshift (`core/gearbox` + `GearshiftDialog` + `GearshiftIcon` + `Thresholds`) natively support FM widths (`f55`, `f108`), FM channel paths (`static`/`flutter`/`mobile`/`worst`), high speeds (up to 30k+ bit/s), high S/N thresholds (up to +32 dB), and FM-appropriate S-meter handling.

#### Core Changes (`core/include/ragtime/gearbox/`, `core/src/gearbox/`)
1. **Widths** — [core/include/ragtime/gearbox/Gearbox.h](core/include/ragtime/gearbox/Gearbox.h#L22-L36), [core/src/gearbox/Gearbox.cpp](core/src/gearbox/Gearbox.cpp#L15-L37):
   - Extend `enum class Width`: `Hz200`, `Hz500`, `Hz1200`, `Hz2400`, **`Hz2700`**, **`Hz5350`**.
   - Provide profile-scoped arrays:
     - `HF_WIDTHS = {Hz200, Hz500, Hz1200, Hz2400}` (`"200 Hz"`, `"500 Hz"`, `"1.2 kHz"`, `"2.4 kHz"`)
     - `FM_WIDTHS = {Hz500, Hz1200, Hz2700, Hz5350}` (`"500 Hz"`, `"1.2 kHz"`, `"2.7 kHz"`, `"5.4 kHz"` — with tooltips naming `f55` Narrow / `f108` Wide).
   - `widthCapHz`: `Hz2700 → 2700`, `Hz5350 → 5350`.
   - Update `Gearshift::effectiveWidth()`: when `narrowOnly_` is on, cap at `Hz500` on HF and `Hz2700` on FM.
   - Update `Gearshift::setHostModes()`: detect `HostProfile` from offered modes/channels; when switching HF ↔ FM, map `width_` cleanly (e.g. `Hz2400 ↔ Hz5350`, `Hz500 ↔ Hz2700` when narrow) so the ladder is never empty.
2. **FM Channel Paths** — [core/include/ragtime/gearbox/Submodes.h](core/include/ragtime/gearbox/Submodes.h#L23-L41), [core/src/gearbox/Submodes.cpp](core/src/gearbox/Submodes.cpp#L15-L47), [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L1278-L1302), [core/src/client/StationGear.cpp](core/src/client/StationGear.cpp#L52-L80):
   - Map the 4 `Path` slots across both profiles (both have 4 ordered channels, calmest first):
     - Slot 0: HF `"awgn"` / `"Calm"` ↔ FM `"static"` / `"Static"`
     - Slot 1: HF `"mpg"` / `"Good"` ↔ FM `"flutter"` / `"Flutter"`
     - Slot 2: HF `"mpp"` / `"Poor"` ↔ FM `"mobile"` / `"Mobile"`
     - Slot 3: HF `"mpd"` / `"Disturbed"` ↔ FM `"worst"` / `"Worst"`
   - Add `pathKey(Path, HostProfile)` and `pathLabel(Path, HostProfile)`, and have `pathFromKey(key)` accept **both** HF and FM keys so `SubmodeTable::parseJson()`, `MainFrame::ModesChanged`, and `Station::hostModes()` populate all 4 FM columns from `CHANNELS static flutter mobile worst` AND from `codes_data/fm/mode_thresholds.json`.
   - Add explicit unit tests for `modulationOf()` on `f55-64l-r80`, `f108-256l-r87`, `f55-16qam-r47`, `f108-qpsk-r21`.
3. **Short Names & Speedometer Scale** — [core/include/ragtime/gearbox/Gearbox.h](core/include/ragtime/gearbox/Gearbox.h#L53-L109), [core/src/gearbox/Gearbox.cpp](core/src/gearbox/Gearbox.cpp#L67-L128):
   - **SNR letter scale:** Add profile parameter to `snrLetter(double calmDb, HostProfile)` and `shortNames(const SubmodeTable&, HostProfile)`:
     - HF: unchanged (`A = -12.5 dB`, step `1.25 dB`, `Z = +18.75 dB`).
     - FM (per Decision D2): e.g. `A = -10.0 dB`, step `1.75 dB` (`Z = +33.75 dB`, covering every `n10`/`w`/`f55`/`f108` threshold from −8.6 to +31.9 dB without clipping at `Z`).
   - **Speed shorthand:** Check `speedShorthand(25102)` → `"25k"` (4-char short name like `"V25k"`). Verify [app/src/GearshiftIcon.cpp](app/src/GearshiftIcon.cpp#L115-L175) renders 4-character labels cleanly inside the Gear button without clipping or inflating button height past Send.
   - **Speedometer dial:** Add `dialPosition(double bps, HostProfile)`:
     - HF: `16` to `10000` bit/s (ticks at 16, 80, 400, 2k, 10k).
     - FM: `100` to `30000` (or `100` to `32000`) so `n10-qpsk-r1/5` (~150 bps) sits left, `f55-64l` (~8k) sits upper-mid, and `f108-256l-r87` (25k) sits near the right instead of pegging above 10k.

#### App UI Changes (`app/src/`)
4. **`GearshiftDialog`** — [app/src/GearshiftDialog.cpp](app/src/GearshiftDialog.cpp):
   - Dynamic X-axis range based on profile (or fastest mode in `usable_`): HF `[20, 10000]` with existing ticks; FM `[100, 35000]` (or `40000`) with log ticks `{100, 200, 500, 1000, 2000, 5000, 10000, 20000, 30000}`.
   - Dynamic Y-axis S/N range: verify it spans up to +35 dB without crowding labels or overlapping the legend.
   - Update width chip labels & enable states (`widthChips_`) and path chip labels (`pathChips_`) when `HostProfile` changes.
   - **Disable QRN / "On your S-meter" / "under the needle" overlay on FM:** When `shift_.profile() == HostProfile::Fm` or the rig is in an FM mode (`ear::fmMode`), suppress the SSB S-meter axis & blue "under the needle" shading.
5. **`Thresholds.cpp`** — [app/src/Thresholds.cpp](app/src/Thresholds.cpp#L61-L73):
   - When searching a Data2G checkout (`findData2GThresholds(HostProfile)`), look in `data2g/codes_data/fm/mode_thresholds.json` for FM and `data2g/codes_data/mode_thresholds.json` for HF.
6. **`MainFrame::adoptGear()`** — [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L4800-L4835):
   - Widen width chips across `FM_WIDTHS` (up to `Hz5350`) when adopting a heard FM station's gear, and refuse `> 2700 Hz` when FM Narrow is on.

#### Verification (`FM-1`)
- Add tests in [tests/GearboxTest.cpp](tests/GearboxTest.cpp):
  - Parse FM JSON (`{"channels": ["static", "flutter", "mobile", "worst"], "modes": {...}}`), verify all 4 paths load.
  - Build FM ladders across `500`, `1200`, `2700`, `5350` Hz; verify `f55-*` and `f108-*` appear, Pareto frontier & 1.8× ratio work, and FM Narrow caps at `2700 Hz` (`f55`) while disabling `f108`.
  - Verify FM short names have zero empty/dropped names up to +32 dB and `dialPosition()` stays monotonic up to 30,000 bps.
  - Verify all existing 16 HF ladder tests remain bit-for-bit unchanged.
- Visual check under `Xvfb` against `ragtime_fake_air --fm`: open Gearshift dialog (fits 1366×768), verify dots/labels/chips/speedometer needle at `f108` speeds.

---

### Phase FM-2: High-Throughput Buffer Control & Broadcast Burst Packing (Issue #188 #3)

**Goal:** Eliminate the 8 KB session buffer bottleneck and the 8-frame broadcast burst bottleneck so Data2G FM fills full 29+ KB bursts and reaches full throughput.

#### Core Changes
1. **Dynamic Session Window in `FileTraffic`** — [core/include/ragtime/files/FileTraffic.h](core/include/ragtime/files/FileTraffic.h#L47-L71), [core/src/files/FileTraffic.cpp](core/src/files/FileTraffic.cpp#L80-L143):
   - Add `static constexpr uint64_t FM_MAX_WINDOW = 131072;` (128 KB ceiling — holds ~4 full `f108-256l-r87` bursts of ~30 KB, or 2+ bursts even with future host compression).
   - Add `FileTraffic::setOfferedModes(const std::vector<link::ModeInfo>&)` (or `setMaxBurstBytes(uint64_t)`) so `FileTraffic` knows the host's maximum burst capacity even before the first `MODE` report arrives.
   - Update `FileTraffic::window()`:
     - `burstBytes(mode_)` already computes `bytesPerCodeword * codewords` up to `OFDM_BURST_SECONDS = 12.0` (verify `f108-256l-r87` with 472 B/cw × 64 cw returns ~30,208 B; also check whether FM allows bursts slightly past 12 s up to `mode.maxCodewords` when `mode.secondsAtMax <= 16.0`).
     - **With `cuts_` (`DATA2G ON`):** `std::clamp(std::max<uint64_t>(MAX_WINDOW, 3 * activeOrMaxBurst), MAX_WINDOW, FM_MAX_WINDOW)`. On HF (`maxBurst ≈ 8 KB`), this stays ~8–24 KB; on FM `f108` (`burst ≈ 30 KB`), this keeps **~90 KB** queued (3 full bursts, headroom for compression, zero burst starvation, and instant `CLEANTXBUFFER` cut on chat/cancel).
     - **Without `cuts_` (legacy host):** `std::clamp(WINDOW_BURSTS * burst, MIN_WINDOW, std::max(MAX_WINDOW, WINDOW_BURSTS * maxBurst))` capped at `FM_MAX_WINDOW`.
   - Audit [core/src/session/SessionChat.cpp](core/src/session/SessionChat.cpp), [core/src/session/StreamLog.cpp](core/src/session/StreamLog.cpp), and [core/include/ragtime/files/SessionFiles.h](core/include/ragtime/files/SessionFiles.h#L141):
     - Ensure `StreamLog` retention and cut bookkeeping handle 64–128 KB unacknowledged cleanly without fixed small limits or quadratic scans.
     - Keep `SessionFiles::PIECE_BYTES = 4096` (tiny ~0.5% framing overhead and snappy 4 KB cut granularity, 100% compatible with existing `StreamReader` / `MAX_RECORD_PAYLOAD`).
2. **Lift Broadcast `MAX_FRAMES_PER_BURST = 8` Cap** — [core/include/ragtime/broadcast/Airtime.h](core/include/ragtime/broadcast/Airtime.h#L31-L32), [core/src/broadcast/Airtime.cpp](core/src/broadcast/Airtime.cpp#L63-L143):
   - Currently `MAX_FRAMES_PER_BURST = 8` limits every broadcast burst to at most `8 × 255 = 2,040 B` — under 7% of an `f108` burst!
   - Data2G's `kisslink.py` has **no** 8-frame cap (only `mode.maxCodewords` and `MAX_BURST_SECONDS = 12.0`).
   - Raise `MAX_FRAMES_PER_BURST` to a generous safety bound (e.g. `128`) so `codewordsFor(frameBytes, mode) <= mode.maxCodewords` and `mode.burstSeconds(frameBytes) <= MAX_BURST_SECONDS` govern burst size naturally on both HF and FM.
   - **Codeword alignment for wide codewords (`bytesPerCodeword > 258`):** When `bytesPerCodeword = 472` (`f108-256l-r87`), `255`-byte frames (`258` framed bytes) straddle codeword boundaries, whereas packing 2 frames of ~232 bytes (`235` framed bytes × 2 = `470` ≤ 472) aligns **2 frames cleanly inside every 1 codeword**, so losing 1 codeword loses exactly those 2 pieces rather than 3. Evaluate in `pieceFrameBytes()` while preserving `<= MAX_BROADCAST_FRAME = 255`.
3. **File Size Cap & Wording** — [core/include/ragtime/files/SessionFiles.h](core/include/ragtime/files/SessionFiles.h#L138), [core/src/files/SessionFiles.cpp](core/src/files/SessionFiles.cpp#L337-L340), [core/include/ragtime/broadcast/BroadcastFiles.h](core/include/ragtime/broadcast/BroadcastFiles.h#L154), [core/src/broadcast/BroadcastFiles.cpp](core/src/broadcast/BroadcastFiles.cpp#L301):
   - Update hardcoded `"over HF"` error text to be transport-neutral or profile-aware; apply Decision D3 for any higher FM file size cap.

#### Verification (`FM-2`)
- Add tests in [tests/FileTrafficTest.cpp](tests/FileTrafficTest.cpp):
  - With an FM `f108-256l-r87`-like `ModeInfo` (472 B/cw, 64 cw), verify `window()` is ≥ 60,000 bytes (≥ 2 full bursts) with and without `cuts_`.
  - Verify `CLEANTXBUFFER` cuts a 60 KB queued transfer cleanly when a chat message or cancel fires.
  - Verify HF modes (`w48-16qam-r1/2`, `fsk16r25-r1/3`) keep their existing window sizing.
- Add tests in [tests/BroadcastFilesTest.cpp](tests/BroadcastFilesTest.cpp):
  - Broadcasting a 30 KB file on an FM `f108` mode packs into 1–2 bursts (not 15+ tiny 2 KB bursts) and repairs cleanly under `--loss`.
- Bench check: run a 100 KB session file transfer over `ragtime_fake_air --fm --rate 3000` and verify `BUFFER` stays filled past 30 KB without dipping to 0 between bursts.

---

### Phase FM-3: Rig Control & `rigctl` Mode Sensitivity (`M PKTFM` / `PKTUSB` / `PKTLSB`)

**Goal:** Make Ragtime continuously aware of the radio's operating mode (`PKTFM`, `FM`, `FMN`, `PKTUSB`, `USB`, `PKTLSB`, `LSB`), support sending `M <mode>` on operator-initiated dial changes (including via `frequencies.txt`), and make every radio subsystem mode-aware.

#### Core & Rig Changes
1. **Decouple Continuous Mode Polling from Heavy Filter Polling** — [core/include/ragtime/radio/DialReader.h](core/include/ragtime/radio/DialReader.h), [core/src/radio/DialReader.cpp](core/src/radio/DialReader.cpp#L250-L315), [rig/src/HamlibRig.cpp](rig/src/HamlibRig.cpp#L1120-L1140), [app/src/RigControl.h](app/src/RigControl.h), [app/src/RigControl.cpp](app/src/RigControl.cpp):
   - **Current bug:** `+m` / `rig_get_mode` is ONLY polled when `filterWatch_` is true (Ear or Gearshift open). When closed, `rig_->filter()` is empty, breaking PSKReporter VHF/UHF FM spotting ([core/src/spot/Spotter.cpp](core/src/spot/Spotter.cpp#L89)) and hiding the rig's mode from Ragtime.
   - Poll mode (`+m` / `rig_get_mode`) continuously between bursts (e.g. every `MODE_MS = 2000–3000 ms`, and immediately after every `F` tune or `M` mode write), while keeping heavy filter reads (`PBT_IN`, `PBT_OUT`, `IF`, `MN`, `NOTCHF*`, `DSP_IF_NOTCH_W`) gated behind `filterWatch_` (Ear open).
   - Expose `std::optional<std::string> rigMode()` (and passband `rigPassbandHz()`) directly on `DialReader`, `HamlibRig`, `RigConnection`, and `RigControl`.
   - Add a canonical helper in `core/include/ragtime/radio/RigFilter.h` (or `Bands.h`):
     - `enum class RigModeKind { Unknown, Usb, Lsb, Fm, Other };`
     - Classify `USB`/`PKTUSB`/`USB-D`/`DATA-U` → `Usb`; `LSB`/`PKTLSB`/`LSB-D`/`DATA-L` → `Lsb`; `FM`/`FMN`/`PKTFM`/`PKTFMN`/`WFM`/`C4FM` → `Fm`.
     - Reuse this single classifier across `Spotter`, `AutoSpan`, `EarFilterBar`, `AutoAlc`, `Bands`, and `MainFrame`.
2. **Explicit Mode Setting (`M PKTFM` / `M PKTUSB` / `M PKTLSB`)** — [core/src/radio/DialReader.cpp](core/src/radio/DialReader.cpp#L327-L378), [rig/src/HamlibRig.cpp](rig/src/HamlibRig.cpp#L715-L735), [app/src/RigControl.cpp](app/src/RigControl.cpp):
   - Add `DialReader::setMode(const std::string& mode, int passbandHz = 0, uint64_t nowMs)`:
     - Sends `M [currVFO ]<mode> <passbandHz>` (e.g. `M PKTFM 0`, `M PKTUSB 0`, `M PKTLSB 0`), where `0` is Hamlib/rigctld's `RIG_PASSBAND_NOCHANGE`.
     - Never sent while keyed (`keyed_`).
     - Immediately reads back `+m` after `M` succeeds; records refusals (`RPRT -n`) in `modeProblem_` / `tuneProblem_`.
   - In `HamlibRig`: add `setMode(const std::string& mode, int passbandHz = RIG_PASSBAND_NOCHANGE)` using `rig_parse_mode(mode.c_str())` + `rig_set_mode(rig, RIG_VFO_CURR, rmode, passband)`.
   - **Order of operations on combined tune + mode change:** Always send `F <hz>` **first**, wait for answer, then send `M <mode> 0` **second**. Many transceivers restore the last-used mode per band when `F` crosses a band boundary (e.g. 20 m `PKTUSB` → 2 m `FM`), so sending `M` before `F` gets clobbered by the rig's band stack.
   - **Data-mode refusal handling:** Some radios lack `PKTFM` (only `FM`) or lack `PKTUSB` (only `USB`). Surface a crisp refusal message (e.g. *"rigctld refused M PKTFM 0 (RPRT -11): try FM in frequencies.txt"*).
3. **Extended `frequencies.txt` Format** — [core/include/ragtime/radio/HotFrequencies.h](core/include/ragtime/radio/HotFrequencies.h), [core/src/radio/HotFrequencies.cpp](core/src/radio/HotFrequencies.cpp):
   - Add `std::string mode;` (e.g. `"PKTFM"`, `"PKTUSB"`, `"PKTLSB"`, `"FM"`, `"USB"`, `"LSB"`, empty = leave rig mode unchanged) to `struct HotFrequency`.
   - Allow optional mode token alongside optional bandwidth token in any order after frequency:
     - `7.110 PKTUSB 500`
     - `14.110 500 PKTUSB`
     - `145.050 PKTFM narrow # 2m simplex Data2G FM`
     - `432.950 PKTFM wide # 70cm 9600/IF`
     - `14.066 wide` (existing files remain 100% valid)
   - Update `parseHotWidth()` to also accept `2700` / `2.7 kHz` → `Narrow` and `5350` / `5.35 kHz` / `5.4 kHz` → `Wide`.
   - Display mode beside frequency/width in [app/src/DialMenu.cpp](app/src/DialMenu.cpp) (`145.050 MHz  PKTFM  narrow`) and pass `mode` through `DialMenu::Rig::tune(hz, width, mode, how)` (per Decision D4).
4. **Mode-Sensitive Guards Across Radio Subsystems:**
   - **Profile / Rig-Mode Mismatch Warning** (`MainFrame.cpp` & `ConnectionBar`):
     - Show current mode on the dial button or tooltip (`145.050 MHz · PKTFM`) and warn if:
       - Connected to FM `data2g-host` while rig is in `USB`/`PKTUSB`/`LSB`/`PKTLSB`, **or**
       - Connected to HF `data2g-host` while rig is in `FM`/`PKTFM`, **or**
       - Connected to HF `data2g-host` while rig is in `LSB`/`PKTLSB` (Data2G HF expects USB so tones aren't inverted).
   - **Disable Auto ALC on FM** — [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L5430-L5515):
     - If `link_.isFm()` OR rig mode is `RigModeKind::Fm`, disable the Auto ALC checkbox, restore base `TXPOWER` if Auto ALC had moved it, and set tooltip: *"Auto ALC is for SSB; on FM, use Ping or TX level to set deviation without hitting the radio's limiter."*
   - **Mode-Aware US Data Segment Margins** — [core/include/ragtime/radio/Bands.h](core/include/ragtime/radio/Bands.h#L65), [core/src/radio/Bands.cpp](core/src/radio/Bands.cpp#L125-L182):
     - Overload `usDataRefusal(uint64_t dialHz, RigModeKind mode = RigModeKind::Usb)`:
       - `Usb`: requires `[dialHz, dialHz + 3000]` inside segment (existing behaviour; 60 m exact channel −1500 Hz).
       - `Lsb`: requires `[dialHz - 3000, dialHz]` inside segment.
       - `Fm`: requires `[dialHz - 8000, dialHz + 8000]` inside segment (covers 15–16 kHz occupied FM bandwidth, ±8 kHz around carrier), and refuses 60 m channels (USB/CW only under 47 CFR 97.303(h)).
   - **FM-Aware Dial Wheel Steps** — [app/src/DialMenu.cpp](app/src/DialMenu.cpp):
     - When in `RigModeKind::Fm` (or ≥ 50 MHz), step by **5 kHz** (Ctrl+wheel) and **25 kHz** (Shift+wheel) instead of HF's 1 kHz / 10 kHz.
   - **PSKReporter Spotting Fix** — [app/src/MainFrame.cpp](app/src/MainFrame.cpp#L5923):
     - Feed continuous `rig_->mode()` (not just Ear-open `rig_->filter()`) into `spot::sidebandOf()`, and when connected to `HostProfile::Fm` with no rig mode known on VHF/UHF, treat sideband as `Sideband::Fm` so spots aren't dropped.
   - **PTT Method on `PKTFM`** — [rig/src/HamlibRig.cpp](rig/src/HamlibRig.cpp#L1008-L1009), [app/src/SettingsDialog.cpp](app/src/SettingsDialog.cpp):
     - Verify `RIG_PTT_ON_DATA` vs `RIG_PTT_ON` with `PKTFM` and document CAT Data vs CAT Mic on FM in Settings > Rig tooltip.

#### Verification (`FM-3`)
- Add tests in [tests/RadioTest.cpp](tests/RadioTest.cpp):
  - `DialReader` polls `+m` even with `filterWatch_ == false`, without polling PBT/notch.
  - `DialReader::setFrequency()` + `setMode("PKTFM", 0)` sends `F <hz>` *before* `M PKTFM 0` (and with `currVFO` in `--vfo` mode), holds both while keyed, and surfaces `RPRT -11` refusals.
  - `Bands`: FM segment edge checks (±8 kHz) and 60 m FM refusal; LSB lower-edge check.
- Add tests in [tests/HotFrequenciesTest.cpp](tests/HotFrequenciesTest.cpp):
  - Parsing `145.050 PKTFM narrow`, `14.110 500 PKTUSB`, `7.066 PKTLSB`, `432.950 wide PKTFM # comment`, and invalid mode error reporting.
- Add tests in [tests/RigTest.cpp](tests/RigTest.cpp) / [tests/HamlibTest.cpp](tests/HamlibTest.cpp):
  - Against Hamlib dummy rig (model 1): `setMode("PKTFM")`, `setMode("PKTUSB")`, `setMode("PKTLSB")`, readback matches.
- Add tests in [tests/SpotTest.cpp](tests/SpotTest.cpp):
  - 145.050 MHz with `PKTFM` spots at exact 145,050,000 Hz (not +1500 Hz).
- Update `ragtime_fake_air --rig` fake rigctld to handle `M PKTFM 0` / `M PKTUSB 0` / `M PKTLSB 0` and add `--rig-fm` flag (starts at 145.050 MHz `PKTFM`).

---

### Phase FM-4: The Ear for FM Wideband Audio & Diagnostics (Issue #188 #4)

**Goal:** Make the Ear accurately visualize FM NARROW (`f55`, 450–3150 Hz) and FM WIDE (`f108`, 300–5650 Hz) signals, default to an 8 kHz span even without rig CAT, hide irrelevant SSB filter controls, and give FM operators useful audio diagnostics.

#### Core & App Changes
1. **FM Passband Geometry** — [core/include/ragtime/ear/Passbands.h](core/include/ragtime/ear/Passbands.h):
   - Add exact Data2G FM passbands (from `arodland/Data2G` `config.py`):
     - `DATA2G_FM_NARROW_LOW_HZ = 450.0`, `DATA2G_FM_NARROW_HIGH_HZ = 3150.0` (`f55`, 2700 Hz)
     - `DATA2G_FM_WIDE_LOW_HZ = 300.0`, `DATA2G_FM_WIDE_HIGH_HZ = 5650.0` (`f108`, 5350 Hz)
   - Add `data2gPassband(bool narrow, bool fm)` returning `{450, 3150}` for FM Narrow and `{300, 5650}` for FM Wide (keeping `{1250, 1750}` / `{350, 2650}` on HF).
2. **Span & Nyquist Handling** — [core/include/ragtime/ear/AutoSpan.h](core/include/ragtime/ear/AutoSpan.h), [core/src/ear/AutoSpan.cpp](core/src/ear/AutoSpan.cpp), [app/src/EarFrame.cpp](app/src/EarFrame.cpp):
   - Pass `bool hostFm` into `EarFrame` (from `MainFrame`, updated whenever `HostLink::profile()` changes) and into `AutoSpan::update()`.
   - When `hostFm` is true **or** `rig.mode` is FM (`FM`, `PKTFM`, `FMN`, `PKTFMN`), start Auto span at **8000 Hz** (even with no rig connected) so the full `f108` 300–5650 Hz signal is visible immediately.
   - Verify PipeWire / WASAPI / CoreAudio capture rates when following `data2g-host-fm` (16 kHz → Nyquist = 8000 Hz, fits 8 kHz span; on 48 kHz devices, 8 kHz and 12 kHz spans both work). If a sound device runs at 8 kHz while connected to an FM host, display a clear warning in `EarFrame`'s status line (*"Sound card is at 8 kHz; WIDE FM (f108) needs 16 kHz or higher"*).
3. **Scope Drawing & Noise Floor** — [app/src/EarScope.h](app/src/EarScope.h), [app/src/EarScope.cpp](app/src/EarScope.cpp#L370-L470):
   - Add `EarScope::setFm(bool fm)`.
   - On FM:
     - Draw `f108` (300–5650 Hz) as the outer band and `f55` (450–3150 Hz) as the inner band (with subtle labels `"f55 (Narrow)"` and `"f108 (Wide)"`).
     - Compute `Spectrum::quietLevel()` over the active FM passband (`data2gPassband(narrow_, fm_)`) so the waterfall colour floor tracks FM discriminator noise accurately instead of only 350–2650 Hz.
4. **Filter Bar & FM Audio Diagnostics** — [app/src/EarFilterBar.cpp](app/src/EarFilterBar.cpp#L205-L212), [app/src/EarFrame.cpp](app/src/EarFrame.cpp#L335-L380):
   - Hide/suppress SSB filter dragging, PBT/IF-shift, manual notch, and Calibrate whenever `hostFm || ear::fmMode(rig.mode)` (not only when `rig.filter` is present).
   - Leverage `EdgeFinder` on FM to show a helpful one-line **FM audio path hint** in `noiseShows_` when open-squelch/burst audio is measured:
     - Measured high edge < 4.0 kHz → *"Audio rolls off near 3.4 kHz (mic/AF path — use FM Narrow)"*
     - Measured high edge ≥ 5.7 kHz → *"Audio reaches 5.7+ kHz (flat/9600/IF path — FM Wide capable)"*
   - Avoid reporting bogus edges on muted/squelched silence (when noise floor is at digital floor < −90 dBFS, show *"Squelched / quiet"*).

#### Verification (`FM-4`)
- Add tests in [tests/EarTest.cpp](tests/EarTest.cpp):
  - `data2gPassband(true/false, true)` returns `{450, 3150}` and `{300, 5650}`.
  - `AutoSpan` selects 8000 Hz when `hostFm == true` even with `mode == std::nullopt`.
  - `Spectrum` at 16000 Hz sample rate and 8000 Hz `topHz` resolves a 5500 Hz tone cleanly in the right bin.
- Update [tools/ear/make_radio_noise.py](tools/ear/make_radio_noise.py) with an optional `--fm` mode (16 kHz / 48 kHz with 300–5650 Hz bursts) and verify via `ragtime_ear_probe --span 8000` + visual `EarFrame` check under `Xvfb`.

---

### Phase FM-5: FM Time-Slotted Hands & FM `PING` Calibration

**Goal:** Fix Roll Calls, SealRounds, and Plugin Hands so they work reliably with Data2G FM's time-slotted Hands (instead of breaking on HF's 10.56 s assumptions), and expose Data2G FM's built-in `PING` probe so operators can calibrate TX drive and NARROW/WIDE capability.

#### Part A: FM Time-Slotted Hands
1. **FM Hand Constants & Window Duration Math** — [core/include/ragtime/link/Data2GLink.h](core/include/ragtime/link/Data2GLink.h#L150-L176), [core/src/link/Data2GLink.cpp](core/src/link/Data2GLink.cpp):
   - Add FM constants matching `arodland/Data2G` `hand.py`:
     - `HAND_FM_CHANNELS = 64`
     - `HAND_FM_SECONDS = 0.66`
     - `HAND_FM_SLOT_S = 1.5`
     - `HAND_FM_SEARCH_S = 0.25`
   - Add `handWindowDurationS(HostProfile profile, int maxChannel)`:
     - HF: `HAND_SECONDS + HAND_SEARCH_S` (~11.16 s, independent of channel).
     - FM: `maxChannel * HAND_FM_SLOT_S + HAND_FM_SECONDS + HAND_FM_SEARCH_S` (e.g. `maxChannel = 15` → ~23.4 s; `maxChannel = 63` → ~95.4 s).
2. **`HostLink` FM Hand Support** — [core/src/link/HostLink.cpp](core/src/link/HostLink.cpp#L1140-L1255):
   - `HostLink::handChannels()`: return `HAND_FM_CHANNELS` (64) on FM (at any BW, matching Data2G's `channels_within`), and `handChannelsWithin(settings_.narrow ? 500 : 2400)` on HF.
   - `HostLink::handEnded()`: compute `earliest` and `latest` from `handWindowDurationS(profile_, maxChannel(w.channels))` instead of hardcoded `HAND_SECONDS = 10.56` so short FM windows aren't misclassified as `HandLost` and long FM windows don't expire early.
3. **FM Roll-Call & SealRound Sizing, Holds & Hashing** — [core/src/protocol/Hands.cpp](core/src/protocol/Hands.cpp#L237-L258), [core/src/broadcast/BroadcastChat.cpp](core/src/broadcast/BroadcastChat.cpp#L519-L708), [core/src/broadcast/BroadcastChat.cpp](core/src/broadcast/BroadcastChat.cpp#L1433-L1445), [core/src/broadcast/Seals.cpp](core/src/broadcast/Seals.cpp#L882-L895), [core/src/broadcast/Seals.cpp](core/src/broadcast/Seals.cpp#L1920-L1955):
   - **Slot count sizing on FM:** Never blindly request all 64 slots (= 96 s) for a 3-station FM net. Choose `m` from `{8, 16, 32, 64}` as `~2–3×` recent active stations (min 8 = 12 s, default 16 = 24 s), and send `channels = 0..m-1` on `HAND LISTEN`.
   - **Hold traffic for full FM round:** Both the caller and every listener/answerer MUST call `HostLink::holdForHands()` through the **end of the entire FM round** (`delay + m * HAND_FM_SLOT_S`), solving the open issue in Data2G's `docs/hand-burst.md` where an answerer in slot 2 would otherwise key over slot 3.
   - **Window timers:** Replace every hardcoded `HAND_SECONDS + HAND_SEARCH_S` in `BroadcastChat.cpp` (line 1439) and `Seals.cpp` (lines 1924, 1942) with `handWindowDurationS(link_.profile(), maxChan)`.
   - **`rollCallChannelFits()` & slot hashing:** Update `rollCallChannelFits` to include FM widths (`{8, 16, 32, 64}`), and per Decision D5 implement `fmHandSlot(call, tag, m)` (FNV-1a + murmur3 finalizer, verified against Data2G's published test vectors: `slot("W1AW", {0,1,90,255}, 32) == {26,19,5,31}` and `slot({W1AW,K2XYZ,N0CALL-7,VE3ABC}, 90, 16) == {5,15,0,7}`).
   - **Plugin Hands** — [core/src/plugin/Switchboard.cpp](core/src/plugin/Switchboard.cpp): update plugin Hand window airtime budget & hold duration to use `handWindowDurationS()`.

#### Part B: FM `PING` Level & Path Check
4. **Parse & Send Data2G FM `PING`** — [core/include/ragtime/link/Data2GLink.h](core/include/ragtime/link/Data2GLink.h#L209-L250), [core/include/ragtime/link/HostLink.h](core/include/ragtime/link/HostLink.h):
   - Parse command-port notifications:
     - `PING <from> <to> <k=v ...>` → `CommandEvent::Type::FmPingHeard`
     - `PINGACK <call> far <k=v ...> near <k=v ...>` → `CommandEvent::Type::FmPingAck`
     - `PINGVERDICT <call> <advice text...>` → `CommandEvent::Type::FmPingVerdict`
   - Add `HostLink::fmPing(const std::string& call, bool wide, uint64_t nowMs)` → sends `PING <call> WIDE` or `PING <call> NARROW`.
   - Surface in UI (only when `link_.isFm()`): add **"Check FM level (Ping)"** to a station's right-click menu (and optionally a quick button in the FM Ear / Station menu), displaying the returned `PINGACK` summary (far/near band & SNR) and every `PINGVERDICT` advice line as a note in the Broadcast tab.

#### Verification (`FM-5`)
- Add tests in [tests/RollCallTest.cpp](tests/RollCallTest.cpp) & [tests/HostLinkTest.cpp](tests/HostLinkTest.cpp):
  - FM `FakeHost` time-slotted Hand simulation (capture effect: two Hands in the same slot collide, neighbouring slots both decode; window lasts `m * 1.5 s`).
  - Verify FM RollCall with 4 stations completes cleanly without premature timeout or `HandLost`, and answerer in slot 0 holds queued chat until slot `m-1` finishes.
  - Verify FNV-1a+murmur3 vectors if Decision D5 adopts `hand.slot()`.
  - Verify `PING` / `PINGACK` / `PINGVERDICT` parsing and `HostLink::fmPing()`.

---

### Phase FM-6: Cross-Surface Parity, Prefs, Translations & Docs

**Goal:** Ensure Desktop Seat / Android Raggety, `ragtimectl`, saved preferences, translations, and project docs are completely consistent with FM support.

1. **Per-Profile Preferences** — [app/src/Prefs.h](app/src/Prefs.h), [app/src/Prefs.cpp](app/src/Prefs.cpp):
   - Persist `/Gearshift/FmNarrowOnly`, `/Gearshift/FmWidth`, `/Gearshift/FmPath` separately from HF keys so switching between `data2g-host` (HF) and `data2g-host-fm` (FM) preserves each profile's chosen settings cleanly.
2. **Desktop Seat & Android Raggety** — [core/src/client/View.cpp](core/src/client/View.cpp), [core/src/client/Station.cpp](core/src/client/Station.cpp), `android/`:
   - Add `"profile": "hf"|"fm"`, `"narrowLabel": "500 Hz"|"Narrow"`, and `"rigMode": "PKTFM"|...` to the JSON snapshot in `client::View`.
   - Emit profile-appropriate `paths` array (`static`/`flutter`/`mobile`/`worst` on FM) and accept them in `gear-path` action.
   - Update Android Compose Gearshift/Narrow controls to display `narrowLabel` and FM paths from the snapshot (preserving compatibility with older desktops where `"profile"` is absent → default `"hf"`).
3. **Control Socket & `ragtimectl`** — [app/src/MainFrameControl.cpp](app/src/MainFrameControl.cpp), [tools/ragtimectl/ragtimectl](tools/ragtimectl/ragtimectl):
   - Include `"profile"` and `"rigMode"` in `status` output.
   - Keep `ragtimectl narrow on|off` working for both HF (`500 Hz`) and FM (`Narrow`), and extend `ragtimectl qsy MHZ [MODE] [BW]` to support e.g. `ragtimectl qsy 145.050 PKTFM narrow`.
4. **QSY Display Wording** — [core/src/broadcast/BroadcastChat.cpp](core/src/broadcast/BroadcastChat.cpp#L1543):
   - Format `protocol::Status::Width::Narrow` as `"500 Hz"` on HF and `"narrow FM"` on FM (`Width::Wide` as `"wide"` / `"wide FM"`).
5. **Translations (`po/`)**:
   - Run `cmake --build build --target ragtime_po_update`.
   - Translate all new/fuzzy strings in `po/de.po`, `po/es.po`, `po/fr.po`, `po/ru.po` following the glossary in `CLAUDE.md`, and check every catalog with `msgfmt --check`.
6. **Documentation Updates (in the same PRs as the code they describe)**:
   - [docs/DATA2G.md](docs/DATA2G.md): add an **FM profile (`data2g-host-fm`)** section pinned to `arodland/Data2G@5bd22dd` covering `MODES`, `CHANNELS`, `BW_NAME`, `f55`/`f108` passbands, `PING`, and FM time-slotted Hands.
   - [docs/GEARBOX.md](docs/GEARBOX.md): document FM widths, FM paths, FM speed scale, and FM short names.
   - [docs/CONTROL_SOCKET.md](docs/CONTROL_SOCKET.md), [README.md](README.md), [CLAUDE.md](CLAUDE.md): document FM support, `frequencies.txt` mode column (`PKTFM`/`PKTUSB`/`PKTLSB`), and `ragtime_fake_air --fm`.
   - **Before merging `dev/fm_support` → `main`:** `git rm FM_SUPPORT_ROADMAP.md`.

---

## 5. End-to-End Verification Matrix for Claude

Run after every phase (and in full before merging `dev/fm_support` → `main`):

| Check | Command / Procedure | Pass Criterion |
| :--- | :--- | :--- |
| **Core + App Release Build** | `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j$(nproc)` | Zero warnings under `-Wall -Wextra -Werror`. |
| **Full Unit & Native Android Tests** | `ctest --test-dir build --output-on-failure` | 100% pass (HF + new FM tests in `Data2GLinkTest`, `HostLinkTest`, `GearboxTest`, `FileTrafficTest`, `BroadcastFilesTest`, `RadioTest`, `HotFrequenciesTest`, `RigTest`, `EarTest`, `RollCallTest`, `SpotTest`, `SeatTest`, `StationGearTest`). |
| **Widget Tests (Headless)** | `Xvfb :91 &` then `DISPLAY=:91 ctest --test-dir build -R widget --output-on-failure` | All wx widget tests pass. |
| **GCC 16 `-Werror` Check** | `python3 tools/gcc16/check.py` | Clean at both `-O2` and `-O3`. |
| **Translation Check** | `for f in po/*.po; do msgfmt --check -o /dev/null "$f"; done` | Zero errors or untranslated/fuzzy new strings. |
| **FM Bench Smoke Test** | `build/tests/ragtime_fake_air --fm --rig 4532 --rig-fm --loss 10` + `DISPLAY=:91 build/app/ragtime --config /tmp/fm.conf` | Connects as FM; bar shows `Narrow` switch & `145.050 MHz · PKTFM`; Auto ALC disabled; Gearshift plots `f55`/`f108` up to 25k+ bps on `Static`/`Flutter`/`Mobile`/`Worst`; Ear opens at 8 kHz with `f55`/`f108` passbands & no SSB filter bar; session file fills >29 KB bursts; FM Roll Call & `PING` succeed. |
| **HF Regression Bench** | `build/tests/ragtime_fake_air --rig 4532` + `DISPLAY=:91 build/app/ragtime --config /tmp/hf.conf` | Bar shows `500 Hz`; Auto ALC works; Gearshift shows HF 200/500/1.2k/2.4k & Calm/Good/Poor/Disturbed; Ear opens at 4 kHz with SSB filter drag; HF `M PKTUSB 0` tune works. |
| **Full CI Run (Before Merge to `main`)** | Manual dispatch of `.github/workflows/build.yml` on `dev/fm_support` | Ubuntu, GCC 16, Windows cross + Wine, macOS Silicon/Intel, and Android APK all green. |

---

## 6. Future FM Hand Ideas (Post-FM-5, Needs Data2G Coordination)

Jesse Forkum's `fm-hand-slots` work (merged into `arodland/Data2G@master`) solves FM capture by turning Hand channels into 1.5 s time slots (0.66 s 100 Bd 8-FSK, up to 64 slots = 96 s). To avoid birthday-paradox collisions in one shot, a net needs $m \approx 2\text{–}3N$ slots, which makes large FM roll calls long.

### 6.1 Practical Candidates for Future FM Hand Modes (Every Radio + Repeaters)

These work with **ordinary hard-limited FM radios** (1200/9600 ports, HTs) **and through FM repeaters**, and align cleanly with Ragtime's `RollCall` / `HAND LISTEN` model:

1. **Capture-Peeling (Multi-Round Short-Slot ALOHA):**
   - Data2G's FM simulator already shows that when two stations collide in one slot with ≥ 3 dB power separation, **the stronger station decodes 20/20 (100%)**. Instead of fighting capture, use it as a free power-domain separator:
   - Run a **short Round 1** (e.g. 8–12 slots, ~12–18 s — or even shorter if Data2G adds a faster ~150–250 ms FM Hand waveform for high-SNR FM). The strongest station in each colliding slot wins capture and decodes on Pass 1.
   - Net control broadcasts a compact exclusion list (short hashes / Bloom filter of stations just copied: *"you're in, hold off"*) and opens a tiny **Round 2** (e.g. 4–6 slots) for anyone missed. With the strong stations off the air, weaker stations that were buried under capture now have clean slots and decode cleanly.
   - Cuts a 20-station FM roll call from ~96 s down to ~20–25 s without needing a 64-slot blind window.
2. **Residual-Beat "Ghost Detection" Inside Decoded Slots:**
   - For two co-channel FM signals ($S_1$ stronger, $S_2$ weaker with amplitude ratio $r = A_2/A_1 < 1$, relative phase $\theta(t) = \Delta\omega\,t + \phi_2(t) - \phi_1(t)$), the exact hard-limited discriminator output is:
     $$\dot{\Psi}(t) = \omega_1 + \dot{\phi}_1(t) + \underbrace{\frac{r^2 + r\cos\theta(t)}{1 + 2r\cos\theta(t) + r^2}\,\dot{\theta}(t)}_{\epsilon(t)}$$
   - Even when Station 1 decodes cleanly with zero bit errors, subtracting its reconstructed audio $\hat{\dot{\phi}}_1(t)$ leaves $\epsilon(t)$: correlated beat tones and capture-click spikes (excess non-Gaussian MER) whenever a weaker Station 2 was buried underneath.
   - If `data2g-host-fm` reports a `ghost=1` / excess-residual flag on `HAND c ...` (or an empty slot with high carrier/beat energy), Ragtime knows *for certain* whether a hidden station collided — so it triggers Capture-Peeling Round 2 **only when ghosts are detected**, and finishes in one fast round whenever all slots are clean.

### 6.2 Mad Scientist Ideas *(Experimental / For Fun Only — Not Scheduled for Implementation)*

> [!NOTE]
> Marked clearly as **Mad Scientist** DSP/RF thought experiments — fun physics to prototype in a simulation script someday, **not** part of the `dev/fm_support` implementation phases above.

- **🧪 Post-Discriminator Subcarrier Peel (Decoding Station 2 Out of a Hard-Limited Discriminator!):**
  - Expanding the capture residual gives $\epsilon(t) = \frac{d}{dt}\!\left[r\sin\theta(t) - \frac{r^2}{2}\sin 2\theta(t) + \cdots\right]$.
  - After decoding Station 1 and subtracting $\hat{\dot{\phi}}_1(t)$, **integrate** $\epsilon(t)$ in time to undo $d/dt$ (also suppressing $f^2$ discriminator noise by −6 dB/octave): $y(t) \approx r\sin(\Delta\omega\,t + \phi_2(t) - \phi_1(t))$.
  - If $|\Delta f|$ exceeds the Hand's audio bandwidth (e.g. 2–3.5 kHz deliberate CAT micro-offset or natural 70 cm crystal offset, over a flat/9600 RX path), the sidebands don't fold over DC: Hilbert-extracting $r e^{j(\Delta\omega\,t + \phi_2 - \phi_1)}$, multiplying by $e^{+j\hat{\phi}_1(t)}$, and differentiating phase recovers **Station 2's audio even 15–20 dB under Station 1** — and the weaker $r$ is, the *more linear* the $r\sin\theta$ term becomes! *(Simplex + flat/9600 path only; won't survive a 3 kHz repeater filter.)*
- **🧪 Linear USB-IF / SDR Receiver = Zero Capture (RF-Domain SIC & Sub-Channel FDM):**
  - Capture happens in the **hard limiter**, not in RF. On radios with pre-limiter USB IF (IC-9700, TH-D75 — Data2G's M10 plan) or a cheap RTL-SDR net-control receiver, the 15–17 kHz IF is a linear sum of carriers:
    - **RF-SIC:** Decode the strongest Hand, fit $(A_1, \omega_1, \varphi_0)$ and subtract its complex RF envelope directly from IF, uncovering Station 2 even at $\Delta f = 0\text{ Hz}$ and −20 dB; repeat iteratively.
    - **Sub-Channel FM-FDM:** With CAT, 5–8 stations simultaneously key low-deviation (±400 Hz) Hands offset by ±1, ±3, ±5 kHz inside one 15 kHz FM channel → 0.66 s simultaneous roll call with zero time slots. *(Simplex only.)*
- **🧪 2-Copy Coded Slotted ALOHA (CRDSA) with Capture:**
  - Each station transmits 2 short Hands in 2 pseudo-random slots inside a small frame (~10 short slots). Capture lets strong stations win collisions while weak stations survive via their second copy; paired with linear IF, decoding a copy in slot $b$ cancels its twin out of slot $a$ in a chain reaction (>80% slot efficiency).
- **🧪 Rayleigh-Fading / Linear-PA "Capture-Flip" Fountain Hands:**
  - On mobile FM flutter (or linear all-mode rigs like IC-9700 / FT-991A slowly breathing RF envelope), the instantaneous ratio $A_2(t)/A_1(t)$ crosses 1 repeatedly during a single overlapping burst, flipping discriminator capture back and forth between stations. Splitting a Hand into tiny erasure-coded fountain fragments could theoretically recover **both** overlapping stations from the same slot — one from the peaks and one from the troughs! *(Does not apply to static saturated Class-C FM PAs.)*

