# Atlas 1.5.0 changes

V1.5.0 is focused on new sound sources and deeper modulation tools, while keeping the workflow accessible from the keyboard and VoiceOver.

## New oscillators

- Added a Noise oscillator with white, bright white, pink, brown, dark, and air noise modes.
- Added stereo width for the Noise oscillator, from mono to fully stereo.
- Added Noise low cut and high cut filters.
- Noise filter slope is now exposed as a clear slider with 12 dB and 24 dB values.
- The Noise oscillator can be routed like the other sources, including filters, busses, main effects, and direct out.
- Noise can be used as an FM or ring mod source.
- Added a Spectral oscillator for sample-based spectral resynthesis.
- Spectral keeps stereo samples in stereo.
- Spectral includes play modes, position, speed, loop start/end, bin range, shift, stretch, blur, tilt, phase options, spectral effects, keep fundamental, routing, level, pan, zones, and transpose quantize controls.
- Improved the Spectral oscillator so melodic samples should sound smoother and less noisy.
- Improved Spectral Bin Low, Bin High, Gate, and Effect Amount scaling so small values are much less extreme.

## LFO modes

- Added Performer mode for LFOs, inspired by classic rhythmic performer workflows.
- Performer mode lets users insert, edit, copy, paste, delete, and navigate rhythmic shapes from the accessible editor.
- Added Step Sequencer mode for LFOs.
- Step Sequencer mode uses hold-style steps by default.
- LFO presets now store whether the shape is a normal LFO, Performer, or Step Sequencer shape.
- Old LFO presets stay compatible and default to normal LFO mode when no mode is stored.
- Improved Performer insertion so overlapping shapes trim the previous shape instead of stacking in a confusing way.
- Improved Performer shape endings so repeated shapes hold their final value correctly.
- Added more Performer shape options.

## Envelopes

- Added tempo sync options for envelope time controls.
- Sustain and power-style controls stay unsynced where syncing would not make sense.

## Effects and mixing

- Expanded the EQ with multiple mid bands, plus the existing low and high bands.
- Added oscillator solo controls to make sound design and troubleshooting easier.

## Wavetable oscillators

- Added fixed frequency mode for wavetable oscillators.
- When fixed frequency is enabled and keytracking is off, the oscillator can play a typed frequency such as 440 Hz regardless of MIDI note.

## Accessibility and workflow

- The main Frequency Units setting now also affects accessible parameter values, so Filter FX and other semitone-based frequency controls can speak Hz when Hz display is enabled.
- Frequency value entry still accepts note names such as C4 where appropriate.
- Cleaned up Noise filter slope so it is not presented as an unclear toggle.

## Build

- macOS builds are AU and VST3 only.
- macOS binaries are arm64 only.
- Local test builds are ad-hoc signed so they can be opened more reliably on different machines.
