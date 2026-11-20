#!/bin/sh
# Debian releases must not silently omit an audio backend or codec.
set -eu
config=${1:-Makefile}
defines=$(sed -n 's/^DEFS = //p' "$config")
failed=0
for feature in ALSA HPI JACK SRC HAVE_MAD HAVE_TWOLAME HAVE_LAME HAVE_MP4_LIBS HAVE_FLAC HAVE_FLAC_METADATA HAVE_VORBIS; do
    if ! printf '%s\n' "$defines" | grep -Eq "(^|[[:space:]])-D$feature=(1|yes)([[:space:]]|$)"; then
        echo "Required audio feature missing: $feature ($config)" >&2
        failed=1
    fi
done
test "$failed" -eq 0
echo 'All required audio backends and codecs are enabled.'
