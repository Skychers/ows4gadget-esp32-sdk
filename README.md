# OWS for Gadget · ESP32 SDK

**SC-J26 (Tavin Earbuds)** is the first-generation open-ear headset for this
SDK. It is a product of Skychers’ customer **[Tavin Devices (泰维德)](https://tavindevices.com/)**.
Skychers maintains this ESP32 integration SDK.

**[SC-J26 sales and availability · Tavin Devices](https://tavindevices.myshopify.com/pages/contact)**
· [Email Tavin about SC-J26](mailto:info@tavindevices.com?subject=SC-J26%20Tavin%20Earbuds%20sales%20enquiry)

Ask for **SC-J26** and include your board model and order quantity.

![Tavin Devices SC-J26 earbuds and charging case. Hold to send microphone audio to the ESP32, release to stop capture, then hear the reply through the earbuds.](docs/media/SC-J26.gif)

## What the SC-J26 does

- **Open-ear listening.** The ear clips leave the ear canal open. The charging case recharges both earbuds.
- **Two Bluetooth uses.** Use Bluetooth Classic for phone audio or the SC-J26
  BLE Voice integration for a compatible ESP32 gadget. The gadget can act as
  the voice host without a phone.
- **Push-to-talk voice.** Hold the gadget button to send audio from the
  earbud microphone to the ESP32. Release it to stop capture. The ESP32 can
  then play a reply through the earbuds.

The animation illustrates half-duplex operation with compatible firmware.
Keep the microphone off between turns and after reconnecting. The host
application and driver must prevent recording and playback from overlapping.

## What you can run today

**Developer preview** · ESP32-S3 · ESP-IDF 5.5.2 · NimBLE

The [discovery example](#run-the-discovery-example) scans for matching left
and right earbuds without a phone, cloud account or codec. Pairing and audio
require a compatible SC-J26 driver. The proprietary BLE Voice transport,
enrollment and codecs are outside this repository.

## How the pieces fit

```mermaid
flowchart TD
    L["Left ear"] --> S["NimBLE active scan"]
    R["Right ear"] --> S
    S --> D{"Matching pair ID, both sides and a recognized name?"}
    D -->|No| I["Report incomplete or mismatched set"]
    D -->|Yes| P["Show one SC-J26 entry"]
    P --> U["User selects a pair within 90 seconds"]
    U --> C["Connect left, then right"]
    C --> V{"Audio driver verifies both links?"}
    V -->|No| X["Reject or release partial links"]
    V -->|Yes| A["Ready for physical push-to-talk"]
    A --> M["Earbud microphone → driver → PCM → gadget"]
    A --> B["Gadget PCM → driver → earbud speakers"]
```

| Layer | Available here |
| --- | --- |
| Discovery | Ten-second active scan, split advertisement and scan response handling, grouping by pair ID, strongest RSSI and scan status |
| Connection | User-selected pair, bounded sequential BLE connection attempts, readiness callback and teardown |
| Audio | PTT gating, bounded microphone queue and playback API for mono 16 kHz signed PCM16 |
| Device transport | Implement the callbacks in [sc_j26.h](components/sc_j26/include/sc_j26.h) with a compatible driver. The SC-J26 wire transport, device-specific enrollment and codecs are not bundled. |

The sample only discovers devices. It never automatically connects or records.
A result identifies a candidate. Advertisements cannot authenticate the wearer or
verify an audio link. With no driver registered, selection fails closed.

## Run the discovery example

Activate ESP-IDF 5.5.2, then run the following on an ESP32-S3 development
board reserved for this example. Flashing replaces its existing application
and partition table. Do not run it on a configured product.

```sh
git clone https://github.com/Skychers/ows4gadget-esp32-sdk.git
cd ows4gadget-esp32-sdk/examples/discovery
idf.py set-target esp32s3
idf.py build
idf.py -p "$PORT" flash monitor
```

Put both earbuds in their BLE voice pairing mode before reset. A complete
pair produces `state=found pairs=1` for one headset. Other states include
`none`, `left_only`, `right_only`, `incomplete` and `mismatch`. Reset the
example to repeat the scan. No addresses or pair identifiers are printed.

## Integrate into your firmware

1. Copy [components/sc_j26](components/sc_j26) into your project's components
   directory. Enable the NimBLE central and observer roles. Reserve two links
   for the earbuds plus a third if a phone stays connected.
2. Initialize NVS and NimBLE once. Wait for host synchronization. Call the
   blocking control API from one application task outside the BLE host loop.
3. Register a complete `j26_transport_t` once before selection. Link callbacks
   run on the BLE host task and must return promptly. The driver must check
   both sides belong together and are audio-ready. Return zero from record,
   start and write on success. Handle codec and transport failures in the driver.
4. Call `j26_scan()`. Present the returned `devices` list, copy the selected
   `device_id`, then call `cJSON_Delete` on the result. Call `j26_select(id)`
   within 90 seconds and check `j26_ready()`. Never persist a scan ID as a key.
5. For a hardware press, call `j26_begin_mic()` then feed decoded samples via
   `j26_push_pcm()`. Read into a buffer of at least 320 samples with
   `j26_read(buffer, 320, &count)`. A timeout returns zero samples. The queue
   keeps the newest 4096 samples. Call `j26_end_mic()` on release. For an
   earbud that already signals capture, use `j26_remote_mic(pressed)` instead.
6. Use one task for `j26_play()` and `j26_finish()`. Stop capture and finish
   playback before calling `j26_disconnect()`. Wait for both disconnect
   callbacks before reconnecting. Treat a lost link as an interrupted turn.

## Verification and limits

Run from the repository root with Python 3, a C11 compiler and ESP-IDF.

```sh
python3 tests/test_audio.py
python3 tests/test_j26_scan.py "$IDF_PATH/components/json/cJSON"
idf.py -C examples/discovery -D IDF_TARGET=esp32s3 build
```

Host tests use synthetic reports and PCM. The discovery project has been
compiled for ESP32-S3. Physical SC-J26 discovery, both simultaneous links,
audio quality, latency and reconnection still need hardware validation.

## License

[Apache-2.0](LICENSE) covers the source in this repository. ESP-IDF and
separately supplied drivers retain their own licenses. Use synthetic test
data for issues and keep addresses, credentials and voice recordings private.
