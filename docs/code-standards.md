# Code standards

Binding on everyone working in this repository, human or agent. RULE 0 in `CLAUDE.md`
outranks everything here.

## Minimal by default

- Write the smallest thing that does the job. No abstraction, flag, or layer for a use
  case that does not exist yet.
- No commented-out code, ever. Git remembers it.

### Comments earn their place or they go

A comment is worth writing for exactly four reasons:

1. an edge case the code cannot show on its own,
2. something counter-intuitive, where the obvious reading is wrong,
3. a warning that something must not be changed without knowing why,
4. a constant or a pin choice whose value came from somewhere outside the file.

Everything else is bloat, and **bloat costs the same as a stale document or a dead
function**: it is one more thing a reader has to check against the code, and one more thing
that silently stops being true.

Three kinds show up again and again and are always wrong:

- **History.** "An earlier version did X", "this used to be Y", "the correction to a bug
  that…". `git log` and `git blame` hold this, and hold it accurately. A comment describing
  a bug that no longer exists describes nothing.
- **The obvious.** Anything a reader gets from the line below it. If the code says
  `_edgeRate = 0`, it does not need a sentence saying the rate is cleared.
- **Over-fitting a fix.** A paragraph justifying a change, written while making it, at the
  point where it was made. The change needs a commit message, not a monument. Ask what a
  reader who has never seen the bug needs — usually one clause, often nothing.

One line where one line does. **A file over ~20 % comment lines is explaining itself
twice**; measure it (`grep -cE '^\s*(//|/\*|\*)'`) rather than guessing, and cut rather
than justify.
- Delete dead things in the same commit that makes them dead — unused files, headers
  nothing includes, `make` targets nothing runs, obsolete instructions in docs. A future
  agent cannot tell a deliberate leftover from an oversight, and will preserve both.

## Testing

Logic that does not touch hardware is tested on the desktop, where a failure costs a
second instead of a flash cycle.

```bash
make test          # pio test -e native
```

**Write the test first.** For anything with a definable input and output — the guardian's
verdicts, the ledger's arithmetic, framebuffer packing, header validation, topic construction
— add the failing test, then the code.

The split that makes this work:

| Where | What | Tested by |
|---|---|---|
| `include/*.h` | Pure logic, no Arduino headers, header-only | `pio test -e native` |
| `src/*.cpp` | Pins, peripherals, `Serial`, `WiFi`, MQTT, the panel driver | On hardware, by looking |

`pio test` does not build `src/` for the native environment, so anything under test must
live in a header under `include/`. This is a constraint worth keeping: it forces the
hardware-independent half of the codebase to stay hardware-independent.

Some things cannot be unit tested and should not be faked: the only proof a refresh worked is
that the picture on the panel is right. Paint it and look, or ask the person in front of the
frame; a desktop test that mocks the panel proves nothing about the glass.

### The tests that are not really tests

`test_refresh_guard` pins the panel's safety envelope: the interval floor, the hold limits, the
temperature gates, the boot-loop lockout, the clock-trust rule. It is not describing the code,
it is describing what the hardware tolerates. A failure there is a claim that the panel's limits
changed, which they did not. Read `docs/epaper.md` — including "How solid are these numbers" —
before "fixing" one of them.

The same applies to the MQTT topics, unique ids and device name in `src/mqtt.cpp`: Home
Assistant is keyed on them, so they are a published interface rather than an internal choice.

## Hardware code

- Reason in **GPIO numbers**, never silkscreen labels. See the pin map in `CLAUDE.md`.
- Every pin choice and timing constant gets a one-line reason.
- For periodic work write `now - last >= interval`, never `now >= last + interval` — the
  second breaks on the `millis()` rollover. Avoid `delay()` in `loop()`.
- Waiting on the panel is the exception to non-blocking style: a refresh takes ~25 s and the
  device has nothing else to do meanwhile. Wait on `BUSY` with a timeout, never a bare loop.

## Workflow

- **Never leave the repository dirty.** Commit and push a completed set of changes before
  moving on. When a new file appears, decide immediately whether it is tracked or
  gitignored, and act — an untracked file sitting in `git status` is a decision not made.
- **`.gitignore` is the real protection.** Git refuses to stage an ignored file without
  `-f`, and every secret lives in one of three ignored paths. `make check` only catches
  what gitignore cannot: a real address or credential typed into a tracked file. CI runs
  it on every push. Keep it that small, and there is no pre-commit hook: while the
  repository is private a bad commit is still fixable, and the gate that matters is a full
  `make check` immediately before making it public.
- No git tags. Use the commit log to find a working state.

## Serial

Never run `pio device monitor` from a script, a `make` target, or an agent tool call: it
requires a TTY on stdin and orphans a process holding the port without one. Use
`make log` / `tools/serial_log.py`, which always exits and always closes the port.
