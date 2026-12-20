#!/bin/bash
# Compare the stateless H.264 decoder with FFmpeg on short, local CAVLC clips.
set -euo pipefail

for cmd in gst-launch-1.0 gst-inspect-1.0 ffmpeg timeout; do
    command -v "$cmd" >/dev/null || { echo "Missing $cmd" >&2; exit 1; }
done
decoder=v4l2slh264dec
if [[ ${1:-} == --software-check ]]; then
    decoder=openh264dec
    shift
fi
if (( $# )); then
    echo "Usage: $0 [--software-check]" >&2
    exit 2
fi
for element in h264parse "$decoder" videoconvert y4menc; do
    gst-inspect-1.0 "$element" >/dev/null || {
        echo "Cannot access $element. Check GStreamer plugins and device permissions." >&2
        exit 1
    }
done

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
frames=24

# Compare visible I420 pixels in presentation order. Ignore timestamps and
# container headers. Require full frames even if both pipelines end early.
hash_frames() {
    ffmpeg -v error -xerror -f "$1" -i pipe:0 -map 0:v:0 -fps_mode passthrough \
        -pix_fmt yuv420p -c:v rawvideo -threads 1 -f framehash -hash sha256 - |
        awk -F, -v bytes="$2" -v expected="$frames" '
            !/^#/ {
                if (NF != 6 || $5 != bytes) exit 1
                print ++n, $6
            }
            END { if (n != expected) {
                print "Expected " expected " frames, got " n+0 > "/dev/stderr"
                exit 1
            } }'
}

check_clip() {
    local size=$1 profile=$2 bframes=$3
    local bytes=$(( ${size%x*} * ${size#*x} * 3 / 2 ))
    echo "Testing $decoder: $size $profile CAVLC ($frames frames)"
    ffmpeg -v error -f lavfi -i "testsrc2=size=$size:rate=24" -frames:v "$frames" \
        -c:v libx264 -preset ultrafast -threads 1 -profile:v "$profile" -pix_fmt yuv420p \
        -x264-params "cabac=0:bframes=$bframes:b-adapt=0:b-pyramid=none:weightp=0:weightb=0:ref=2" \
        -f h264 -y "$tmp/clip.h264"
    hash_frames h264 "$bytes" < "$tmp/clip.h264" > "$tmp/reference"
    # y4menc serializes the visible rows without decoder stride padding.
    timeout -k 5s 60s gst-launch-1.0 -q fdsrc fd=0 ! h264parse ! "$decoder" ! \
        videoconvert ! video/x-raw,format=I420 ! y4menc ! fdsink fd=1 \
        < "$tmp/clip.h264" | hash_frames yuv4mpegpipe "$bytes" > "$tmp/decoded"
    diff -u "$tmp/reference" "$tmp/decoded"
    echo "PASS: $decoder $size $profile matches FFmpeg"
}

check_clip 1280x720 baseline 0
check_clip 1920x1080 main 2
