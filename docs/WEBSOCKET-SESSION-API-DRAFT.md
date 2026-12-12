# Mercury WebSocket Session API — DRAFT v0

> [!WARNING]
> **Proposal, not implemented.** Nothing in this file describes released
> behaviour. It is a design draft for discussion. Statements about existing
> code were checked against the tree (file names are given); everything else
> is a proposal and is marked as such where it is not obvious.

A way for a client to **use Mercury by name, share it with other clients, and
move session data over one connection**, without emulating a VARA modem.

The VARA-style TCP ports (8300/8301, and the KISS broadcast port 8100) stay
exactly as they are. This API is an addition for new clients. §12 says how the
two coexist.

---

## 1. Why, and what this is not

Today the WebSocket API (`docs/WEBSOCKET_API.md`) carries configuration and
status only. Anything that moves session data (`CONNECT`, bytes in and out,
`DISCONNECT`) has to use the control and data TCP ports, which serve **one
client at a time** (`docs/TNC.md`, "One client at a time"). The reported
conflicts all come from that: a second program is refused or, before 1.9.24,
took the TNC from the first (#546).

Goals:

- several clients attached at once, with **one owner** of the session and any
  number of **observers**;
- clients that say **who they are**, and a status that says **who holds
  Mercury**;
- session control and data on one connection, with **structured replies** and
  reasons instead of `OK` / `WRONG`;
- a Mercury instance that can be **found by name**, not by remembering ports;
- **no change over the air**, and **no change to what legacy clients see**.

Non-goals for v0:

- It does not make Mercury carry two sessions. One radio has one half-duplex
  channel and one ARQ session at a time.
- It does not replace the KISS broadcast port (Reticulum, hermes-broadcast).
  Broadcast *chat* is covered (§7.4); KISS stays on 8100.
- No waterfall (it stays on `/websocket`), no audio or PTT configuration (the
  existing `set_*` commands stay on `/websocket`), no encryption key or
  peer-trust management (§13).

---

## 2. Endpoint and discovery

| Item | Value |
|---|---|
| Session endpoint | `ws://<host>:10000/session` (`wss://` when `ui_protocol = wss`) |
| Existing UI endpoint | `/websocket`, unchanged |
| Discovery | `GET /mercury.json` on the UI port |
| Enabled by | `[session] enabled = true` (default `false`), and the UI server (`-G`) |

`GET /mercury.json` answers without authentication:

```json
{"name":"gateway-1","mercury":"1.9.28","session_api":0,
 "session_endpoint":"/session","session_enabled":true,"auth_required":true,
 "tnc":{"control":8300,"data":8301,"broadcast":8100}}
```

`name` is `[session] instance_name`, default the host name. A client that is
configured with a name (or a host and the name) asks `/mercury.json` for the
ports instead of hard-coding them. Several Mercury instances on one machine
each have their own UI port and their own name. Advertising by mDNS
(`_mercury._tcp`) is left for later.

---

## 3. Security

The existing UI port listens on `0.0.0.0` with no authentication
(`ws_server_opts.bind_addr = NULL`, `mercury_websocket.c`), and
the README says the ARQ control port, which can key the transmitter, is
unauthenticated by design. A session API that can `connect` and `send` must
not widen that.

- `/session` accepts a connection from a **loopback** peer without a token.
- From any other address it requires `[session] token`, sent in `hello`. With
  no token configured, a non-loopback peer is refused (`unauthorized`).
- The token is compared in constant time and never logged.
- Use `wss` off the machine. The token is otherwise sent in clear.
- Session payload goes **only to the owner** (§9). Observers get what is
  visible on the air (the `MONITOR` decoders' view), never the bytes of a
  session.

---

## 4. Message format

Text frames are JSON. Binary frames carry session data (§9).

**Requests** (client to server) are *flat*: every member is a string, number or
boolean at the top level, no nested objects or arrays. A list is a
comma-separated string. This keeps them readable by the existing flat JSON
walker (`ws_json_find_key`, `ws_json.c`). Limits: 8192 bytes per text message
(`UI_MAX_MESSAGE_SIZE`).

```json
{"op":"connect","id":"12","to":"K7EK"}
```

**Replies** carry the request's `id` as `re`:

```json
{"re":"12","ok":true}
{"re":"12","ok":false,"error":{"code":"wrong_state","message":"a session is already up"}}
```

**Events** (server to client) have `ev` and a millisecond timestamp `t`:

```json
{"ev":"session.state","t":1767700000123,"state":"connected","peer":"K7EK","bw":2300}
```

`id` is optional, up to 32 characters, and only echoed. Unknown members are
ignored; an unknown `op` gets `bad_request`. Servers may add members to replies
and events, so a client must ignore members it does not know.

---

## 5. Connecting

```json
{"op":"hello","id":"1","api":0,"client":"pat","version":"0.19.1","token":"…"}
```

| Member | Meaning |
|---|---|
| `api` | The API version the client speaks. The server answers with its own, or `unsupported` |
| `client` | A short name for the program (`[A-Za-z0-9._-]`, ≤ 32). Shown to other clients, and in logs. **Required** |
| `version` | The program's version, optional |
| `token` | Required off loopback |

Reply:

```json
{"re":"1","ok":true,"api":0,"instance":"gateway-1","mercury":"1.9.28",
 "conn":"c17","role":"observer",
 "owner":null,
 "station":{"callsign":"N0CALL","secondary":"","bw":"2300","public":false,"listen":"off"},
 "session":{"state":"idle"},
 "clients":[{"conn":"c3","kind":"tcp","client":"","addr":"127.0.0.1:43850","since":1767690000}]}
```

The reply is a full snapshot, so a client needs no second round trip. Every
connection starts as an **observer**.

---

## 6. Ownership

Exactly one **holder** may drive the TNC at a time. Holders are of three kinds:

| `kind` | Who | Today |
|---|---|---|
| `api` | a `/session` connection that claimed ownership | new |
| `tcp` | a legacy client on the control port (8300) | the one-client slot |
| `app` | the built-in GUI's chat window (`tnc_host_command`) | the in-process host slot |

Observers are not holders. They can watch, but never transmit or change
station settings.

### 6.1 `claim` and `release`

```json
{"op":"claim","id":"2"}
{"op":"claim","id":"3","takeover":true}
{"op":"release","id":"4"}
```

| Situation at `claim` | Result |
|---|---|
| Nobody holds it | `ok`; `owner.changed` to everyone |
| Another `api` or `app` holder, no session up, `takeover` true | `ok`; the previous holder becomes an observer |
| Another `api` or `app` holder, a session up, `takeover` true, `force` true | `ok`; the session is aborted first (as `ABORT`), then the claim succeeds |
| Another `api` or `app` holder, otherwise | `busy`, with `holder` (kind, client, since) |
| A `tcp` holder | `held_by_legacy`. A claim **never** takes the slot from a legacy client |

A legacy client cannot be told why it lost the TNC, and the reported
ping-pong (KG9NI, #546) came from clients taking it from each other. So the
API never takes it from one; the operator closes the legacy client first.

### 6.2 Losing the connection

A TCP control client that leaves ends its session (`ARQ_CMD_CLIENT_DISCONNECT`,
`close_ctl_client`). For an API owner a page reload or a dropped link should
not end an on-air session, so:

- When an owner's connection closes with a session up, the session is held for
  `[session] owner_grace_s` (default 30 s).
- The `claim` reply carries `resume` (an opaque key). A new connection may
  `claim` with `"resume":"<key>"` inside the grace and gets the same session.
- When the grace ends, the session closes gracefully, as `DISCONNECT`, and
  `owner.changed` says `grace_expired`.
- With no session up the claim is dropped at once.

*Proposal; the grace is new behaviour with no TNC equivalent.*

---

## 7. Commands

All commands except `hello`, `ping`, `monitor` and `claim` need the sender to
be the owner, otherwise `not_owner`. The right-hand column is the existing
control-port line the command is carried out as.

### 7.1 Station

```json
{"op":"station.set","id":"5","callsign":"N0CALL","secondary":"N0CALL-1,N0CALL-2",
 "bw":"2300","public":false}
{"op":"listen","id":"6","mode":"on"}
```

| Command | Members | As |
|---|---|---|
| `station.set` | `callsign` (≤ 14), `secondary` (≤ 4, comma list), `bw` (`500` `2300` `2750`), `public` | `MYCALL`, `BW`, `PUBLIC` |
| `listen` | `mode` `on` `off` | `LISTEN ON` / `LISTEN OFF` |

Members that are absent are left as they are. A callsign Mercury cannot send
in a `CALL` (outside `A`–`Z`, digits and `-`, or over 14 characters) is refused
at once with `invalid_callsign`, where the control port answers `OK` for some
and fails the later `CONNECT` (`docs/TNC.md`, `MYCALL`).

### 7.2 Session

```json
{"op":"connect","id":"7","to":"K7EK"}
{"op":"disconnect","id":"8"}
{"op":"abort","id":"9"}
```

| Command | Members | As |
|---|---|---|
| `connect` | `to` (≤ 15) | `CONNECT <callsign> <to>` |
| `disconnect` | none | `DISCONNECT`: delivers what is queued, then closes |
| `abort` | none | `ABORT`: ends at once |

`connect` is `ok` once the engine has accepted the call, not once it
connects; `session.state` reports the rest. A second `connect` while a call or
a session is up is `wrong_state`. A second `disconnect` while one is under way
ends the session at once, as it does on the control port.

### 7.3 Monitor

```json
{"op":"monitor","id":"10","on":true}
```

Allowed to any connection. Monitor mode runs ten decoders and costs about four
times the idle CPU (`docs/TNC.md`, `MONITOR`), so it is **counted**: it runs
while at least one connection (or a legacy `MONITOR ON`) wants it, and stops
with the last. A station that cannot afford it sets `[session] allow_monitor =
false`, and the command answers `unsupported`.

### 7.4 Broadcast chat

```json
{"op":"broadcast.send","id":"11","text":"CQ CQ de N0CALL"}
```

Owner only. Answers `too_long` with `max` when the text does not fit one frame
at the listen mode (`broadcast_message_max`). KISS clients stay on port 8100.

### 7.5 Housekeeping

`{"op":"ping","id":"…"}` answers `{"re":"…","ok":true}`. WebSocket ping and
pong work as on `/websocket`.

### 7.6 Not in v0

`cq` (`CQFRAME`), `tune`, `mode`, `retries` and the other tuning lines of
`docs/TNC.md` have no API form yet. A client that needs one uses the control
port, or asks for it here.

---

## 8. Events

Events go to every connection, unless the table says otherwise.

| `ev` | Members | When |
|---|---|---|
| `owner.changed` | `owner` (`null` or `{conn,kind,client,since}`), `previous`, `reason` | A claim, release, takeover, grace expiry, or a legacy client taking or leaving the slot. `reason`: `claimed` `released` `takeover` `disconnected` `grace_expired` `legacy_connected` `legacy_left` |
| `clients` | `clients`: list of `{conn,kind,client,role,addr,since}` | Whenever one connects or leaves, legacy TCP and app included. A legacy client has no `client` name |
| `session.state` | `state`, `peer`, `caller` (bool), `bw`, `sid` | Every change. `state`: `idle` `listening` `calling` `incoming` `connected` `closing` |
| `session.ended` | `reason`, `peer`, `bytes_tx`, `bytes_rx`, `duration_s` | Once per session. `reason`: `local_disconnect` `peer_disconnect` `abort` `timeout` `link_lost` `call_failed` `call_cancelled` `incompatible_peer` `owner_lost` |
| `tx.buffer` | `bytes` | The true count of bytes still to be acknowledged |
| `link` | `snr`, `peer_snr`, `bitrate`, `tx_mode`, `rx_mode`, `freq_offset_hz` | During a session, at most once a second |
| `channel` | `busy` (bool), `holder` (`arq` `broadcast` or empty) | Changes |
| `ptt` | `on` (bool) | Mercury keys or unkeys. With `[ptt] method = none` this is the signal a client keys the radio on, as `PTT ON` / `PTT OFF` are on the control port |
| `monitor.frame` | `mode`, `kind`, `from`, `bw`, `sid`, `snr`, `detail` | A frame the monitor decoded, when monitor mode is on. The fields are those of the control port's `MONITOR` line. The monitor does not yet see carousel data frames (`docs/TNC.md`) |
| `broadcast.rx` | `text`, `snr`, `mode` | A broadcast chat message was received |
| `notice` | `level`, `code`, `message` | Something an operator should see; see §12 |

`tx.buffer` is the true number. It does not repeat the control port's
`BUFFER 1` then `BUFFER 0` trick, which exists for BPQ32's inactivity timer
(#392); that stays in the TCP layer.

`incompatible_peer` is reported when Mercury refuses a CALL because the peer's
connect minor is not one it speaks (`docs/RELEASE-1.9.28.md`), with
`detail` naming both minors, where today it is only in the log.

---

## 9. Session data

A **binary frame** starts with one type byte.

| Byte 0 | Direction | Meaning |
|---|---|---|
| `0x01` | client to server | Bytes to send on the session |
| `0x02` | server to client | Bytes received on the session |

Up to 16 KiB after the type byte. Only the owner sends `0x01`, and only the
owner receives `0x02`. The waterfall's binary frames stay on `/websocket`
(magic `YRCM`, `docs/WEBSOCKET_API.md` §5.7) and are never sent here.

Rules, which differ from the data port on purpose:

- **TX bytes are accepted only while a call is being placed or a session is
  up** (`calling`, `incoming`, `connected`). With no session, a `0x01` frame is
  refused with an `error` event (`no_session`) and dropped. The data port
  keeps bytes written while idle for the next session and drops them in
  several cases (`docs/TNC.md`, "Data Port"), which is how bytes reached a
  later station. A client writes right after `connect` is `ok`.
- **Backpressure** is the data port's: when the 64 kB TX queue is full, the
  server stops reading the connection and TCP holds the client back. Nothing
  is dropped for lack of room.
- At the end of a session unsent bytes are dropped, and `session.ended` says
  how many were delivered.

---

## 10. Errors

`error.code` is one of:

| Code | Meaning |
|---|---|
| `bad_request` | Malformed, missing member, unknown `op` |
| `unauthorized` | No or wrong token, or a non-loopback peer with no token configured |
| `unsupported` | API version, or a feature this station has switched off |
| `not_owner` | The command needs the owner |
| `busy` | Someone holds it; `holder` says who |
| `held_by_legacy` | A legacy TCP client holds it |
| `wrong_state` | Not valid now (a call is up, no session) |
| `no_session` | Data sent with no session |
| `invalid_callsign` | The engine cannot carry that callsign |
| `too_long` | Over a size limit; `max` says the limit |
| `rejected` | The engine answered `WRONG`; `engine` repeats the line it refused |
| `rate_limited` | Too many commands |
| `internal` | A server error; it is logged |

---

## 11. Mapping to the engine

The API does not add an ARQ or modem path. It drives the same engine commands
the control port does, so a session behaves the same whichever door it was
started from.

| Existing piece | Used for |
|---|---|
| `tnc_host_command()` | Running a control-port line from inside the process, in the client slot, while no TCP client holds it |
| `tnc_host_arq_read()` | Taking the session's received bytes while the holder is not a TCP data client |
| `tnc_host_release()` | Giving the slot back |
| `broadcast_send_message()`, `broadcast_set_rx_tap()` | Broadcast chat |
| `ui_status_to_json()` fields (`busy`, `snr`, `peer_snr`, `arq_tx_mode`, …) | `channel`, `link` |

---

## 12. Coexistence with the legacy ports

### 12.1 Who wins

The legacy clients (Pat, BPQ32/LinBPQ, Winlink Express, Trimode, JNOS, vARIM)
cannot be changed, cannot show an API's messages, and some log a `WRONG`
as an error (Trimode). The rules protect them:

| A newcomer arrives while… | Legacy TCP client | API owner, idle | API owner, session up | App window |
|---|---|---|---|---|
| **Legacy TCP** (control port) | refused, as today | takes the slot; owner told (`legacy_connected`) | **refused**; the API owner keeps the session; warning names it | takes the slot, as today |
| **API `claim`** | `held_by_legacy` | `takeover` | `takeover` + `force` | `takeover` |

In short: a legacy client never loses the TNC to an API client, and never
ends an API session by connecting. It can take an idle slot.

> [!NOTE]
> **Behaviour change to decide.** Today a TCP client that connects takes the
> slot from the in-process chat window **and ends its session**
> (`host_release_tnc`; README, "Graphical Interfaces"). The table keeps that
> for the window. If the window should follow the API owner's rule, it is a
> visible change to document in the README and `docs/TNC.md`.

### 12.2 Steps to keep legacy clients working

1. **Freeze the legacy surface.** No new line, command or timing on 8300,
   8301 or 8100. No new asynchronous lines (a client that rejects an unknown
   line, as Trimode logs one, must never see one). The API is behind
   `[session] enabled = false` until it is proven.
2. **Share the slot, not the code.** Turn the `host_holds_tnc` flag into one
   slot with a *holder kind* (`tcp`, `api`, `app`) behind `host_tnc_lock`, so
   there is one place that decides. The legacy workarounds stay in the TCP
   layer only: `absorb_idle_disconnect_s` (#392), the `BUFFER 1` pulse,
   scanning-host handling, `PTT ON/OFF` lines, `IGNOREKISSDCD`.
3. **Pin today's behaviour with tests before changing anything.**
   `tests/integration/mercury_one_host_test.go` already covers the second-host
   refusal; add the rows of §12.1 as a table test, and add replayed
   transcripts of each legacy client (Pat, BPQ32/LinBPQ, JNOS, Winlink
   Express, Trimode) recorded from a real session, so a change that alters a
   legacy exchange fails CI. The integration suite already has scanning-host,
   calling-keepalive and pending-hold tests to build on; the recordings
   themselves would be new.
4. **Make contention visible.** The refusal warning in `refuse_client` names
   the API holder (`API client "mercury-chat" holds the TNC since …`), the
   status feed gets `owner`, and `docs/TNC.md`, "One client at a time", gets
   a paragraph on the API. Legacy operators read the log, so the log must say.
5. **Keep it off the air.** The API is host-side only. It must not touch the
   connect minor, frame layouts or timing, so it needs no protocol bump and
   ships in a release that talks to the same peers as the one before it.
   (1.9.25 to 1.9.28 each broke the air interface; this must not be the
   fifth.)
6. **Count shared resources.** Monitor mode is reference-counted (§7.3):
   today `host_release_tnc` and a leaving TCP client switch it off
   (`modem_set_monitor_enabled(false)`), which would blind API observers.
7. **Name port clashes.** On a bind failure on 8300/8301 say that VARA HF
   or another Mercury may hold the port, and name `-p` (`open_listener_socket`
   logs only `bind … failed`). Discovery (§2) lets API clients skip fixed ports.
8. **Roll out in stages.** One release with the API off by default and marked
   experimental; ask the reporters who found the conflicts (BPQ32 gateways,
   Trimode, Pat users) to try it beside their usual client; only then enable
   it by default for loopback.
9. **Document the matrix.** In `docs/WINLINK.md` and `docs/JNOS.md`, say which
   clients to point at which port, and what happens when an API client is
   also attached.

### 12.3 What the API does *not* fix

Two legacy programs on one Mercury (two BPQ32 ports), a hung host program,
and several modems keying one COM port remain as `docs/TNC.md` and
`docs/WINLINK.md` describe them. They are not about API clients, and need a
radio-resource owner or a change in the client.

---

## 13. Implementation notes

What the current code needs (checked against the tree):

- **A second WebSocket path.** `ws_server_opts` has a single `ws_path`
  (`"/websocket"`), the command callback has no connection handle
  (`ui_transport_command_fn(cmd, user)`), replies go from `on_ws_message`, and
  binary client frames are ignored. `/session` needs per-connection state
  (role, name, peer address), directed sends, binary input, a larger message
  limit for data frames, and its own callbacks.
- **Bind address.** The server binds `0.0.0.0` for the whole port, so
  loopback-only for `/session` has to be a per-connection check on the peer
  address, not a bind.
- **A real event source.** The TNC replies for the in-process host go nowhere
  (`drain_tnc_queue_to_ctl`; "it follows the session from the status
  instead"). `session.state`, `session.ended` and `tx.buffer` need engine
  callbacks or a state-change hook, not parsing of control-port text.
- **Per-client toggles** that a leaving TCP client resets
  (`arq_crypto_set_client_off`, monitor) need an owner each.
- **The daemon build** (`MERCURY_HOST=daemon`, `host/ui_host.c`) has no
  WebSocket server of its own; the program that links Mercury would have to
  carry `/session`, or the API would be standalone and Fyne only. Decide
  before implementing.
- **Encryption.** `CRYPTO PEER ADD|DEL` change which stations are trusted and
  are taken only from loopback or the in-process host (`tcp_interfaces.c`).
  Not in v0; if added, the same rule applies: loopback owner only.
- **Config.** A new `[session]` section: `enabled`, `instance_name`, `token`,
  `owner_grace_s`, `allow_monitor`. Add them to `mercury.ini.example` and the
  GUI's settings with the rest.

---

## 14. Open questions

1. The window's rule (§12.1 note): keep "a TCP client ends its session", or
   use the API owner's rule?
2. Should an idle legacy client yield to an API `claim` after some idle time?
   Today nothing times out an idle client except keepalive.
3. `resume` and the grace period (§6.2): worth the complexity in v0?
4. Observers: may any authenticated connection see legacy clients' addresses,
   or only loopback ones?
5. `cq`, `mode`, `tune` and `retries` (§7.6): which belong in v1?
6. A client that keys the radio itself needs `ptt` events at low latency.
   Is the event path fast enough, or does that stay a control-port job?
7. mDNS advertising of `/mercury.json` (§2).

---

## 15. Example

A new client takes an idle Mercury, calls a station, sends a message and
leaves. A legacy client is refused during the session.

```text
C→ {"op":"hello","id":"1","api":0,"client":"mercury-chat","version":"0.1"}
S→ {"re":"1","ok":true,"api":0,"instance":"gateway-1","conn":"c17","role":"observer","owner":null,…}
C→ {"op":"claim","id":"2"}
S→ {"re":"2","ok":true,"resume":"3f9a…"}
S→ {"ev":"owner.changed","owner":{"conn":"c17","kind":"api","client":"mercury-chat"},"reason":"claimed"}
C→ {"op":"station.set","id":"3","callsign":"N0CALL","bw":"2300"}
S→ {"re":"3","ok":true}
C→ {"op":"connect","id":"4","to":"K7EK"}
S→ {"re":"4","ok":true}
S→ {"ev":"session.state","state":"calling","peer":"K7EK"}
C→ [binary 0x01 "hello"]          # accepted: a call is being placed
S→ {"ev":"session.state","state":"connected","peer":"K7EK","bw":2300,"caller":true}
S→ {"ev":"tx.buffer","bytes":5}
S→ [binary 0x02 "hi"]
S→ {"ev":"tx.buffer","bytes":0}
   — a BPQ32 connects to port 8300 —
S→ {"ev":"notice","level":"warn","code":"legacy_client_refused","message":"a legacy client at 127.0.0.1:52344 was refused; you keep the TNC"}
C→ {"op":"disconnect","id":"5"}
S→ {"re":"5","ok":true}
S→ {"ev":"session.ended","reason":"local_disconnect","peer":"K7EK","bytes_tx":5,"bytes_rx":2,"duration_s":214}
S→ {"ev":"session.state","state":"listening"}
```
