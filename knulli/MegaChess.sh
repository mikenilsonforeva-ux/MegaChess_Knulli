#!/bin/bash
# MegaChess launcher for Knulli (Ports). Place next to the MegaChess/ folder.
cd "$(dirname "$0")/MegaChess" || exit 1
chmod +x ./megachess 2>/dev/null

# Sound: the game writes raw 44.1 kHz stereo S16 PCM into a FIFO, aplay plays it through the system's
# default ALSA device (so it works even when the sound server owns the sound card).
FIFO=/tmp/megachess_audio
rm -f "$FIFO"
APID=""
if command -v aplay >/dev/null 2>&1 && mkfifo "$FIFO" 2>/dev/null; then
    aplay -q -t raw -f S16_LE -c 2 -r 44100 -B 60000 "$FIFO" >/dev/null 2>&1 &
    APID=$!
fi

./megachess

[ -n "$APID" ] && kill "$APID" 2>/dev/null
rm -f "$FIFO"
