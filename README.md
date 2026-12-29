# MeshCore-lou-gdpr: the lou firmware on the GDPR Observer

> **To flash a node, use the [firmware page](https://sweden-mesh.github.io/firmware/)**, not this
> repository. Pick the node type, the features and the board: it gives you one file, how to
> flash it, and the console commands to set it up.

**This is the lou firmware on [MeshCore-observer-gdpr](https://github.com/sweden-mesh/MeshCore-observer-gdpr)**, the MeshCore
Observer that lets the owner withhold personal data from MQTT: auto-reply, signed remote control over MQTT
and the mesh, signed pull OTA, auto-scope and upkeep, on top of the gdpr settings. It is kept by sweden-mesh
and is not the official MeshCore, the Observer, or the gdpr fork itself. What the gdpr settings withhold is in
[docs/gdpr.md](docs/gdpr.md).

- **Upstream:** the gdpr fork's release tags `gdpr-v*` (`gdpr-v1.19.0-2` today), never its branches and never
  agessaman directly.
  `.github/workflows/upstream.yml` turns a newer one into a branch and a pull request; it never
  merges or releases.
- **Images:** one `asarrc` image per board, 36 ESP32 Observer repeater boards, each feature
  off until a setting switches it on. An image names itself in the file and in `ver`:
  `<board>-<mcu>-v<MeshCore version>-lou-<nn>-<features>-<hash>`.
- **Update channel:** an image built here takes signed updates over Wi-Fi from this
  repository's releases only: `https://github.com/sweden-mesh/MeshCore-lou-gdpr/releases/latest/download` (`ota branch prod`) and
  the release tagged `beta` (`ota branch beta`). `get ota` shows the channel. A build without
  the release key's public half (`OTA_RELEASE_PUBKEY`) refuses every update. [ota.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/ota.md)
  has the details.
- **Releases:** in [this repository's releases](https://github.com/sweden-mesh/MeshCore-lou-gdpr/releases), from lou-24. The first
  time, flash by USB: a node does not change to this lineage by an update over Wi-Fi. This repository never publishes to the gdpr fork's own OTA channel: the gdpr fork's
  release and upload workflows are removed here. A node on the gdpr fork's own images stays on that fork's
  channel.

What the features do:

- **Auto-reply** ([autoreply.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/autoreply.md)): the repeater answers `test` on
  `#test-<region>`, where the region is its `region home` (for example `#test-se-jkp`), so
  anyone can see which repeaters hear them. Replies wait 10 to 120 seconds in a slot of their
  own so they don't collide, and are rate limited. It also answers on the national `#test-se`
  (`set autoreply.national auto|off|<region>`) and, on an Observer node, on the legacy
  `#test-<iata>`.
- **Remote control** ([mqtt-control.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md)): console commands sent over
  MQTT or over the mesh, signed with the owner's Ed25519 key and checked on the node. The key is
  set by cable, once over the admin login for a node without one, and replaced with `rekey`.
  Identity, radio and destructive commands are refused. On stock boards remote control works
  over the mesh only. Sent with [mccontrol](https://mccontrol.meshcoresverige.se). From lou-20
  the settings are `cmd` (`set cmd on`); the `mqtt.cmd` names of lou-18 are gone. From lou-21
  the node speaks one scheme, mcc3, and the old topics and requests are gone:
  [upgrading to lou-21](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#upgrading-to-lou-21). Also from lou-20:
  - [The relay](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#relaying-one-nodes-mqtt-for-another-nodes-command-lou-20): an Observer node
    sends its owner's commands over the air to the owner's nodes without Wi-Fi and returns the
    answers, one at a time, on a fixed airtime and flood budget. `set relay any|own|off`; from
    lou-21 `any`, the default, serves other owners too, within caps.
  - [Over the mesh](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#over-the-mesh-when-wi-fi-or-the-broker-is-down-lou-19): an Observer node
    takes the same signed commands from a companion radio when its broker is down.
    `set cmd.mesh off|on|auto`.
  - [The alive message](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#mcc3-keyed-by-the-node-sealed-to-its-owner-lou-20): an Observer node
    announces itself, sealed to its owner, so the tools find it. `set alive.interval <5-1440>`
    (minutes).
  - [`time <epoch>`](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#mending-a-clock-remotely-time-epoch) mends a clock that fell
    behind, over the mesh only; [`get sensors`](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#what-may-be-sent) reads the node's sensors;
    [`set cmd.debug on|off`](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md#joining-the-log-lines) prints the plane's decisions on the
    serial console.
- **Signed OTA** ([ota.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/ota.md)): every Observer image. `ota update` fetches the
  latest release over Wi-Fi and installs it only if the signature checks out. The stock
  flavours have none.
- **Auto-scope** (`as`, from lou-22; [auto-scope-guide.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/auto-scope-guide.md)): the repeater
  declares the region companions should use (`region client-default <name>`), answers their
  requests and sends a short beacon every 10 minutes (`region beacon <minutes>`), so a companion
  with auto-scope learns its region, also on the move. Off until a region is declared.

Not here: the gdpr Observer without the lou features is [MeshCore-observer-gdpr](https://github.com/sweden-mesh/MeshCore-observer-gdpr);
the lou firmware on the standard Observer is [MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer).

## The lou repositories

| repository | what it is | built on |
|---|---|---|
| [MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core) | repeaters without Wi-Fi and the companions; no pull OTA | [MeshCore](https://github.com/meshcore-dev/MeshCore)'s `repeater-v*` tags |
| [MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) | the Observer repeaters, with signed pull OTA | [agessaman's Observer](https://github.com/agessaman/MeshCore), `observer-firmware` |
| [MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr) | the same on the GDPR Observer, which can withhold personal data from MQTT | [MeshCore-observer-gdpr](https://github.com/sweden-mesh/MeshCore-observer-gdpr)'s `gdpr-v*` tags |
| [lou-lib](https://github.com/sweden-mesh/lou-lib) | the shared code, host suites, tools and docs, pinned by tag in each base | nothing |

The lou docs are in lou-lib: [the index](https://github.com/sweden-mesh/lou-lib/blob/main/docs/README.md), with the lineages, what each feature
does, [setting up a repeater](https://github.com/sweden-mesh/lou-lib/blob/main/docs/quick-check-guide.md), [remote control](https://github.com/sweden-mesh/lou-lib/blob/main/docs/mqtt-control.md),
[OTA and the channels](https://github.com/sweden-mesh/lou-lib/blob/main/docs/ota.md), and [how the images are built](https://github.com/sweden-mesh/lou-lib/blob/main/docs/fork.md).

## Building

You need [PlatformIO](https://docs.platformio.org) and bash. The shared code comes from
[lou-lib](https://github.com/sweden-mesh/lou-lib) at the tag `platformio.ini` pins (`[lou] lib = ...#<tag>`); PlatformIO
fetches it.

```sh
git clone https://github.com/sweden-mesh/MeshCore-lou-gdpr.git
cd MeshCore-lou-gdpr
tools/lou-tool.sh build-matrix.sh -n                                   # what this base builds, nothing built
tools/lou-tool.sh build-matrix.sh -c asarrc -b Heltec_v3_repeater_observer_mqtt -r lou-24   # one image, in .pio/matrix/
```

`build-matrix.sh` gives each board its feature switches and calls `build.sh`; if you call
`build.sh` yourself, use `bash build.sh`, never `sh build.sh`.

To build against a local lou-lib checkout next to this one, for work on both, create
`platformio.local.ini` (git-ignored):

```ini
[lou]
lib = symlink://../lou-lib
```

`tools/lou-tests.sh` and `tools/lou-tool.sh` then use that checkout too. Delete the file to go
back to the pinned tag. [fork.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/fork.md) has the combinations and the CI matrix.

## Testing

```sh
tools/lou-tests.sh      # copies lou-lib's host suites and test data into test/ (git-ignored)
pio test -e native -e native_ota_channel -e native_kiss_modem -e native_jwt_helper -e native_mqtt_gdpr -e native_v2 -e native_ar -e native_rc -e native_arrc
```

This is the list CI runs (`.github/workflows/run-unit-tests.yml`). Every pull request into
`main` and push to it also compiles each combination on one ESP32 and one nRF52 board
(`fork-pr.yml`); the full matrix is `fork-matrix.yml`, started by hand. Read
[fork-contributing.md](https://github.com/sweden-mesh/lou-lib/blob/main/docs/fork-contributing.md) before changing anything; a change to shared
code is made in lou-lib, not here.

## Files changed over gdpr-v1.19.0-2

The lou hooks, the same per-base files as MeshCore-lou-observer. `git diff gdpr-v1.19.0-2..main --stat`
touches only these. A = added, M = changed, D = removed.

- D `.github/workflows/build-companion-firmwares.yml`
- D `.github/workflows/build-observer-firmwares-beta.yml`
- D `.github/workflows/build-observer-firmwares.yml`
- D `.github/workflows/build-repeater-firmwares.yml`
- D `.github/workflows/build-room-server-firmwares.yml`
- D `.github/workflows/firmware-builder.yml`
- A `.github/workflows/firmware-page.yml`
- A `.github/workflows/fork-files.yml`
- A `.github/workflows/fork-matrix.yml`
- A `.github/workflows/fork-pr.yml`
- D `.github/workflows/github-pages.yml`
- M `.github/workflows/run-unit-tests.yml`
- D `.github/workflows/stale-bot.yml`
- D `.github/workflows/sync-flasher-content.yml`
- A `.github/workflows/upstream.yml`
- M `.gitignore`
- D `.meshlog-review`
- M `build.sh`
- M `CONTRIBUTING.md`
- M `docs/cli_commands.md`
- M `docs/faq.md`
- M `docs/kiss_modem_protocol.md`
- A `docs/radio_presets.md`
- M `examples/companion_radio/MyMesh.cpp`
- A `examples/simple_repeater/AutoReply.cpp`
- A `examples/simple_repeater/AutoReply.h`
- A `examples/simple_repeater/AutoReplyHooks.cpp`
- A `examples/simple_repeater/AutoScopeHooks.cpp`
- A `examples/simple_repeater/FilterHooks.cpp`
- A `examples/simple_repeater/Fork.cpp`
- A `examples/simple_repeater/Fork.h`
- A `examples/simple_repeater/ForkOta.cpp`
- A `examples/simple_repeater/GetConfigHooks.cpp`
- M `examples/simple_repeater/main.cpp`
- A `examples/simple_repeater/MeshAliveHooks.cpp`
- A `examples/simple_repeater/MqttCommandHooks.cpp`
- A `examples/simple_repeater/MqttControl.cpp`
- A `examples/simple_repeater/MqttControl.h`
- A `examples/simple_repeater/MqttRelayHooks.cpp`
- M `examples/simple_repeater/MyMesh.cpp`
- M `examples/simple_repeater/MyMesh.h`
- A `examples/simple_repeater/UpkeepHooks.cpp`
- M `examples/simple_room_server/main.cpp`
- M `examples/simple_room_server/MyMesh.cpp`
- M `examples/simple_room_server/MyMesh.h`
- A `include/ForkFeatures.h`
- M `lib/PsychicMqttClient/src/PsychicMqttClient.cpp`
- M `lib/PsychicMqttClient/src/PsychicMqttClient.h`
- M `MQTT_IMPLEMENTATION.md`
- M `platformio.ini`
- M `README.md`
- A `scripts/boards-core.txt`
- A `scripts/fork-check.sh`
- A `scripts/fork-files.txt`
- A `scripts/fork-sync.sh`
- M `scripts/generate_cert_bundle.py`
- M `scripts/tests/test_build_reduced_tls.py`
- A `scripts/tests/test_ota_channel_gdpr.py`
- D `scripts/verify_ota_channel.py`
- M `src/Dispatcher.h`
- M `src/helpers/ArduinoHelpers.h`
- M `src/helpers/AutoDiscoverRTCClock.cpp`
- M `src/helpers/bridges/MQTTBridge.cpp`
- M `src/helpers/bridges/MQTTBridge.h`
- M `src/helpers/bridges/MQTTErrorLabels.h`
- M `src/helpers/CommonCLI.cpp`
- M `src/helpers/CommonCLI.h`
- M `src/helpers/ESP32Board.cpp`
- M `src/helpers/ESP32Board.h`
- M `src/helpers/ESP32ManifestOTA.cpp`
- D `src/helpers/MQTTConnectionPolicy.h`
- A `src/helpers/MqttControlSlotRepair.h`
- M `src/helpers/MQTTDefaults.h`
- M `src/helpers/MQTTGdprSettings.h`
- D `src/helpers/MQTTObserverValidation.h`
- D `src/helpers/MQTTPacketFilter.h`
- M `src/helpers/MQTTPrefsCodec.h`
- M `src/helpers/MQTTPresets.h`
- D `src/helpers/MQTTReplyFormat.h`
- M `src/helpers/MQTTTopicRouter.h`
- M `src/helpers/NetworkLink.cpp`
- M `src/helpers/NetworkLink.h`
- M `src/helpers/NetworkPolicy.h`
- M `src/helpers/NtpClockSync.h`
- M `src/helpers/NtpDiagPolicy.h`
- A `src/helpers/NtpServerStep.h`
- M `src/helpers/ObserverCLI.cpp`
- M `src/helpers/OtaChannel.h`
- M `src/helpers/OtaCheckPolicy.h`
- A `src/helpers/OtaDownloadRetry.h`
- M `src/helpers/RegionMap.cpp`
- M `src/helpers/RegionMap.h`
- A `src/helpers/RtcBackup.h`
- M `src/helpers/ui/server/UITask.h`
- M `src/helpers/ui/ST7735Display.cpp`
- A `src/helpers/WifiPromptReconnectPolicy.h`
- M `src/Mesh.cpp`
- M `src/MeshCore.h`
- A `test/data/build-matrix-companion.txt`
- A `test/data/build-matrix-core.txt`
- A `test/data/build-matrix-observer.txt`
- M `test/mocks/Arduino.h`
- M `test/README.md`
- A `test/test_monotonic_millis/test_monotonic_millis.cpp`
- M `test/test_mqtt_connection_policy/test_mqtt_connection_policy.cpp`
- M `test/test_mqtt_error_labels/test_mqtt_error_labels.cpp`
- M `test/test_mqtt_payload_builder/test_mqtt_payload_builder.cpp`
- M `test/test_mqtt_prefs_serializer/test_mqtt_prefs_serializer.cpp`
- M `test/test_mqtt_presets/test_mqtt_presets.cpp`
- M `test/test_network_policy/test_network_policy.cpp`
- A `test/test_ntp_server_step/test_ntp_server_step.cpp`
- M `test/test_observer_validation/test_observer_validation.cpp`
- M `test/test_ota_check_policy/test_ota_check_policy.cpp`
- A `test/test_ota_download_retry/test_ota_download_retry.cpp`
- A `test/test_rtc_backup/test_rtc_backup.cpp`
- A `tools/lou-tests.sh`
- A `tools/lou-tool.sh`
- M `variants/lilygo_tlora_v2_1/target.cpp`

Removed workflows: the gdpr fork's release builders (`build-observer-firmwares.yml`,
`build-observer-firmwares-beta.yml`), its flasher sync (`sync-flasher-content.yml`), and upstream's release
builders (`firmware-builder.yml` and its three callers), so that no workflow here can release or upload.
`src/helpers/MQTTConnectionPolicy.h` is lou-lib's: the gdpr fork's Wi-Fi reconnect additions to it are in
`src/helpers/WifiPromptReconnectPolicy.h` until lou-lib takes them. `NtpClockSync.h` calls lou-lib's
`chooseFallbackClock` with the never-set check off (as the gdpr fork's four-argument one). The bridge keeps lou's
clock sync and applies the gdpr fork's backward-step clamp to a server's answer (`NtpServerStep.h`).

---

> **Below this line: the gdpr fork's README, unchanged.**

# ⚠️ MeshCore Observer, GDPR edition

**This is the MeshCore MQTT Observer with one addition: the owner decides what personal data it forwards to
MQTT.** The standard Observer forwards every packet it hears to the broker: direct messages and logins,
readable channel messages, companions' positions and names, relay paths and signal values. This edition adds
`gdpr` settings that withhold each of those kinds on its own, from a single `set gdpr enable` to a switch per
kind, and announces in its status message what it withholds. The mesh itself is untouched: the node hears,
relays and answers exactly as the standard firmware does. With no `gdpr` setting it forwards exactly what the
standard Observer forwards, and everything else is agessaman's Observer unchanged.

**Every setting, what it withholds and what consumers see: [docs/gdpr.md](./docs/gdpr.md).**

---

> **Below this line: the standard MeshCore Observer README, unchanged from
> [agessaman/MeshCore](https://github.com/agessaman/MeshCore).**

---

## About MeshCore

MeshCore is a lightweight, portable C++ library that enables multi-hop packet routing for embedded projects using LoRa and other packet radios. It is designed for developers who want to create resilient, decentralized communication networks that work without the internet.

## 🔍 What is MeshCore?

MeshCore now supports a range of LoRa devices, allowing for easy flashing without the need to compile firmware manually. Users can flash a pre-built binary using tools like Adafruit ESPTool and interact with the network through a serial console.
MeshCore provides the ability to create wireless mesh networks, similar to Meshtastic and Reticulum but with a focus on lightweight multi-hop packet routing for embedded projects. Unlike Meshtastic, which is tailored for casual LoRa communication, or Reticulum, which offers advanced networking, MeshCore balances simplicity with scalability, making it ideal for custom embedded solutions, where devices (nodes) can communicate over long distances by relaying messages through intermediate nodes. This is especially useful in off-grid, emergency, or tactical situations where traditional communication infrastructure is unavailable.

> **MQTT Observer Setup:** prebuilt observer firmware, docs, and a changelog are at
> [observer.gessaman.com](https://observer.gessaman.com/). See the
> [MQTT Implementation Guide](./MQTT_IMPLEMENTATION.md) for configuration, CLI commands, and
> troubleshooting.

## ⚡ Key Features

* Multi-Hop Packet Routing
  * Devices can forward messages across multiple nodes, extending range beyond a single radio's reach.
  * Supports up to a configurable number of hops to balance network efficiency and prevent excessive traffic.
  * Nodes use fixed roles where "Companion" nodes are not repeating messages at all to prevent adverse routing paths from being used.
* Supports LoRa Radios – Works with Heltec, RAK Wireless, and other LoRa-based hardware.
* Decentralized & Resilient – No central server or internet required; the network is self-healing.
* Low Power Consumption – Ideal for battery-powered or solar-powered devices.
* Simple to Deploy – Pre-built example applications make it easy to get started.

## 🎯 What Can You Use MeshCore For?

* Off-Grid Communication: Stay connected even in remote areas.
* Emergency Response & Disaster Recovery: Set up instant networks where infrastructure is down.
* Outdoor Activities: Hiking, camping, and adventure racing communication.
* Tactical & Security Applications: Military, law enforcement, and private security use cases.
* IoT & Sensor Networks: Collect data from remote sensors and relay it back to a central location.

## 🚀 How to Get Started

- Watch the [MeshCore QuickStart Playlist](https://www.youtube.com/watch?v=iaFltojJrAc&list=PLshzThxhw4O4WU_iZo3NmNZOv6KMrUuF9) by The Comms Channel
- Watch the [MeshCore Technical Presentation](https://www.youtube.com/watch?v=OwmkVkZQTf4) by Liam Cottle.
- Read through our [Frequently Asked Questions](./docs/faq.md) and [Documentation](https://docs.meshcore.io).
- Flash the MeshCore firmware on a supported device.
- Connect with a supported client.

For developers:

- Install [PlatformIO](https://docs.platformio.org) in [Visual Studio Code](https://code.visualstudio.com).
- Clone and open the MeshCore repository in Visual Studio Code.
- For the LilyGO T3 STM32, see the [board build and flashing guide](./variants/lilygo_t3_stm32/README.md).
- See the example applications you can modify and run:
  - [Companion Radio](./examples/companion_radio) - For use with an external chat app, over BLE, USB or Wi-Fi.
  - [KISS Modem](./examples/kiss_modem) - Serial KISS protocol bridge for host applications. ([protocol docs](./docs/kiss_modem_protocol.md))
  - [Simple Repeater](./examples/simple_repeater) - Extends network coverage by relaying messages.
  - [Simple Room Server](./examples/simple_room_server) - A simple BBS server for shared Posts.
  - [Simple Secure Chat](./examples/simple_secure_chat) - Secure terminal based text communication between devices.
  - [Simple Sensor](./examples/simple_sensor) - Remote sensor node with telemetry and alerting.

The Simple Secure Chat example can be interacted with through the Serial Monitor in Visual Studio Code, or with a Serial USB Terminal on Android.

## ⚡️ MeshCore Flasher

We have prebuilt firmware ready to flash on supported devices.

- Launch https://meshcore.io/flasher
- Select a supported device
- Flash one of the firmware types:
  - Companion, Repeater or Room Server
- Once flashing is complete, you can connect with one of the MeshCore clients below.

## 📱 MeshCore Clients

**Companion Firmware**

The companion firmware can be connected to via BLE, USB or Wi-Fi depending on the firmware type you flashed.

- Web: https://app.meshcore.nz
- Android: https://play.google.com/store/apps/details?id=com.liamcottle.meshcore.android
- iOS: https://apps.apple.com/us/app/meshcore/id6742354151?platform=iphone
- NodeJS: https://github.com/liamcottle/meshcore.js
- Python: https://github.com/fdlamotte/meshcore-cli

**Repeater and Room Server Firmware**

The repeater and room server firmware can be set up via USB in the web config tool.

- https://config.meshcore.io

They can also be managed via LoRa in the mobile app by using the Remote Management feature.

## 🛠 Hardware Compatibility

MeshCore is designed for devices listed in the [MeshCore Flasher](https://meshcore.io/flasher)

## 📜 License

MeshCore is open-source software released under the MIT License. You are free to use, modify, and distribute it for personal and commercial projects.

## Contributing

Please submit PR's using 'dev' as the base branch!
For minor changes just submit your PR and we'll try to review it, but for anything more 'impactful' please open an Issue first and start a discussion. It is better to sound out what it is you want to achieve first, and try to come to a consensus on what the best approach is, especially when it impacts the structure or architecture of this codebase.

Here are some general principles you should try to adhere to:
* Keep it simple. Please, don't think like a high-level lang programmer. Think embedded, and keep code concise, without any unnecessary layers.
* No dynamic memory allocation, except during setup/begin functions.
* Use the same brace and indenting style that's in the core source modules. (A .clang-format is probably going to be added soon, but please do NOT retroactively re-format existing code. This just creates unnecessary diffs that make finding problems harder)

Help us prioritize! Please react with thumbs-up to issues/PRs you care about most. We look at reaction counts when planning work.

### Running unit tests

To run unit tests, run the following command:

```bash
pio test --environment native --verbose
```

## Road-Map / To-Do

There are a number of fairly major features in the pipeline, with no particular time-frames attached yet. In very rough chronological order:
- [X] Companion radio: UI redesign
- [X] Repeater + Room Server: add ACL's (like Sensor Node has)
- [X] Standardise Bridge mode for repeaters
- [ ] Repeater/Bridge: Standardise the Transport Codes for zoning/filtering
- [X] Core + Repeater: enhanced zero-hop neighbour discovery
- [ ] Core: round-trip manual path support
- [ ] Companion + Apps: support for multiple sub-meshes (and 'off-grid' client repeat mode)
- [ ] Core + Apps: support for LZW message compression
- [ ] Core: dynamic CR (Coding Rate) for weak vs strong hops
- [ ] Core: new framework for hosting multiple virtual nodes on one physical device
- [ ] V2 protocol spec: discussion and consensus around V2 packet protocol, including path hashes, new encryption specs, etc

## 📞 Get Support

- Report bugs and request features on the [GitHub Issues](https://github.com/meshcore-dev/meshcore/issues) page.
- Find additional guides and components on [my site](https://buymeacoffee.com/ripplebiz).
- Join [MeshCore Discord](https://meshcore.gg) to chat with the developers and get help from the community.
