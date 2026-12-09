#!/bin/bash -eu
#
# Builds the fuzz targets in test/fuzz for ClusterFuzzLite (and OSS-Fuzz).
# Run inside the image from .clusterfuzzlite/Dockerfile, which sets CC, CFLAGS,
# LIB_FUZZING_ENGINE, SRC, WORK and OUT. CMake picks CFLAGS up from the
# environment, so the library is built with the same sanitizer as the targets.
#
# Without SSL, and with PAHO_HIGH_PERFORMANCE so that malloc and free are the C
# library's (not the heap tracking in Heap.c) and the sanitizers see every allocation.
# Each target is also built as <target>_heap with the library's default configuration,
# without PAHO_HIGH_PERFORMANCE, so that the heap tracking, which all the library's
# allocations go through there, is fuzzed as well.

BUILD=$WORK/build.paho
rm -rf "$BUILD"
cmake -S "$SRC/paho.mqtt.c" -B "$BUILD" \
	-DCMAKE_BUILD_TYPE=Debug \
	-DPAHO_BUILD_STATIC=TRUE -DPAHO_BUILD_SHARED=FALSE \
	-DPAHO_WITH_SSL=FALSE -DPAHO_HIGH_PERFORMANCE=TRUE \
	-DPAHO_ENABLE_TESTING=FALSE -DPAHO_BUILD_SAMPLES=FALSE \
	-DPAHO_BUILD_DOCUMENTATION=FALSE -DPAHO_ENABLE_CPACK=FALSE
cmake --build "$BUILD" --target paho-mqtt3a-static -j"$(nproc)"

LIB=$(find "$BUILD/src" -name 'libpaho-mqtt3a*.a' | head -1)

BUILD_HEAP=$WORK/build.paho-heap
rm -rf "$BUILD_HEAP"
cmake -S "$SRC/paho.mqtt.c" -B "$BUILD_HEAP" \
	-DCMAKE_BUILD_TYPE=Debug \
	-DPAHO_BUILD_STATIC=TRUE -DPAHO_BUILD_SHARED=FALSE \
	-DPAHO_WITH_SSL=FALSE -DPAHO_HIGH_PERFORMANCE=FALSE \
	-DPAHO_ENABLE_TESTING=FALSE -DPAHO_BUILD_SAMPLES=FALSE \
	-DPAHO_BUILD_DOCUMENTATION=FALSE -DPAHO_ENABLE_CPACK=FALSE
cmake --build "$BUILD_HEAP" --target paho-mqtt3a-static -j"$(nproc)"

LIB_HEAP=$(find "$BUILD_HEAP/src" -name 'libpaho-mqtt3a*.a' | head -1)
$CC $CFLAGS -I"$SRC/paho.mqtt.c/src" -I"$BUILD_HEAP/src" \
	-c "$SRC/paho.mqtt.c/test/fuzz/heap_tracking.c" -o "$WORK/heap_tracking.o"

for src in "$SRC"/paho.mqtt.c/test/fuzz/fuzz_*.c; do
	name=$(basename "$src" .c)
	$CC $CFLAGS -DHIGH_PERFORMANCE=1 -I"$SRC/paho.mqtt.c/src" -I"$BUILD/src" -c "$src" -o "$WORK/$name.o"
	$CXX $CXXFLAGS "$WORK/$name.o" -o "$OUT/$name" $LIB_FUZZING_ENGINE "$LIB" -lpthread
	$CC $CFLAGS -I"$SRC/paho.mqtt.c/src" -I"$BUILD_HEAP/src" -c "$src" -o "$WORK/${name}_heap.o"
	$CXX $CXXFLAGS "$WORK/${name}_heap.o" "$WORK/heap_tracking.o" -o "$OUT/${name}_heap" \
		$LIB_FUZZING_ENGINE "$LIB_HEAP" -lpthread
done

# Small seed corpora, so that fuzzing starts from valid packets and property lists
seeds() {
	local name=$1; shift
	local dir=$WORK/seeds_$name i=0
	rm -rf "$dir"; mkdir -p "$dir"
	for s in "$@"; do printf "$s" > "$dir/seed$i"; i=$((i+1)); done
	(cd "$dir" && zip -q "$OUT/${name}_seed_corpus.zip" seed*)
}
# byte 0: MQTT version (0 = 3.1, 1 = 3.1.1, 2 = 5), byte 1: fixed header, then the rest
seeds fuzz_mqtt_packet \
	'\x01\x20\x00\x00' \
	'\x02\x20\x00\x00\x05\x21\x00\x0a\x24\x01' \
	'\x01\x30\x00\x03a/bhello' \
	'\x02\x32\x00\x03a/b\x00\x01\x07\x01\x01\x23\x00\x05\x0b\x02hello' \
	'\x01\x40\x00\x01' \
	'\x02\x50\x00\x01\x10\x05\x1f\x00\x02no' \
	'\x01\x90\x00\x01\x00\x01\x80' \
	'\x02\x90\x00\x01\x00\x00\x01\x02' \
	'\x02\xb0\x00\x01\x00\x00\x11' \
	'\x02\xd0' \
	'\x02\xe0\x00\x00' \
	'\x02\xf0\x18\x0b\x15\x00\x04SCRM\x16\x00\x02xy'
seeds fuzz_mqtt_properties \
	'\x00' \
	'\x05\x01\x01\x23\x00\x05' \
	'\x0e\x03\x00\x04text\x26\x00\x01k\x00\x01v' \
	'\x06\x0b\x80\x80\x01\x01\x00'
# the server's response to the upgrade request, whose key is the example in RFC 6455
seeds fuzz_websocket_upgrade \
	'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\nSec-WebSocket-Protocol: mqtt\r\n\r\n' \
	'HTTP/1.1 101 Switching Protocols\r\nupgrade: websocket\r\nconnection: upgrade\r\nsec-websocket-accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n' \
	'HTTP/1.0 101 Switching Protocols\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n' \
	'HTTP/1.1 101 Switching Protocols\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n' \
	'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: AAAAAAAAAAAAAAAAAAAAAAAAAAA=\r\n\r\n' \
	'HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n'
# the _heap targets start from the same seeds
for zip in "$OUT"/fuzz_*_seed_corpus.zip; do
	cp "$zip" "${zip%_seed_corpus.zip}_heap_seed_corpus.zip"
done
