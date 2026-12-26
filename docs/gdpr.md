# GDPR settings: what an Observer forwards to MQTT

An MQTT Observer hears every packet on the air and forwards it to an MQTT broker. Much of that traffic is
personal data: who talks to whom, what people write in readable channels, where a companion is, the name
someone gave their radio. These settings let the owner choose, kind by kind, what the Observer forwards.

**Nothing changes until you change it.** With no `gdpr` setting the firmware forwards exactly what the
standard Observer does. Every setting only *withholds* something; none adds data. The one exception is a
settings file the node cannot read, see below.

**Only MQTT is affected.** The node still hears, relays and answers on the mesh exactly as before. The
settings decide what reaches the broker, never what the radio does.

## Quick start

```
set gdpr enable          # withhold every kind in the standard group
get gdpr                 # on
set gdpr.forward_public on   # ...but keep forwarding the Public channel
get gdpr                 # partial
set gdpr disable         # back to the standard Observer for the standard group
```

## How the switches work

The settings come in two groups, each with a main switch:

- **Standard group** (`gdpr`): the kinds that are personal data on their own.
- **Extra group** (`gdpr.extra`): kinds that are personal data mainly in combination, and that many
  analysis tools depend on. Opt in separately.

A main switch **sets defaults**; it is not an override:

| Command | Effect |
|---|---|
| `set gdpr enable` | every standard switch to its withholding position, once |
| `set gdpr disable` | every standard switch back to forwarding |
| `get gdpr` | `on` (all standard switches withhold), `partial` (some do), `off` (none do) |
| `set gdpr.extra enable` / `disable` | the same for the extra group |
| `get gdpr.extra` | `on`, `partial` or `off` |

After a main switch, each switch can be changed on its own. `gdpr` never touches the extra group, and
`gdpr.extra` never touches the standard group.

Each single switch is set with `set gdpr.<name> on|off` and read with `get gdpr.<name>`. A `forward_*` switch
withholds when it is **off**; `hash_names` withholds (replaces) when it is **on**; `broker_email` withholds
when it is **off**. Every setting is saved, survives a restart and applies at once, except `broker_email`: off
applies from the next broker login, on from the next new token (within a day). Packets already waiting in the
queue, and a neighbors message being collected, still go out as they were.

If `/mqtt.json` cannot be read, the node withholds every kind and refuses new settings until the file can be
read again or is removed, and the node restarts. Without the file every kind is forwarded, as on a new node.
Firmware without these settings drops them when it saves its own, so check `get gdpr` after going back to an
older version and up again.

## Standard group

| Setting | Withholds | Packet types |
|---|---|---|
| `gdpr.forward_public off` | Messages on the Public channel. Its key is published, so anyone can read them. | GRP_TXT (5), GRP_DATA (6) whose MAC verifies under the Public key |
| `gdpr.forward_hash_channels off` | Messages on the hashtag channels named in `gdpr.channels`. A hashtag channel's key is derived from its name, so anyone who knows the name can read it. | GRP_TXT, GRP_DATA verifying under a listed `#name` |
| `gdpr.forward_private_channels off` | Messages on every other channel: any channel whose key the node does not know. | GRP_TXT, GRP_DATA matched by no known key, and MeshMapper's pings |
| `gdpr.forward_positions off` | Adverts that carry a position, from **companions and sensors**. Repeaters, rooms and the observer's own advert are kept: maps and coverage tools need them, and a repeater's position is usually public on purpose. | ADVERT (4) with the location flag and node type chat or sensor |
| `gdpr.forward_direct off` | Direct messages, logins, their acknowledgements and the paths returned for them: who talks to whom, and the full public key of a companion logging in. | TXT_MSG (2), ANON_REQ (7), ACK (3), PATH (8), and a MULTIPART (10) of ACKs |
| `gdpr.forward_unknown off` | Packet types whose content is not documented, so it cannot be judged. | MULTIPART (10), reserved 12-14, RAW_CUSTOM (15) |
| `gdpr.broker_email off` | The `email` claim in the token the node logs in to the broker with (set by `mqtt.email`). The broker operator, not subscribers, sees this token. The `owner` claim stays: brokers may use it to register the node. | (login token) |

### Which channels are "hashtag" and which are "private"

A repeater has no channel table, so it recognises a channel only by trying known keys on the packet's MAC.

```
set gdpr.channels #test,#test-se    # up to 8 names, comma separated, ASCII only
get gdpr.channels
set gdpr.channels none              # clear the list; so does no value at all
```

