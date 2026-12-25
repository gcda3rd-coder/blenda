# Blenda sample library

Blenda's realistic instruments come from public-domain (CC0) recordings of real instruments. The library is
built from the original collections by `Tools/build_library.py` and is distributed separately from the code
(it is about 500 MB; the MPC set is smaller).

## What it contains

52 instruments in 13 folders: Steinway and Kawai grands and two uprights, a Rhodes, FM piano, harpsichord,
clavinet-style keys, pipe organ, string sections (violins, violas, cellos) and solo strings with sustain,
pizzicato, spiccato and tremolo, concert harp, marimba, vibraphone, xylophone, glockenspiel, kalimba, balafon,
tubular bells, chimes, glasses, trumpet, horn, trombone and tuba (sustain and staccato), flute, clarinet, oboe,
bassoon, acoustic and electric guitars, four electric basses, and four drum and percussion kits on the
General MIDI note layout. `CREDITS.md` inside the library lists every source.

## How it is made

For each instrument the builder:

- reads note, dynamic and take from the sample names, and confirms the note by detecting its pitch;
- tunes each sample to pitch (instruments with bell-like overtones keep their recorded tuning);
- trims silence, fades natural tails, and finds seamless loop points for sustained sounds;
- keeps up to 4-5 dynamic layers and 2-3 alternate takes (round robins);
- mixes multi-microphone drums into stereo hits panned to the drum's place;
- levels the instrument as a whole, so its dynamics stay as recorded;
- writes standard SFZ maps with FLAC audio, so the library also works in other SFZ players.

`Tools/check_library.py` verifies tuning, loop seams and clipping.

Tuning pass (0.12.2), run after building:
    python3 Tools/flatten_pitch_drift.py "Blenda Library"/*/*.sfz   # removes the slow slide of hard plucks/strikes
    python3 Tools/fix_tuning.py "Blenda Library"/*/*.sfz            # corrects a note's tune only where YIN and the spectrum agree
Bells and tuned percussion are left alone (their overtones aren't harmonic). `Tools/pitch_audit.cpp` plays every preset
through the engine and reports each one's tuning and pitch slide.

## Building it

    git clone https://github.com/sgossner/VCSL
    git clone https://github.com/sgossner/VSCO-2-CE
    git clone https://github.com/sfzinstruments/jlearman.jRhodes3d
    git clone https://github.com/sfzinstruments/karoryfer.shinyguitar   (also emilyguitar, growlybass,
        fashionbass, black-and-blue-basses, big-rusty-drums)
    python3 Tools/build_library.py <folder with the clones> "Blenda Library"
    python3 Tools/build_library.py <folder with the clones> "Blenda Library MPC" --lite
