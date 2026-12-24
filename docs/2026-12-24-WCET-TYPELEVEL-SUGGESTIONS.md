# WCET and type-level suggestions for QOS

Kind: suggestions, no code changed. Written against QOS `main` at `dfde2a8`
(24 December 2026, 4:44 PM AEDT), which was still `origin/main` when this
page was written. QOS pins fprisc `d8fd5d31` (`fprisc.lock.json`). The
probes quoted here used an `fpr` built from fprisc `3b9ebdbb`. Nothing here
is a decision. Each item is a place where WCET bounds, type-level invariants
(refined types) or function preconditions could be applied, for Jack to
accept, change or drop.

The shared limits (where refined types may appear, record fields, public API
changes, what WCET bounds) are in fprisc's page
`docs/2026-12-24-WCET-TYPELEVEL-SUGGESTIONS.md`, in the matching fprisc pull
request.

## 1. Method

- **Read** each site on `dfde2a8`.
- **Checked** probe programs that copy the shape of a site with `fpr check`.
- **Bounded** WCET probes with `fpr wcet` and fprisc's
  `tests/wcet/manifests/rv32imac-54mhz.json`. The probe outputs were rerun for
  this page and match the survey.

Not checked:

- No QOS image was built, and nothing ran on a board.
- Whether the pinned fprisc `d8fd5d31` accepts every declaration below was
  not tested; the probes used `3b9ebdbb`.

## 2. Suggested sites

### 2.1 `programs/mods/leaseslots.fpr`, slot indexes

```
Slots = Type (Empty | Branch Slots Slots | Occupied Int String AnyActor Int).
...
after = put slots (h % 64) 32 (Occupied h (String.cat url "") client (now + 60000));
...
lookup : (slots : Slots | measure slots) -> Int -> Int -> Slots .
```

- **Today:** the slot is `h % 64` (lines 48, 130, 140 and 145). The header
  comment (lines 8-9) says "Six binary decisions index 64 slots". `lookup`
  (line 79), `putDepth` (line 87), `clear` (line 105) and `closeBranch`
  (line 148) take the index as a plain `Int`. So do `put` (line 85), which
  passes its index to `putDepth`, `putBranch` (line 97) and `sweep`
  (line 114), which passes `i` to `lookup` and `clear`. The first field of `Occupied`
  (line 20) is the handle `h`, not the slot, so it is not a slot index.
- **Suggestion:** a `Slot` refinement, 0..63, on the `index` parameter of
  those functions, including `put`, `putBranch` and `sweep`, which would
  state the header's invariant in the types. Refining only some of them
  would leave the others taking a plain `Int`.
- **Would catch:** an index outside 0..63 reaching the trie walk.
- **Probe:** `Slots = Type (Empty | Branch Slots Slots | Occupied Slot Int).`
  with `Slot` = 0..63 was accepted, and `Occupied 70 1` was refused:
  "Occupied requires (i >= 0 and i < 64, given 70)". That probe put `Slot`
  in the first field, which in QOS's `Occupied` is the handle, so it shows
  that a refined constructor field is checked, not that the first field of
  `Occupied` should be a slot.
- **Caveats:** `h % 64` is in range only if `%` gives a non-negative result
  for the handles used; that was not checked. An index computed at run time
  would get a run-time check unless the prover shows it is in range. WCET
  does not fit here, because the trie allocates.

### 2.2 `programs/mods/timer.fpr:63`, `armTicks`, for WCET

```
armTicks left = (if left < 0 then 0 else if left > armMaxMs then armMaxMs else left) * ticksPerMs.
```

- **Today:** `armTicks` clamps `left` to 0..`armMaxMs` (100000) and
  multiplies by `ticksPerMs` (10000).
- **Suggestion:** if a WCET bound for `armTicks` is wanted, give it a
  precondition that bounds `left` and consider whether the clamps are needed
  with it.
- **Probes (`fpr wcet`, copies of `armTicks`):**

| Probe | Result |
|---|---|
| as written | `conditional <= 769 cycles [if small-ints]` |
| as written, with `left` bounded to -1000000..1000000 | `conditional <= 637 cycles [if small-ints]` |
| clamps removed, `left >= 0 and left <= 100000` | `bounded <= 863 cycles` |

- **Reading:** bounding `left` while keeping the clamps still left
  `small-ints`. Only the variant without the clamps became `bounded`. So in
  these probes the clamps hid the bound from the prover. Why the clamped
  version with a bound gave a lower cycle count (637) than the unbounded one
  (769) was not investigated.
