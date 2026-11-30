# Multichannel audio (Qt 5.15 and Qt 6)

Select **Configuration → Audio mode: Multichannel (4 channels)**. This selects
`MultiChannelAudioBackend`; the existing I/O Device, SDL2 and MediaPlayer
backends and saved numeric identifiers remain unchanged. The mode is available
in both Qt 5.15 and Qt 6 builds.

The four output channels and meter bars are front left, front right, surround
left and surround right. The meter starts with two bars. Quad and 5.1 sources enable the surround pair
for that slot; mono/stereo sources show two bars. Stopping preserves the last
file's meter channel count so it remains visible when restarting the slot. The choice
uses the decoded source channel count, so silent surround passages do not make
the display switch back and forth. The two meter pairs have identifying tooltips.

| Decoded source | Output |
| --- | --- |
| Mono | Same signal on both front speakers; surrounds silent |
| Stereo | Front L/R; surrounds silent |
| Quad | Front L/R and surround L/R |
| Standard 5.1 | Front L/R and surround L/R; center and LFE discarded, not mixed in |

## Source files

As with the existing I/O Device backend, Qt 5 uses
`multichannelaudiobackend.{h,cpp}` and `multichannelaudiodevice.{h,cpp}`;
Qt 6 uses `multichannelaudiobackend6.{h,cpp}` and
`multichannelaudiodevice6.{h,cpp}`. qmake selects the matching implementation.
Both versions retain the same class names and shared slot/meter integration.

## Signal path

`QAudioDecoder` decodes without a requested target format, preserving the native
sample rate and channel count. Each actual `QAudioBuffer` format is checked.
`MultiChannelAudioDevice` selects channels, converts supported PCM sample types
to interleaved signed 16-bit PCM (little-endian on Qt 5, native-endian on Qt 6),
and retains the resulting four channels in memory. `QAudioOutput` (Qt 5) or
`QAudioSink` (Qt 6) pulls those frames through `readData()`.
Panning applies the same left/right balance to the front and surround pairs.
The output's volume control handles volume and fades. Four RMS levels are
reported; the existing FFT continues to show the front pair.

The source sample rate is retained; this backend does not resample. The selected
output device must support four-channel signed 16-bit PCM at that rate. An
unsupported format produces a logged playback error, without a stereo fallback.
On Qt 5/PulseAudio (also exposed as the Linux “default” plugin), an explicit
output-buffer size is rounded up to complete 20 ms periods, with a minimum of
two periods. This prevents a prebuffering stall with small/custom sizes. For
four channels at 48 kHz, a request of 12,000 bytes becomes 15,360 bytes. The
user setting is retained; the backend reports/logs the effective size. The configuration
field now uses milliseconds (default 100 ms), converted using the actual output
sample rate and channel count. Values below 40 ms are highlighted as an advisory
warning. Legacy byte settings migrate using the 48 kHz stereo IO-Device format;
legacy values below 16,384 bytes, previously ignored, migrate to 100 ms. Qt 6
aligns requested buffer sizes to whole frames without the Qt 5 PulseAudio workaround.

Per-slot device selection, including the existing alternative-device lookup,
is supported.

Decoding and output may overlap. All decoded PCM stays in memory for seeking
and loops, as in the original I/O Device backend. The buffer is protected against
simultaneous decoding and output reads. Both builds retain the same conservative
2 GB buffer size limit. A loop reuses decoded samples. Seeking flushes the old output buffer.
Natural completion waits for the output's IdleState so its buffered tail is
not cut off. A start delay waits before starting output; stopping cancels it.

## Qt 6 channel layouts

Qt 6 speaker-position metadata is used when available: front L/R and a complete
back L/R or side L/R surround pair are selected. Center and LFE are discarded.
Known incompatible layouts and layout changes within a stream are rejected.
Output explicitly declares front L/R and back L/R. Without source metadata,
the standard channel order described below is assumed. The WAV mask validation
also applies to Qt 6.

## Qt 5 channel-layout limitation

Qt 5's QAudioFormat exposes channel count, but no speaker-position mask. The
mapping assumes the standard decoded interleaved order:

- Quad: FL, FR, surround L, surround R.
- 5.1: FL, FR, center, LFE, surround L, surround R.

WAVE_FORMAT_EXTENSIBLE masks are checked when present: quad with back or side
surrounds and standard 5.1 with back or side surrounds are accepted. Known
incompatible four/six-channel WAV layouts are rejected. For example, the layout
sometimes called “4.0” consisting of FL, FR, center and back-center is **not**
the quad layout used here. WAV without a mask and other containers rely on the
Qt decoder providing the standard order. Arbitrary channel layouts are not
supported. Physical channel routing must still be verified on the target
sound device and operating-system audio profile.

## Verification

Build the app with Qt 5.15 or Qt 6 normally. Standalone tests are in
`tests/multichannelaudio/multichannelaudio.pro` and can be built in a separate
directory using the corresponding Qt qmake, then run as `tst_multichannelaudio`.

The tests cover distinct signals on every input channel, center/LFE removal,
mono/stereo handling, sample formats and endianness, loops, panning, pending
seeks and streaming underruns, format changes, WAV masks, and real Qt decoding
of generated quad/5.1 WAV files. Qt 6 also tests explicit back/side speaker layouts
and rejection of incompatible layouts. FLAC decoding tests additionally use ffmpeg to
generate compressed fixtures and skip if ffmpeg is unavailable.

A hardware acceptance test should play a file announcing each of FL, FR, SL, SR
separately, then a 5.1 file with isolated center and LFE signals (both must remain
silent). Also verify pause/resume, delayed starts, seeking, fades, repeated cues
and simultaneous slots on the actual four-output setup.

The optional `outputWithSmallBuffer` regression test opens the default output
with volume zero and verifies actual Qt output progress and completion with a
12,000-byte buffer request. Enable it with `STAGERUNNER_TEST_AUDIO_OUTPUT=1`;
it requires a four-channel 48 kHz device. Normal test runs skip this hardware test.
