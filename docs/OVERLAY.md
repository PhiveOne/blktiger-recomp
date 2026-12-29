# The performance overlay

A small card in a corner of the game window that shows how smoothly the game is running. It is drawn by
`runtime/host/perf_overlay.cpp`, and every port built with the recomp family's runner has the same one.

## Turning it on and moving it

| How | What it does |
|---|---|
| **F10**, during play | Switches the card on or off |
| **Esc menu > Graphics > Performance overlay** | The same switch |
| **Esc menu > Graphics > Overlay position** | Top left (the default), top right, bottom left or bottom right |
| **Ctrl + an arrow key**, during play | Moves the card to that side. Off if a player has bound Ctrl to a game control |

`settings.ini` keeps both settings under `[video]`:

```ini
perf_overlay = 1            ; 0 off (the default), 1 on
perf_overlay_position = 0   ; 0 top left, 1 top right, 2 bottom left, 3 bottom right
```

The background follows Display > *Menu opacity*, and the card scales with the window's height.

## The rows

The board runs at **59.64 Hz**. That is the target the figures and colours are measured against.

| Row | What it means | Good to see |
|---|---|---|
| **FPS** | Game frames shown per second, over the last 60 frames (about a second) | About 60 |
| **Frame** | The average time between those frames, in milliseconds (1000 / FPS) | About 16.8 ms |
| **1% low** | The frame rate of the slowest 1% of the last 3600 frames (about a minute). It shows stutter that the average hides | Close to FPS |
| **0.1% low** | The same for the slowest 0.1%: the three or four worst frames | Close to FPS |
| **Hitches** | How many of those 3600 frames came more than 1.5 frames after the one before (over 25.2 ms) | 0 |
| **Speed** | How fast the game runs against the real board. Fast forward runs four frames for each one shown, so up to 400% | 100% |
| **Sound** | Sound buffered and waiting to be played, in milliseconds | Steady, above 5 ms |
| **Dry** | How often the sound has run out since the game started, each a possible click or gap. The row appears only once it has happened | No row |
| **Native** | The share of the game's code that ran translated rather than interpreted, over the last half second. The row appears once it is known | Near 100% |
| **Sync** | What times the frames; see below | |
| **GPU** | The graphics driver in use: `vulkan`, `direct3d12` or another | |

**Colours.** FPS and the two lows are green from 95% of the board's rate (56.7 FPS), amber from 75% (44.7 FPS) and red
below that. Hitches is green at 0 and red otherwise. Speed turns amber below 97%, and Sound turns amber at 5 ms or less, or
once the sound has run out.

**Sync** follows Graphics > *Frame pacing*:

| Text | Meaning |
|---|---|
| `VRR 59.64 HZ` | A timer paces the game at its own rate, with vsync on |
| `VSYNC n HZ` | The display's refresh paces the game; *n* is the refresh rate |
| `TIMER+VSYNC` | VSYNC was chosen but is not pacing the game, usually because the refresh rate is not within 2% of a multiple of the game's rate. A timer paces it, with vsync on |
| `TIMER` | A timer paces the game, with vsync off |

## The graphs

- **Upper graph:** the last 300 frame times, newest at the right, from 0 to 50 ms, with lines at 16.7 and 33.3 ms. A flat
  line is smooth and a spike is a late frame. Bars are blue when on time, amber when over 17.6 ms and red when over 33.4 ms.
- **Lower graph:** how the last 3600 frame times are spread, from 0 ms at the left to 50 ms and slower at the right. One
  narrow peak is good; amber and red bars to its right are late frames and hitches. Its height is logarithmic, so that a few
  slow frames still show.

## Reading it

| What you see | What it suggests |
|---|---|
| FPS and Speed both low | The PC is not keeping up with the game |
| FPS fine, but low 1% and 0.1% lows, or Hitches rising | Occasional stutter: something holds up single frames |
| Dry appears or climbs | The sound is running out, usually along with hitches or low Speed |

Time in the menu or paused is not counted. Each hitch is also written to stderr, whether or not the card shows, with the
time every stage of that frame took (`[perf] hitch: ...`), and a summary follows when the game closes.
