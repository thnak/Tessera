# media-player

One `<Video>` with the library controls over a file or an `https` URL, played with the codecs and
the audio device of the platform ([design](../../docs/design/media-engine/windows.md)). Windows
only so far: elsewhere the sample builds and shows its error state.

```text
media_player_demo clip.mp4                       a window; press Play
media_player_demo https://host/clip.mp4 --play   starts by itself
media_player_demo clip.mp4 --volume 0.2 --seconds 10
media_player_demo --auto clip.mp4 [--capture out.png]
```

While it plays it prints a line per second: the position, how far the picture on the screen is from
the sound, the pictures shown and dropped, and the frames the window presented.

`--auto` uses a hidden window and real time. It clicks Play, pauses, clicks the seek bar, plays to
the end, and exits 1 unless playback kept real time, picture and sound stayed together, and a paused
or ended player presented nothing. ctest runs it (`media_player_demo_auto`) with a clip that
`make_test_clip` writes.

`make_test_clip out.mp4 10 1280 720` (in `tests/gpu/media`) writes such a clip: every picture shows
its number as eight bars, and once a second a white flash and a beep start together, so an eye and an
ear can check the sync.

What an app needs is in `demo.cpp`: `app::PlatformMedia media(window)` before
`app::bind_behaviors(window, view, media.host())`. `network_media.hpp` adds `https` sources over
the app's `NetClient`.
