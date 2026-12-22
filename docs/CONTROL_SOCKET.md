# The control socket and ragtimectl

`ragtimectl` drives a running Ragtime from the shell: a script, a cron
job or an assistant can read the band and work the window without
screenshots or synthetic keystrokes. It is the desk with a second way
in. A phone running Raggety sits at a desktop Ragtime through the same
desk (docs/ANDROID.md, "The desk"): every method here that does
something is a desk action, done on the GUI thread as the window's own
control does it, and every answer that reads the station is picked out
of the desk's snapshot. So ragtimectl and a seated phone always agree on
what a command means, and a new desk action reaches both.

```
$ ragtimectl status
$ ragtimectl stations
$ ragtimectl send "@N0CALL GE OM, UR 599"
$ ragtimectl log 20
```

## The socket

- Off until the operator turns it on, as the seat for phones is: tick
  "Let programs on this computer drive Ragtime (ragtimectl)" in
  Settings > Station, under Phones and ragtimectl.
- A Unix domain socket, never a TCP port: nothing on the LAN can reach
  it, so nothing on the LAN can key the rig through it.
- At `$XDG_RUNTIME_DIR/ragtime.sock`, else `~/.local/state/ragtime.sock`
  (the usual place on a Mac). The folder is made if it is missing.
- Made `0600`, and each connection's peer is checked to be the same
  user (`SO_PEERCRED` on Linux, `getpeereid` on macOS and the BSDs).
- `RAGTIME_CONTROL_SOCKET` overrides the box either way: `0` keeps it
  shut, `1` opens it at the default path, and any other value opens it
  at that path.
- Unix only. On Windows Ragtime starts no socket, and Settings has no
  box for it.
- A socket left by a Ragtime that crashed is taken over. If another
  Ragtime still answers there, the second one starts without a socket
  and says why in the status line.

## The wire

JSON-RPC 2.0, framed as plugins frame it (docs/PLUGINS.md): one request
a line, in UTF-8, ended by a newline, and one answer line back, per
connection. The listener hands the request to the GUI thread and waits
up to 10 seconds for its answer. A notification (no `id`) is done and
answered with nothing. Batches aren't taken.

```
$ printf '{"jsonrpc":"2.0","id":1,"method":"desk.status"}\n' | nc -U "$XDG_RUNTIME_DIR/ragtime.sock"
{"jsonrpc":"2.0","id":1,"result":{"ready":true,"ptt":false,"busy":false,"paused":false, ... ,"rig":{"dial":7110000,"band":"40 m", ...}}}
```

An action that is done answers `"result": true`. One the desk refuses
answers an error with code `-32010` and the desk's own reason as its
message, the same words a phone shows:

```
{"jsonrpc":"2.0","id":2,"error":{"code":-32010,"message":"Sending is held: receive only"}}
```

The other errors are JSON-RPC's own: `-32700` for a line that isn't JSON
(a plain `status`, as the socket took before JSON-RPC, gets this),
`-32600` for one that isn't a request, `-32601` for a method that doesn't exist,
`-32602` for params that don't fit and `-32603` when Ragtime
doesn't answer in time.

Names are dotted snake_case, as the plugin API's are. What the station
says inside a result (the snapshot's members) keeps the snapshot's own
names, which a seated phone reads too.

## Methods

| Method | Params | Desk | Does what |
| --- | --- | --- | --- |
| `desk.status` | | snapshot | The host link (ready, transmitting, busy, the channel), Pause and 500 Hz, the ragchew, the gear (Auto, mode, speed, path S/N), and the rig: dial and band, receive only and why, SWR trip, last SWR, Auto ALC, TX level, the tuner and why it won't start |
| `desk.stations` | | snapshot | `{"stations": [...]}`: stations heard, newest first: call, status, when heard, S/N, where |
| `desk.snapshot` | | snapshot | The whole snapshot a seated phone gets, chat and files included |
| `desk.action` | `{"name", "value"}` | any | Any desk action by its own name, as a phone sends it (`{"name":"call","value":"W1AW"}`, `{"name":"leave"}`). A boolean value goes as `"true"` or `"false"` |
| `chat.send` | `{"text"}` | `broadcast` | Queues a chat line exactly as if typed in the entry line, `@CALL` addressing included |
| `net.roll_call` | | `checkin` | Request roll call (or a check-in, when a roll call can't go); queued while receive only |
| `desk.pause` | `{"on": true\|false}` | `pause` | Pause sending |
| `desk.narrow` | `{"on": true\|false}` | `narrow` | 500 Hz modes only |
| `rig.clear_trip` | | `clear-trip` | Clears an SWR trip, as the menu does but without its question: the caller is the one who checked the antenna |
| `rig.tune` | | `atu-tune` | Starts the rig's antenna tuner, as the Tune button does; refused while transmitting or tripped |
| `rig.qsy` | `{"hz": 7110000}` | `qsy` | Changes the rig's frequency, as a pick on the dial does, with a QSY sent first when Settings > Station offers one |
| `rig.auto_alc` | `{"on": true\|false}` | `auto-alc` | The Auto ALC box |
| `gear.list` | | snapshot | The gearshift, with its ladder |
| `gear.auto` | | `gear-auto` | The gearshift back to Auto |
| `gear.set` | `{"gear"}` | `gear` | Picks a gear by short name (`"E2C"`), Data2G mode or ladder number |
| `methods` | | | This list |

## ragtimectl

`ragtimectl` builds the requests from short words, so typing at it is
the same as it was before the socket spoke JSON-RPC:

| Command | Method |
| --- | --- |
| `status` | `desk.status` |
| `stations` | `desk.stations` |
| `snapshot` | `desk.snapshot` |
| `send TEXT` | `chat.send` |
| `rollcall` | `net.roll_call` |
| `pause on\|off` | `desk.pause` |
| `narrow on\|off` | `desk.narrow` |
| `clear-trip` | `rig.clear_trip` |
| `tune` | `rig.tune` |
| `qsy MHZ` | `rig.qsy`, the MHz turned into Hz (`qsy 7.110`) |
| `autoalc on\|off` | `rig.auto_alc` |
| `gear [list\|auto\|NAME\|NUMBER]` | `gear.list`, `gear.auto`, `gear.set` |
| `desk NAME [VALUE]` | `desk.action` |
| `call METHOD [JSON]` | any method, with its params as a JSON object |
| `methods` | `methods` |

`ragtimectl log [N]` is the one command the socket doesn't answer: it
reads the last N Broadcast lines from the log on disk, so it works with
Ragtime closed. It looks where Ragtime keeps it (`~/.local/share/ragtime/`,
or `~/Library/Application Support/Ragtime/` on a Mac);
`RAGTIME_BROADCAST_LOG` points it elsewhere, for a Ragtime started with
its own config file.

`ragtimectl` (in `tools/ragtimectl/`, Python 3, standard library only)
prints a short summary; `--json` prints Ragtime's answer as it came, the
whole JSON-RPC line.
Install it by putting it on your `PATH`, for example
`ln -s "$PWD/tools/ragtimectl/ragtimectl" ~/.local/bin/`.

## The control operator

The socket gives a script the same power as the keyboard, no more. The
operator who lets a script or an assistant call `chat.send`,
`net.roll_call`, `rig.qsy` or `rig.clear_trip` is still the control operator for what goes out,
and an unattended program sending chat is automatic control, which the
rules for most HF data sub-bands do not allow. A safe pattern is to let
the program read freely (`desk.status`, `desk.stations`, `ragtimectl log`)
and have a person approve each exact line before it calls `chat.send`.
`desk.pause` with `{"on": true}` is always safe to call.