- The `#` may be left out; each name is at most 23 characters including it; a repeated name is stored once.
- A 160-byte command line cannot hold eight names of full length; shorter names fit.
- **The list is empty by default**, so until you list names every non-Public channel counts as private.
  A channel you forget to list is treated the stricter way.
- The Public key is built in. `#wardriving` is built in too, and follows only its own extra switch, even
  if you also list it here. So is the key of MeshMapper's pings, which are withheld by that switch and by
  `gdpr.forward_private_channels off`.

## Extra group

| Setting | Withholds | Notes |
|---|---|---|
| `gdpr.extra.forward_wardriving off` | Messages on `#wardriving`, and the pings the MeshMapper app sends as channel data from version 1.5.0. Both can carry a moving person's position. | built-in keys; independent of `gdpr.channels`. `gdpr.forward_private_channels off` withholds MeshMapper's pings too. |
| `gdpr.extra.hash_names on` | The observer's own name. The `origin` field on every topic (packets, status, neighbors) becomes the first 6 bytes of the node's public key, as 12 hex characters. `get mqtt.origin` still shows the name and adds that the key prefix is published. | Names inside adverts and channel messages are signed or encrypted and cannot be rewritten; withhold those with the advert and channel switches. |
| `gdpr.extra.forward_path off` | The relay path: which repeaters a packet passed. Removed from `raw` and from the JSON `path`; `len` is corrected. | The packet `hash` is unchanged, so the record still joins other observers' copies. |
| `gdpr.extra.forward_signal off` | `SNR`, `RSSI` and `score` (score is derived from SNR). | A discovery response still holds the SNR its sender measured; `forward_discovery` withholds it. |
| `gdpr.extra.forward_companion_adverts off` | Every companion advert, with or without a position. The observer's own advert is kept. | ADVERT (4) of node type chat |
| `gdpr.extra.forward_telemetry off` | Requests and responses. Telemetry travels encrypted inside them and cannot be singled out, so all of them go. | REQ (0), RESPONSE (1); PATH (8) follows `forward_direct` |
| `gdpr.extra.forward_trace off` | Trace packets: a route someone traced, with the link quality hop by hop. | TRACE (9). A TRACE is also withheld when `forward_path` or `forward_signal` is off, because its path holds per-hop SNR and is part of its hash. |
| `gdpr.extra.forward_discovery off` | Discovery packets, which carry node keys. | CONTROL (11) |

## What a consumer sees

- **A withheld packet is simply not published.** It looks exactly like a packet this observer did not
  hear. Consumers should already treat absence as "no evidence", not as "not delivered".
- **A forwarded packet is never edited inside its payload.** Editing would break advert signatures and give
  the packet a hash no other observer reports. Only fields outside the hash are stripped: path, signal and
  the observer's name. `raw` is never published empty.
- **The status topic says what is withheld.** Once any switch is set, the retained status message gains a
  `gdpr` object with both group states and every switch in its `get` form:

```json
"gdpr": {
  "gdpr": "partial", "extra": "off",
  "forward_public": "on", "forward_hash_channels": "off", "forward_private_channels": "off",
  "forward_positions": "off", "forward_direct": "off", "forward_unknown": "off", "broker_email": "off",
  "extra.forward_wardriving": "on", "extra.hash_names": "off", "extra.forward_path": "on",
  "extra.forward_signal": "on", "extra.forward_companion_adverts": "on", "extra.forward_telemetry": "on",
  "extra.forward_trace": "on", "extra.forward_discovery": "on"
}
```

  With no switch set the object is absent, as in the standard Observer.

## What these settings do not cover

- **The observer's own position** is published by the node's own adverts, on the air and by other
  observers. Leave the position unset if it is your home.
- **The observer's own name** is also in its own adverts, which are always forwarded; `hash_names` changes only
  `origin`.
- **The neighbors topic** keeps each neighbor repeater's SNR, and the status counters (packets received, airtime)
  still count withheld packets.
- **Public keys** stay in topics, `origin_id` and neighbor lists. Changing them would break every consumer
  and the match with the node's own adverts.
- **Timestamps** keep their precision.
- **Retained messages** stay on the broker until the next one of their kind replaces them: the last status and,
  on brokers that keep it, the last neighbors message. An old name is therefore still there for a while after
  `hash_names on`, and for good if the node goes away or that topic is switched off.
- **Other observers** hear the same packets. These settings make *this* observer stop forwarding; they do
  not make the mesh private.