- **Caveats:** removing the clamps changes what `armTicks` does for
  out-of-range `left`, so callers would have to keep `left` in range. The
  probes are copies, not the timer module built in a QOS image.

### 2.3 `programs/mods/timer.fpr:45`, `TAfter Int`

```
TMsg = Type (TAfter Int | TPing).
```

- **Today:** `doAfter` (lines 96-98) treats `ms <= 0` as "now":
  `dl = if ms <= 0 then now else ...`.
- **Suggestion:** a refined field `ms >= 0` on `TAfter`.
- **Would catch:** a negative delay from a client, if that is meant to be a
  mistake. Today a negative delay is accepted and fires at once, so this is
  only useful if negative delays should be refused.
- **Caveats:** `TMsg` is the timer service's message type, sent by clients,
  so changing the field type is an API change for them. A delay read from a
  message at run time would need a check.

### 2.4 String scans: `programs/system.fpr:1187-1194` and `programs/mods/coreutil.fpr:39-40`

```
findByte : String -> Int -> Int -> Int .
findByte s b i0 =
  n = String.len s;
  (_, res) = Sys.loop (i0, 0 - 1) (fn (i, _) ->
    if i >= n then (False, (i, 0 - 1))
    else if String.at s i == b then (False, (i, i))
...
startsWithGo : String -> String -> Int -> (rem : Int | measure rem) -> Bool .
startsWithGo p s i rem = if rem <= 0 then True
  else if String.at p i == String.at s i then startsWithGo p s (i + 1) (rem - 1)
```

- **Today:** both read `String.at` with no index precondition on the loop.
- **Suggestion:** a checked helper with a new name, for example
  `checkedByteAt : (s : String) -> (i : Int | i >= 0 and i < len s) -> Int`,
  plus
  `i >= 0` on the loop counter and `n <= len s` on the limit.
- **Probes (`fpr check`, scan loops like these):**
  - Putting `i >= 0 and i < len s` on the loop function itself was refused
    for a caller that starts at `i = len s`: "scan requires (i >= 0 and
    i < len s, given len s), which is false here". The last call of the loop
    has `i = len`, so the bound cannot sit on the loop function.
  - The helper form with `i >= 0` and `n <= len s` checked with no run-time
    precondition checks left.
  - The same helper without `i >= 0` left 1 run-time check.
- **Caveats:** `findByte` starts at `i0`, which a caller passes; a negative
  `i0` would fail the new `i >= 0`. Callers were not traced.
  `programs/system.fpr:1175` already defines `byteAt`, which returns 0 for
  an out-of-range index and is used by `ltrim` and `rtrim` (lines 1200 and
  1203). The checked helper needs another name, because reusing `byteAt`
  would change those callers.

## 3. Sites that already use these features

- `tests/turn-admission/counter.fpr:4`: `turn` takes `state` and `delta`
  bounded to 0..255. `tests/turn-admission/run.sol:17` runs
  `fpr wcet --function=turn` on it. Rerun for this page: `turn` is
  `bounded <= 259 cycles`.
- `std/hosted.fpr:75-78`: `after` with `ms >= 0`, `every` with `ms >= 1`.
- `std/hostedtimers.fpr:20`: `open` with `limit >= 1 and limit <= 1024`.
- `std/hostedtime.fpr:14-19`: `microseconds` with `ms >= 0 and ms <= 1000`,
  and `slice` with bounded `checkMs` and `left >= 1`, with `work` and
  `alloc` bounds.
- `hal/spectre/actors/boot/wcet-leaf/`: a physical timing probe of a
  compiler-emitted RV32 builtin function on the Tang Nano.

## 4. Corrections to the survey notes

- The survey placed `TAfter Int` at `timer.fpr:44` and `armTicks` at
  `timer.fpr:64`. Line 44 is blank; `TMsg` with `TAfter Int` is on line 45,
  and `armTicks` is on line 63.
- The survey said a `Slot` refinement could go "on the `Occupied` field".
  `Occupied`'s first field is the handle `h` (it is compared with `h` in
  `access`, line 141), not the slot, so the suggestion here is for the
  `index` parameters instead.
- The survey listed `h % 64` at lines 48, 140 and 145. It is also on line 130.

## 5. Questions for Jack

1. Is the slot index in `leaseslots` worth a `Slot` refinement, given that
   indexes are computed as `h % 64`?
2. Should negative `TAfter` delays be refused, or is "fire now" intended?
3. Is a `bounded` WCET result for `armTicks` wanted enough to change its
   clamps?
