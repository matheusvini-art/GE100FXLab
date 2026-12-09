# Build and hardware validation

## APK from GitHub Actions

Open the repository's Actions tab, choose the latest successful "Build Android APK" run, and download the `GE100-FX-Lab-debug` artifact.

## Intended audio chain

Guitar → MOOER GE100 Pro → USB audio capture → Android/Oboe effects → USB playback → GE100 Pro → PHONES and OUTPUT L/R.

## First hardware test

1. Start with the pedal and amplifier volume low.
2. Connect the GE100 Pro using a USB data cable and a suitable OTG adapter.
3. Open the app and grant microphone permission.
4. Confirm that both USB input and USB output are detected.
5. Start audio, then raise the level gradually.
6. Verify that returned USB playback is heard at PHONES and OUTPUT L/R.
7. Check for dropouts, doubled direct monitoring, clipping and noticeable latency.

OTG recording/playback support does not by itself guarantee simultaneous full-duplex routing on every Android phone or pedal firmware. Physical testing is required.
