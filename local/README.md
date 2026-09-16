# local/ — never committed

Everything in this directory except this README is gitignored. **This repository is destined
to be public** (see RULE 0 in `CLAUDE.md`), so anything that came from the real installation
lives here and nowhere else.

Create `local/site.md` on your machine with whatever the work needs:

```markdown
# site notes (LOCAL ONLY)

## Network
frame hostname / IP   : ...
DHCP reservation MAC  : ...
WiFi SSID             : ...            # password goes in include/secrets.h, not here

## Image server
base URL              : ...
image source          : ...

## MQTT
broker host / port    : ...
username              : ...            # password in include/secrets.h

## Home Assistant
base URL              : ...
entity ids in use     : ...

## The panel
purchased             : ...
odometer at handover  : ...            # if the vendor firmware painted it before ours did
```

Rules of thumb:

- If a value came from a datasheet or an upstream project, it can be committed.
- If it came from *your* house, it belongs here.
- Never `git add -f` anything under `local/`.

Photographs and anything derived from one — a dithered frame dump, a screenshot of the panel
— never enter the repository at all, tracked or not. Keep them outside the working tree.

## Bringing private context to agents

Operational knowledge that must not reach GitHub can still reach Claude Code. The pattern
this project uses:

1. **`CLAUDE.local.md`** at the repo root. Claude Code loads it automatically alongside
   `CLAUDE.md`, and it is gitignored. `CLAUDE.md` is the public half of the instructions,
   `CLAUDE.local.md` the private half: which machine you are on, what is reachable from it,
   and where the operational source of truth lives.
2. **A mirror under `local/`** of the documentation worth reading offline, refreshed by a
   sync script that also lives under `local/` — so the script, not a tracked file, is what
   knows the host names.
3. **Read locally, execute remotely.** Mirror documentation, not credentials, and not scripts
   that depend on another machine's tokens and network position.

This project is worked on from more than one machine, and they differ in what they can reach —
one runs the image service and flashes the frame over WiFi, another is a plain checkout — so
`CLAUDE.local.md` differs between them by design. It is the file that tells an agent which one
it woke up on.

Nothing about this arrangement is committed except this description, which is deliberately
generic. A public reader learns the pattern and none of the contents.
