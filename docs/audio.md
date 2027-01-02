# Audio

Sound has two layers, and a program chooses between them call by call.

- **The productivity layer** is [`badger/audio.h`](../include/badger/audio.h):
  a device and a mixer opened in one call, a sound file played by its path,
  music streamed from its file, and volumes that follow the settings. It is
  written with the primitives below and nothing else.
- **The primitive layer** is [`badger/audio_device.h`](../include/badger/audio_device.h)
  (the platform's output), [`badger/mixer.h`](../include/badger/mixer.h)
  (voices, buses, clips and streams), and [`badger/wav.h`](../include/badger/wav.h)
  and [`badger/sound.h`](../include/badger/sound.h) (decoding; see
  [media](media.md)). Each is usable alone, and decides nothing.

Nothing else in the library opens audio, and a program that makes no sound
needs none of it.

## Sound in three calls

```c
tb_audio *audio = NULL;
tb_audio_open(NULL, &audio, NULL);                       /* 1: open */
tb_audio_play(audio, "sounds/jump.wav", NULL, NULL);     /* 2: play */
/* ... once a frame: tb_audio_update(audio, seconds); ... */
tb_audio_close(audio);                                   /* 3: close */
```

| Task | Calls | Which |
| --- | --- | --- |
| Open sound | 1 | `tb_audio_open` |
| Play a sound file | 1 | `tb_audio_play` |
| Play music, looping, streamed | 1 | `tb_audio_play_music` |
| Crossfade to another track | 1 | `tb_audio_play_music` with `crossfade_seconds` |
| A frame's work | 1 | `tb_audio_update` |
| Close | 1 | `tb_audio_close` |

`tb_audio_open` opens the audio system, the default device at the device's
own format, and a mixer wired to it, and starts it. Its report says what it
opened: where the frames go, the rate and channels, the backend's name.

**A machine with no device is not a failure.** The facade is then *silent*:
sounds are decoded, voices play and end as time passes in `tb_audio_update`,
and nothing is heard. The report says `silent:` and why. A game, or a test on
a runner with no sound card, runs unchanged. A program that must have sound
sets `require_device` and gets `TB_AUDIO_UNAVAILABLE` instead. An *offline*
facade opens no device at all, and its caller pulls the frames with
`tb_audio_render`: that is how every test of the facade hears what would
have played.

**Nor is one whose device goes.** A game on the default device moves with it, as
when headphones are unplugged. Where nothing is left to play on, the status says
`device_lost`, and sounds and music go on unheard: an effect that began then has
ended by the time a device comes, and the music is where it would have been.

**A sound is decoded once.** The first play of a path decodes the file into
the mixer's format and keeps it; later plays read nothing. The cache holds
64 MiB of decoded samples by default (`cache_bytes`), and past that lets go
of the sound played longest ago that no voice is playing. `no_cache` keeps
nothing, `tb_audio_preload` fills it during a loading screen, and
`tb_audio_unload` empties it.

**A sound says what it is.** Its category is its bus of the mixer, and so
whose volume it follows:

| Category | Bus |
| --- | --- |
| `TB_AUDIO_EFFECT` | `TB_MIXER_EFFECTS` |
| `TB_AUDIO_MUSIC` | `TB_MIXER_MUSIC` |
| `TB_AUDIO_VOICE` | `TB_MIXER_VOICE` |
| `TB_AUDIO_INTERFACE` | `TB_MIXER_INTERFACE` |
| `TB_AUDIO_AMBIENCE` | `TB_MIXER_AMBIENT` |

**Music is one current track.** `tb_audio_play_music` plays a track looping
on the music bus. It is *streamed*: read from its file about a second ahead
of the speakers (`music_buffer_seconds`), never decoded whole. A file with a
loop (a WAV's `smpl` chunk) plays its introduction once and then repeats the
loop. Playing another track crossfades to it over `crossfade_seconds`;
`tb_audio_pause_music` and `tb_audio_stop_music` hold and end it. The file is
decoded in `tb_audio_update`, on the caller's thread, or on a worker when the
options give a scheduler (`jobs`); never on the device's thread.

**An underrun is counted, never hidden.** When a streamed track's feeder
falls behind and the speakers run dry, the gap is heard, and
`tb_audio_get_status` reports how many times (`music_underruns`) and for how
many frames. A track whose file fails while it plays ends, and the status's
`music_result` and `tb_audio_get_error` say why.

**Volumes follow the settings.** Given the engine's settings (`settings`, or
`tb_audio_follow_settings`), the facade applies their `audio` volumes at each
update, so a slider in an options menu is heard at once. Given none, the
volumes are the caller's, through `tb_mixer_set_volume`.

**A pause holds the game's sounds.** `tb_audio_set_paused` holds every
category but the interface's where it is, so a pause menu still clicks;
`pause_categories` says otherwise. It takes 5 ms to go and to come back, as a
change of a volume or a pan does, so that none of them clicks
(`smoothing_seconds`, `no_smoothing`).

**A sound has a place in a world.** `tb_audio_play_at` plays it where its
source is, `tb_audio_move` moves the source, and `tb_audio_set_listener` says
who hears. Each `tb_audio_update` then works out how loud each side hears
every one of them, and how its pitch bends with movement:

```c
tb_spatial_source torch = TB_SPATIAL_SOURCE_INIT;    /* full at 1 m, gone at 50 */
torch.position = wall;
tb_audio_play_at(audio, "sounds/fire.wav", &looped, &torch, &fire);
/* each frame: */
tb_audio_set_listener(audio, &(tb_spatial_listener){eye, forward, up, velocity});
```

A source has a near and a far distance, a curve between them or a function of
the program's, and a share of the Doppler effect. Under it is
`tb_spatial_place` of `badger/spatial_audio.h`, arithmetic that gives a place
for any voice of any mixer. It has two sides: on a surround output what is
behind is heard in front ([#1026](https://github.com/bluesentinelsec/tenacious-badger/issues/1026)).

**What matters keeps its voice.** When every voice is taken, a new sound takes
that of the sound with the least `priority`, and the oldest of those, and only
if it is worth as much itself. Music is worth `TB_AUDIO_MUSIC_PRIORITY`.

**Sounds begin together** when they are given the same `start_frame`, counted
by `tb_mixer_frame`, wherever the device's blocks begin.

**Formats are a registry.** Every file is decoded through a table of five
functions, `tb_audio_decoder`: a probe of the file's first bytes, a begin, a
decode of the next frames as floats, a seek, and a release. WAV is
registered unless `no_default_decoders` is set; `tb_audio_add_decoder` adds a
format without touching the facade, and the same table serves a sound
decoded whole and a track that is streamed.

**Every opinion is a field.**

| What the facade does unasked | How it is changed |
| --- | --- |
| Opens the default device and starts it | `device_id`, `offline`, a `system` of the caller's |
| Runs silent with no device | `require_device` |
| Mixes at the device's format, 64 voices | `format`, `voice_limit` |
| Keeps decoded sounds, 64 MiB | `cache_bytes`, `no_cache`, `tb_audio_unload` |
| Reads paths from the disk | `vfs`, or `open_file` for anything else |
| Reads WAV | `tb_audio_add_decoder`, `no_default_decoders` |
| Streams music a second ahead, in the update | `music_buffer_seconds`, `jobs`, a track's `decoded` |
| Loops music | a track's `once` |
| Follows no settings | `settings`, `tb_audio_follow_settings` |
| A pause spares the interface | `pause_categories` |
| Pauses, volumes and pans change over 5 ms | `smoothing_seconds`, `no_smoothing` |
| Music outlasts any crowd of sounds | a sound's `priority` |

**The primitives stay in reach.** `tb_audio_get_mixer`, `tb_audio_get_device`
and `tb_audio_get_system` hand out what the facade opened, and the handle
`tb_audio_play` gives is the mixer's own `tb_mixer_voice`. A caller does one
thing by hand and keeps the rest:

```c
tb_mixer_voice engine = {0};
tb_audio_play(audio, "sounds/engine.wav", &(tb_audio_play_options){
    .category = TB_AUDIO_EFFECT, .gain = 1.0f, .pitch = 1.0f, .loop = true}, &engine);
/* By hand, on the facade's own mixer: */
tb_mixer_set_pitch(tb_audio_get_mixer(audio), engine, 0.5f + speed);
tb_mixer_set_pan(tb_audio_get_mixer(audio), engine, side);
```

## From primitives to the productivity layer

The same task both ways: open sound, play one effect, play looping music
from a file, and close.

On the primitives, 15 calls and 9 releases, and the caller writes the loop
that keeps the music fed (`path_view` stands for making a `tb_path_view` of a
string):

```c
tb_audio_system *system = NULL;
tb_audio_device *device = NULL;
const tb_audio_format format = {.sample_rate = 48000, .channels = 2};
tb_mixer *mixer = tb_mixer_create(&format, 64, NULL);                          /*  1 */
const tb_audio_device_desc desc = {.format = format, .render = tb_mixer_render,
                                   .context = mixer};
tb_audio_system_open(&system, NULL);                                     /*  2 */
tb_audio_device_open(system, &desc, &device, NULL);                      /*  3 */
tb_audio_device_start(device);                                           /*  4 */

/* An effect. */
tb_stream file = {0};
tb_sound *sound = NULL;
tb_mixer_clip *clip = NULL;
tb_stream_open_file(path_view("sounds/jump.wav"), TB_FILE_READ, NULL, &file); /*  5 */
tb_wav_read_stream(&file, NULL, &sound, NULL);                           /*  6 */
tb_mixer_prepare_clip(mixer, sound, &clip);                              /*  7 */
tb_mixer_play(mixer, clip, &(tb_mixer_play_desc)TB_MIXER_PLAY_INIT);     /*  8 */

/* Music, streamed. */
tb_stream music_file = {0};
tb_wav_reader *reader = NULL;
tb_wav_info info = {0};
tb_stream_open_file(path_view("music/level1.wav"), TB_FILE_READ, NULL, &music_file); /*  9 */
tb_wav_reader_open(&music_file, NULL, &reader, NULL);                    /* 10 */
tb_wav_reader_info(reader, &info);                                       /* 11 */
tb_mixer_stream *stream = tb_mixer_stream_create(mixer, info.spec.sample_rate, 48000); /* 12 */
/* Each frame, while the stream has room: decode a block, convert it to
 * floats in the mixer's channels, and at the file's end seek to its loop. */
tb_wav_reader_read(reader, block, sizeof(block), &frames, NULL);         /* 13 */
tb_mixer_stream_write(stream, floats, frames);                           /* 14 */
tb_mixer_play_stream(mixer, stream, &(tb_mixer_play_desc){
    .bus = TB_MIXER_MUSIC, .gain = 1.0f, .pitch = 1.0f,
    .place = TB_MIXER_PLACE_INIT});                                      /* 15 */
/* ... and nine releases, in order: the device, the system, the mixer, the
 * clip, the stream, the reader, the two files, the sound. */
```

On the productivity layer, 4:

```c
tb_audio *audio = NULL;
tb_audio_open(NULL, &audio, NULL);                                       /* 1 */
tb_audio_play(audio, "sounds/jump.wav", NULL, NULL);                     /* 2 */
tb_audio_play_music(audio, "music/level1.wav", NULL);                    /* 3 */
/* ... once a frame: tb_audio_update(audio, seconds); ... */
tb_audio_close(audio);                                                   /* 4 */
```

| | Primitives | Productivity |
| --- | --- | --- |
| Open a device and a mixer | 4 | 1 |
| Play a sound file | 4 | 1 |
| Play streamed music | 7, and a feeding loop | 1 |
| Release everything | 9 | 1 |
| What the caller also writes | the cache, the feeder, the silent fallback | nothing |

What the productivity layer costs a caller is its opinions, each of which
is a field above. What it does not cost is the mixer: both programs render
through the same `tb_mixer_render`, on the same device thread.

## Devices

An audio system connects to the platform's output service. A game opens one
with `tb_audio_system_open`, lists outputs with `tb_audio_system_list_devices`,
and passes a render callback to `tb_audio_device_open`. A null device ID
selects the default output. To reopen a player's selection, keep the ID from
the device list. The name is for display. Opening can return
`TB_AUDIO_DEVICE_UNAVAILABLE` on a machine with no usable output. The error
message says which service or output failed. The game can continue in silence.

| Platform | Output service | How it feeds the speakers |
| --- | --- | --- |
| Windows | WASAPI | A worker waits on a shared-mode event and fills the available frames. |
| Linux and Steam Deck | PipeWire | The server pulls buffers on the stream's data thread. Its session manager routes playback. |
| Linux without a PipeWire connection | ALSA | A worker renders a period, then writes it to the PCM. When the PCM disappears, it retries the default output. |
| macOS | Core Audio | A HAL output unit pulls samples on its I/O thread. A worker handles changes to the output device. |

The adapters load their system libraries at run time. Linux looks for
`libpipewire-0.3.so.0` and `libasound.so.2`. Query the selected service
with `tb_audio_system_get_info`. Its flags describe default-device
identification, following, and change notifications. ALSA resolves its
default PCM when a stream opens or reconnects. Poll
`tb_audio_device_next_event` for device changes and losses. The queue keeps
the latest 16 events.

## Feeding a stream

The stream opens stopped. Start it with `tb_audio_device_start`. The render
callback receives a zeroed buffer of interleaved 32-bit floats, its frame
count and its channel count. One stereo frame holds the left and right
samples in order. A zero rate or channel request lets the backend choose.
Read the resulting format with `tb_audio_device_get_format`. The callback
keeps that format across device changes.

Use the frame count supplied on each call. A requested period is a hint.
The measured period, buffer size and estimated output delay are available
from `tb_audio_device_get_latency`. Callback sizes can vary when the
hardware rate and the stream rate differ.

**For an instrument that is played live**, ask for fewer frames with
`tb_audio_device_desc::period_frames`, 128 for one. Less is then kept queued, and a key is heard
sooner. On Windows a hint keeps one period queued where the default keeps the whole buffer, which
is 10 ms in place of 22 ms with the usual period. Where the driver has shorter periods, and the
stream has the device's own rate and channels, it gets the nearest of them. A thread that fills
late is heard as a gap the sooner for it, so a game that plays sounds back leaves the hint at 0.

The caller serializes changes to a system and its devices. The render
callback runs on the device's thread. Keep its input ready in advance,
perform bounded work, and use atomics or a lock-free queue to exchange data
with the game. Allocation, locks, logging and I/O can stall the device.
`tb_audio_device_stop` waits for any active callback to return. Its context
can then be changed or released before the next start. Close the devices
before closing their system.

See [the public audio-device interface](../include/badger/audio_device.h)
for the complete call contracts and [media](media.md) for PCM sound data.

## Mixing sound effects and music

The mixer is the primitive that [`badger/audio.h`](../include/badger/audio.h)
plays on. Create a mixer at the rate and channel count requested from the device. Pass
`tb_mixer_render` as the device's callback and the mixer as its context.
The same call fills an ordinary float buffer for offline playback and tests.

Prepare a clip from a `tb_sound` once, after decoding. The mixer copies the
sound, converts it to the output rate, channel layout and float format, and
retains its sampler loops. The source can then be edited or released. The clip
can play on several voices or mixers of the same format. Non-finite float
samples become silence during preparation.

Start a voice with `tb_mixer_play`. Its parameters control the gain, pitch,
bus and stereo balance. Pan attenuates the opposite front channel. Mono and
the remaining surround channels retain their levels. Pitch uses linear
interpolation, including across loop points. With sampler metadata, a voice repeats the
selected WAV loop. Without it, the voice repeats the whole clip. A forward loop wraps at its exclusive
end. A backward loop traverses the region from the last frame to the first.
A ping-pong cycle visits both ends once. A nonzero play count completes that
many cycles before playing the tail. Zero repeats indefinitely.

The control thread sends play, fade, crossfade and stop commands through a
bounded single-producer queue. Its capacity is 256 commands. The audio
thread consumes a snapshot at each render boundary. A full queue rejects a
command and preserves the existing voices, so the caller can retry. At the
configured voice limit a play replaces the voice of the least priority, and the
oldest of those, unless all are worth more than it. Handles
identify individual plays even after a slot is reused. A crossfade keeps
the outgoing slot while the incoming voice ramps up over the same number
of output frames. A zero-frame switch reuses the original slot. A ramp
reaches its target on the last requested frame.

`tb_mixer_apply_settings` reads the master, effects, music, ambient, speech
and interface levels on the control thread. It applies focus muting to the
master level. Levels apply to each render block. Summed samples clip to the
device range after master gain.

A voice is held and let go on with `tb_mixer_pause`, and its balance and
pitch change while it plays with `tb_mixer_set_pan` and `tb_mixer_set_pitch`.
`tb_mixer_set_bus_paused` holds every voice of a bus, or of all of them with
the master: voices keep their places, and nothing is taken from a stream.

A mixer does what it is told at once, and a pause, a volume or a pan that
changes at once can click. `tb_mixer_set_smoothing` gives all of them a time.
`tb_mixer_set_place` says where a voice is heard, as `tb_spatial_place` works it
out: it is no command, and never finds the queue full, so that any number of
voices move every frame. `start_frame` begins a voice at a frame of the mixer's
own clock, `tb_mixer_frame`, in the middle of a block if it is there.

### Units

A **unit** is a function of a program's own at work in a mixer
(`tb_mixer_unit_create`). It is called with at most 256 frames at a time, on the
thread that renders, and must be as quick as any render function.

- **As a voice** (`tb_mixer_play_unit`) it writes the sound, when the mixer asks
  for it: an instrument, a game's own synthesizer, another mixer. Nothing is
  queued between what it does and what is heard. It has the volume, the pan,
  the place, the pauses and the fades of any voice, and plays until it is
  stopped.
- **On a bus** (`tb_mixer_set_bus_unit`) it changes what is mixed there, before
  the bus's volume: a rack of effects on the music, a limiter on the master, or
  a mixing policy of the program's. It goes on while the voices are held, so
  that an echo dies away.

`tb_mixer_unit_destroy` says whether the mixer has let go of it, as a clip's
does. Only then does what its context points to go.

### Streams

A clip is decoded whole before it plays. A **stream** is fed while it plays:
`tb_mixer_stream_create` makes a ring of float frames in the mixer's channels,
at a sample rate of the stream's own, which the mixer converts as it plays with a
[resampler](synthesis.md) (by linear interpolation where it is read at over four times its speed). One thread, the stream's *feeder*, writes
frames with `tb_mixer_stream_write`, which never waits and never allocates:
it takes what the ring has room for and says how many frames that was. One
voice plays it (`tb_mixer_play_stream`, `tb_mixer_crossfade_stream`). The
feeder may be any thread but the device's.

A voice that finds its ring empty plays silence and counts an **underrun**,
which `tb_mixer_stream_get_status` reports with the frames that were silent:
a feeder that is too slow is heard, so it is never hidden.
`tb_mixer_stream_end` says that no more frames will come, and the voice then
finishes when the ring is empty. Repeating is the feeder's to do, by writing
the loop's frames again.

Each queued or playing voice holds the clip. `tb_mixer_clip_destroy`
reports whether it could release the clip. Once the device is stopped,
destroying the mixer also releases its queued references. Close the
device before freeing its mixer context. A stream is released the same way,
by `tb_mixer_stream_destroy`, once no voice has it.

## Memory

A mixer and a facade each take an allocator when they are made
([memory](memory.md#choosing-the-allocator-of-one-object)); NULL is the
engine's heap, and costs what it did before either could take one.

| Made with | What comes from the allocator |
| --- | --- |
| `tb_mixer_create(&format, voices, &allocator)` | The mixer, its voices' slots, and every clip and stream made for it, with what a sound's conversion takes while a clip is prepared |
| `tb_audio_options::allocator` | The facade and its mixer, the sounds it keeps and their paths, its tracks of music, what a file is decoded into on its way to a clip, the state of the files it opens from the disk or the VFS, and the state of its decoders |

- **What a mixer makes takes its mixer's allocator**: a clip and a stream
  keep it, and go back to it when they are destroyed, which may be after
  their mixer is.
- **A decoder is handed the facade's allocator** when it begins
  (`tb_audio_decoder_begin_function`), for its state. The WAV decoder uses
  it; a decoder of a caller's that allocates otherwise keeps its memory out
  of the allocator.
- **The device's thread never calls it**: `tb_mixer_render` allocates
  nothing. A mixer's allocator is called on the threads that make, prepare
  and destroy. A facade's is called on the thread that calls the facade,
  and, when its options give a scheduler (`jobs`), on the workers that
  decode music at the same time: **with a scheduler, a facade's allocator
  must be thread-safe.**
- **A block of their own is asked for at an alignment of 16 bytes**, 16
  bytes larger than what it holds, for the block's size. What another
  module allocates for them (a sound, a stream, a WAV reader) is asked for
  as that module asks.

Not from it: the audio system and the device, whose memory is the heap's
and the operating system's; what `open_file` allocates for the stream it
opens; and what a decoder of a caller's allocates for itself.
`audio_allocator` tests a mixer and a facade offline on an allocator that
counts: every block comes back, and the heap gives nothing.

## Checking physical playback on macOS

A Mac can service SSH during dark wake while system audio power is off.
The renderer can then receive zero callbacks from an open Core Audio unit.
The hardware test waits three seconds for three callbacks. If it receives
none and the kernel reports audio power off both before and after the wait,
it records the output as unavailable. A partial callback count, unknown
power state, or powered output must still meet the callback requirement.
A sleeping display alone does not determine whether audio can play.

The test reads the audio bit of the power root's System Capabilities
property through IOKit. XNU defines this bit as
[kIOPMSystemCapabilityAudio](https://github.com/apple-oss-distributions/xnu/blob/main/iokit/IOKit/pwr_mgt/IOPM.h).
To inspect the current mask over SSH, run
`ioreg -r -n IOPMrootDomain -d 1 | grep 'System Capabilities'`.
For example, 15 includes audio (bit 0x04).

From a Mac build with tests enabled, run the silent output probe:

```sh
cmake --build build --target tb_macos_audio_probe
build/bin/tb_macos_audio_probe
```

For an awake hardware check over SSH, declare user activity and hold a
display assertion for the duration of the probe:

```sh
/usr/bin/caffeinate -u -d build/bin/tb_macos_audio_probe
/usr/bin/caffeinate -u -d ctest --test-dir build -R '^platform_audio_device\.' --output-on-failure
```

To check recovery on an existing stream, leave the display idle until it
sleeps, then start `build/bin/tb_macos_audio_probe --await-wake` over SSH.
After it prints the three-second callback count and asks for a wake, wake
the display locally or run `/usr/bin/caffeinate -u -t 10` in another SSH
session. The probe checks that it observes a display wake within 30 seconds
and receives three callbacks in the next three seconds on the same open
stream. Its first count distinguishes a stalled output from one that kept
playing while the display slept. An already-awake display, missing output,
missed wake or missing callbacks fails this hardware check.

For a dark-wake observation, use `--await-audio-power` in place of
`--await-wake`. It requires the audio bit to be off before and after the
initial three-second sample. After the wake, it requires the bit to return
and the same output to deliver callbacks. Both modes print the observed
power states and counts.
