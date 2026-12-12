# Fuzz targets

libFuzzer targets for the code that parses data received from a server:

- `fuzz_mqtt_packet.c`: the parsers for the packets a client receives (CONNACK, PUBLISH,
  the acks, SUBACK, UNSUBACK, DISCONNECT and AUTH), for MQTT 3.1, 3.1.1 and 5.
- `fuzz_mqtt_properties.c`: MQTT 5 property lists, read and then written out and copied
  again; and the UTF-8 validator.
- `fuzz_websocket_upgrade.c`: the server's response to the WebSocket upgrade request,
  checked by `WebSocket_upgrade()`: the HTTP status and the `Connection` and
  `Sec-WebSocket-Accept` headers.

Each target is built twice: with `PAHO_HIGH_PERFORMANCE`, so that the sanitizers see every
allocation, and as `<target>_heap` with the library's default configuration, whose
allocations go through the heap tracking in `Heap.c`. `heap_tracking.c` initializes the
heap tracking in the `_heap` targets.

They are built and run by ClusterFuzzLite, which uses the OSS-Fuzz toolchain. The build is
in `.clusterfuzzlite/`, and the workflow is `.github/workflows/fuzz.yml`, which runs only
on request: from the Actions tab, or by pushing a branch named `fuzz/<anything>`.

To build and run them locally, with Docker and a checkout of
[OSS-Fuzz](https://github.com/google/oss-fuzz):

```
cd oss-fuzz
python3 infra/helper.py build_image --external /path/to/paho.mqtt.c
python3 infra/helper.py build_fuzzers --external --sanitizer address /path/to/paho.mqtt.c
python3 infra/helper.py run_fuzzer --external /path/to/paho.mqtt.c fuzz_mqtt_packet
```

To reproduce a crash from a CI run, download the crash artifact and run
`python3 infra/helper.py reproduce --external /path/to/paho.mqtt.c <target> <crash file>`.
