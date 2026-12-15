# SNDNMD features

This fork is the Deluge community firmware, branch `release/1.3`, with six additions:

| Feature | What it is for | Switched on by |
|---|---|---|
| [Arranger Loop](#arranger-loop) | Loop a passage of the arrangement between two markers | Community feature `Arranger Loop` (`ARLO`), set to 1, 2 or 3 |
| [Loop 2 with FX](#loop-2-with-fx) | A second loop with its own song FX settings, and fades into and out of them | The same setting, at 2 or 3 |
| [Loop 3 with FX](#loop-3-with-fx) | A third loop, the same as the second, with FX settings of its own | The same setting, at 3 |
| [Fugue](#fugue) | Three layers that vary a pattern, written with one press | Community feature `Fugue` (`FUGU`) |
| [Chord strum](#chord-strum) | Strummed chords in keyboard view | Choosing the sidebar column `Strum` or `Strum sync` |
| [Pattern roll](#pattern-roll) | Swap a kit row's pattern for a random one from a folder, while playing | Community feature `Pattern Roll` (`PROL`) |

It is a personal build. Everything here is extra to the community firmware; with the features off, the Deluge behaves like `release/1.3`. For the community firmware itself see <https://delugecommunity.com/>.

Names in `CAPS` after a text are what the 7-segment display shows.

## Switching the features on

`SHIFT` + press `SELECT` opens Settings. In **Community Features**, switch on:

- **Fugue** (`FUGU`)
- **Arranger Loop** (`ARLO`): press `SELECT` and choose how many loops there are: Off, 1, 2 or 3. The first loop is the plain one; the second and third have their own FX.
- **Pattern Roll** (`PROL`)

All three are off by default. The last two are at the end of the list. Chord strum has no switch.

## Arranger Loop

With the feature on, arranger view has one more row directly below the lowest track: the **loop lane**. It scrolls with the tracks.

- **Yellow** is the loop, the **green** pad is its start (A), the **red** pad is the last square inside it (B).
- Until you place B, the loop covers the whole arrangement and grows with it.
- The lane's pad in the mute column switches looping on (green) and off. Looping is on by default.
- At B the play-head jumps back to A without stopping; the clock keeps running.

### Setting the markers

1. Tap the green or the red pad. It blinks.
2. Tap the pad in the lane where it should go.

Tap the blinking marker again to cancel. If A would land on or after B (or B on or before A), the other marker moves along and the loop keeps its length.

### Setting a loop in one go

1. Hold `LEARN`.
2. Tap a pad in the lane. It lights white.
3. Tap a second pad in the same lane. The loop now runs from the one pad to the end of the other, both included.

- It does not matter which of the two is tapped first. The same pad twice gives a loop of one pad.
- It takes effect at the second tap, also while the loop is playing. Further pairs of taps can follow while `LEARN` stays down.
- A tap in another lane starts over there. Letting go of `LEARN` after one tap changes nothing.
- Like the markers, this only sets A and B. It does not switch a loop on or off.
- The display shows the loop's name at each tap.

### Moving the loop and playing it

| Do this | It does |
|---|---|
| Hold a pad inside the loop + press `PLAY` | Starts playback at A |
| Hold a pad inside the loop + turn ◄► | Moves the whole loop, one square per click |
| Hold a pad inside the loop + tap a lane pad left of A or right of B | The loop jumps by its own length in that direction |
| Press a pad inside the loop | Shows the loop's name: "Loop 1" (`ARL1`) |

The view does not scroll along when the loop moves off the screen.

### Cueing a loop

The lane's audition pad (the rightmost pad of its row) cues that loop. It does what the loop's pad in song view's grid does:

| When | Pressing the lane's audition pad |
|---|---|
| The arrangement plays and another loop is going round | Queues this loop: it takes over at the current loop's B, after the [count-in](#the-count-in-before-the-loops-change). Press again to cancel |
| The arrangement plays and the play-head is not in a loop | Cues this loop: at the next bar line it is switched on and playback jumps to its A. The count-in runs over what is left of the bar. Press again to cancel |
| The same, with the play-head already inside this loop's region | Switches the loop on at once; playback carries on and loops at B |
| Clips are playing | Switches the loop on and arms the switch to the arrangement, which then starts at the loop's A. Press again to cancel |
| Stopped | Switches that loop on, ready for `PLAY` |

- "Going round" means the play-head is between the A and B of the loop that is switched on. A loop that is on while the play-head is somewhere else, before its A or past its B, is not going round: any loop's pad, also its own, cues a jump at the next bar line.
- A press right on a bar line waits for the next one, a whole bar.

- While a loop waits to take over, its audition pad blinks in its colour, and the audition pad of the loop that is going round shows that colour.
- The display shows the loop's name. With nothing to play: "No arrangement" or "No loop region" (`NONE`). While recording: "Not while recording" (`CANT`).
- With `LEARN` held the pad cues nothing: it sets the number of passes and the loop chain, see below.

### A set number of passes

A loop goes round until you switch it off. It can be given a number of passes instead, the way a section has a number of repeats.

| Do this | It does |
|---|---|
| Hold `LEARN`, hold the lane's audition pad + turn `SELECT` | Sets the number: "Loop passes: infinite" (`INFI`), then 1, 2, 3 and so on up to 99 |

- The loop plays its passage that many times. After the last pass it switches itself off and playback runs on past B.
- 1 means: play through once, with no jump back.
- The count begins when the loop is switched on and when playback starts. A pass is counted each time the play-head reaches B.
- Changing the number while the loop goes round: a loop that is counting carries on counting, and ends at the next B if the new number is already reached. A loop that was on "infinite" starts counting from then.
- Each loop has its own number, saved with the song.
- When the purple loop switches itself off, its latched FX end with it. The latch is remembered: they are back when the loop is switched on again.
- A queued loop still takes over at B, and then plays its own number of passes.

### The loop chain

Loops can follow one another by themselves, in an order you tap in.

| Do this | It does |
|---|---|
| Hold `LEARN`, tap the lanes' audition pads one after the other, let go of `LEARN` | Those taps, in that order, are the chain: "Loop chain steps: 7" (`7`) |
| Hold `LEARN`, tap just one lane's audition pad, let go | Clears the chain: "Loop chain cleared" (`CLR`) |
| Hold `LEARN`, hold a lane's audition pad + turn `SELECT` | That loop's number of passes. Such a press is not a tap |

- Each tap is one turn of that loop. A turn is the loop's number of passes, or once through if it has no number.
- A loop can be tapped several times, also twice in a row. Up to 16 taps.
- When a turn is over, the next loop in the chain is switched on and playback jumps to its A. After the last step comes the first again.
- Example: yellow, yellow, purple, yellow plays yellow twice, purple once, yellow once, and starts over. With yellow set to 2 passes each yellow step is two passes.
- A loop that is not in the chain behaves as before: for ever, or its number of passes and then on past B.
- **The lane's audition pad shows what comes after the loop's turn.** Lit in a loop's colour: that loop comes next. Dim white: a number of passes, then playback runs on. Dark: it goes round for ever. A queued loop outranks the chain there.
- A loop you switch on by hand, or queue, takes up the chain at its first step.
- To leave a chain, switch the playing loop off: playback runs on.
- The chain is saved with the song.
- A step of a loop that is not there (the setting is at fewer loops than the chain uses) is passed over.
- `LEARN` with a track's audition pad is MIDI learn, as always.

### The count-in before the loops change

Over the last bar before another loop takes over, or before a loop with a number of passes switches itself off, there is a count-in like the one before clips launch:

- The display counts the beats: "Beats Remaining: 4" (`4`), 3, 2, 1.
- In arranger view, on each beat the lane of the loop that comes next flashes white, and so does the audition pad of the loop that is going round.
- In song view's grid, the white launch playhead runs along the top row (if `Launch Event Playhead` is on in Community Features), and the next loop's pad flashes on the beat.
- It comes before a chain step to another loop, before a queued loop takes over, and before a loop ends after its last pass. A loop that simply goes round again gets none.
- A loop shorter than a bar counts what there is. So does a loop cued for the next bar line: it is counted in over what is left of the bar.

### Copying the loop into the arrangement

A passage you like can be put into the arrangement once more, directly after B. The rest of the song moves later to make room.

1. Hold a pad inside the loop.
2. Press `SELECT`. Every part of a clip that will be copied pulses, and the display asks "Copy loop?" (`COPY`, blinking). Red marks what cannot be copied.
3. Press `SELECT` again. The display shows "Loop copied" (`DONE`) and the new part lights up once.

To call it off after the first press, let go of the pad.

- The copy holds what the loop plays. A clip that runs past B is cut at B in the copy. A clip that comes in from before A is in the copy from A on, in phase; for that it gets a white clip of its own. Audio clips too.
- The song's automation between A and B is copied as well.
- The loop stays where it is. Two more presses put one more copy after B.
- It works with playback stopped and while the arrangement plays, as long as the play-head has not reached B. After that: "Playing past the loop" (`PAST`). With record on: "Not while recording" (`CANT`).
- Red in the preview is rare: an audio clip played backwards that would have to begin before the start of its sample. Afterwards the display says "Copied, some clips left out" (`PART`).
- It cannot be undone, and it clears the undo history. To take a copy out again, delete that stretch of time the community firmware's way (`SHIFT` + turn ◄► in arranger view, playback stopped).
- The new part lights up only if it is on screen. Zoom out first if you want to see it.

### Keeping the lanes on screen

The lanes sit below the bottom track and scroll with the tracks. In a song with many tracks they are out of sight as soon as you scroll up. They can be pinned instead:

1. In arranger view press `SELECT` to open the song menu.
2. Turn to "Pin loop lanes" (`PIN`) and press `SELECT`. Pressing again switches it off.

- Pinned, the lanes stay on the bottom pad rows: yellow, then purple, then orange at the very bottom. The tracks scroll in the rows above and disappear behind the lanes at the bottom.
- That leaves seven rows for tracks, six with the purple loop enabled, five with the orange one as well.
- The setting is saved with the song. A new song starts unpinned.
- Everything you do on the lanes works the same either way.
- Song view in rows: a clip cannot be dragged into the arrangement from a row the lanes are pinned to. The display says "Loop lanes are pinned here" (`LANE`); scroll the clip to a higher row first.

### Good to know

- There is no looping while recording, resampling or exporting stems.
- If playback starts after B, or B is moved behind the play-head, the arrangement plays on without looping.
- Clearing the arrangement (◄► + `BACK`) and starting a new arrangement recording set the loop back to "whole arrangement".
- The loop is saved with the song.

## Loop 2 with FX

With `Arranger Loop` set to 2 or 3, a second lane appears below the first. Its loop is **purple**, with a green A and a red B like the first.

- Only one of the loops can be on. Switching one on switches the others off; all can be off. At first the yellow one is on.
- When the purple loop is on, playback loops its region.
- At first the purple loop is **coupled**: it has the yellow loop's A and B and follows it. Setting a marker of its own, moving it or making it jump uncouples it.
- To couple it again: hold a purple pad, press ◄►, let go of the pad. The display shows "Loop 2 coupled" (`COUP`).
- Its name on the display is "Loop 2 FX" (`ARL2`).

### The purple loop's own FX

The purple loop keeps its own values for 25 of the song's parameters:

- EQ: bass, treble, bass frequency, treble frequency
- Sample rate reduction, bitcrush
- Mod FX: offset, feedback, rate, depth
- Sidechain: shape, volume; compressor threshold
- Delay: rate, amount
- Reverb amount
- Low-pass and high-pass filter: frequency, resonance, morph
- Volume, pan, pitch adjust

Not included: tempo, stutter, and the settings that are not knob parameters (reverb room size, damping, width and pan; delay ping-pong, analog and sync; mod FX type; filter modes; compressor attack, release and ratio).

Purple's FX need `AFFECT ENTIRE` on. Holding a purple pad brings them in whether the purple loop is switched on or not. Latching and fades need the purple loop switched on.

| Do this | It does |
|---|---|
| Hold a pad in the purple body | Purple's FX for as long as you hold. Letting go returns to the song's FX at once. This also works while the purple loop is switched off, so its FX can be set up beforehand, or dropped in for a moment anywhere in the song |
| `SHIFT` + tap a purple pad | Latches purple's FX, or unlatches them: "Loop 2 FX latched" (`LTCH`), "Loop 2 FX unlatched" (`OFF`) |
| Turn a gold knob while purple's FX are heard | Changes purple's value, not the song's |
| Hold a purple pad + press `BACK` | Purple's FX become a copy of the song's again: "Loop 2 FX reset" (`RSET`) |

- The first time, purple's FX start as a copy of the song's. Its values are kept between holds and saved with the song.
- The purple body lights at full brightness while its FX are heard, also when the loop is switched off.
- The green and red pads do not switch the FX on by themselves; they are the handles for fades.
- If latching is not possible the display says why: "Loop 2 is muted" (`MUTE`) or "Needs affect-entire" (`AFEN`).
- The latch belongs to the loop. Switching the purple loop off takes its FX out of force; switching it on again, from its lane or from its grid pad, brings them back as they were latched. `SHIFT` + tap unlatches, also while the loop is off. The latch is saved with the song.
- **Seeing what is latched:** hold `SHIFT` in arranger view. A latched loop's body lights in full, also while the loop is switched off. A latched, repeating fade shows as a running light instead: from A towards B for a fade in, from B towards A for a fade out. It runs over as many pads as the fade was set with, 1 to 4 counted from the marker, at any zoom; a fade the length of the loop runs over the whole loop.
- While purple's FX are heard, the song's automation of those 25 parameters is set aside, so it cannot fight them. It comes back, at the right place, when you let go. Tempo automation keeps running.
- While you hold a purple pad, `BACK` only resets the FX. It does not clear the arrangement.

### Fades

A fade moves from the song's FX to purple's (fade in) or from purple's to the song's (fade out) over a time you choose.

| Do this | It does |
|---|---|
| Hold **green**, press **red** | Fade in over the length of the loop |
| Hold **green**, press the 1st, 2nd, 3rd or 4th pad to its right | Fade in over 1, 2, 3 or 4 bars |
| Hold **red**, press **green** | Fade out over the length of the loop |
| Hold **red**, press the 1st, 2nd, 3rd or 4th pad to its left | Fade out over 1, 2, 3 or 4 bars |
| `SHIFT` + any of these | The fade latches and repeats: it starts over each time the play-head jumps back to A. `SHIFT` + tap a purple pad stops it |

- The second pad has to be inside the loop. If the loop is too narrow on screen, zoom in. The count is always in bars, whatever the zoom.
- Letting go of the held marker ends the fade and returns to the song's FX at once, unless it is latched.
- A latched fade out that is not repeating ends by itself and unlatches.
- A latched, repeating fade is remembered while the purple loop is off, and sets off from its start when the loop is switched on again. It is not saved with the song.
- Turning a gold knob during a fade takes that parameter out of the fade; the new value becomes purple's.
- The display shows, for example, "FX fade in: 2 bars" (`IN 2`) or "FX fade out: loop" (`OUTL`).
- Fades work with playback stopped too.

### Copying the purple loop with its FX

The purple loop is copied into the arrangement like the yellow one: hold a purple pad, press `SELECT` twice (see [Copying the loop into the arrangement](#copying-the-loop-into-the-arrangement)). If purple's FX are **latched** at that moment, they are written into the copy as song automation, so that the copy sounds the way the loop sounds as it goes round.

- The display then asks "Copy loop with FX?" (`CPFX`).
- Over the copy, each of the 25 parameters gets purple's value, and after the copy the song's value again. Song automation of these parameters inside the copy makes way for it. A parameter that is the same for purple and the song, and not automated, is left alone.
- With a latched, repeating fade the fade is written instead: it sets off at the start of the copy, as it does each time the loop comes round. A fade longer than the loop gets as far as it gets.
- The passage itself, between A and B, keeps the song's FX. Only the copy is changed.
- You hear what was written once purple's FX are off: while they are heard, the song's automation of these parameters is set aside.
- Only holding the pad, without a latch, gives a plain copy. For a plain copy while latched, copy the yellow loop (while the two are coupled it is the same passage).
- The written parameters are automated in the song from then on.

### Undo

Switching purple's FX on or off forgets the undo steps of those 25 parameters, so that an undo can never put a purple value into the song or the other way round. A knob turned under purple can be undone while purple's FX stay on. Everything else in the undo history is kept.

### Loop pads in song view (grid layout)

In the grid layout's right sidebar there is a yellow pad, third from the bottom, with two loops a purple pad below it, and with three an orange pad below that.

| When | Pressing a loop pad |
|---|---|
| Clips are playing | Switches that loop on and arms the switch to the arrangement: when the current clips finish, the arrangement starts at the loop's A and loops. The pad blinks while it waits; press it again to cancel, or another loop's pad to change target |
| The arrangement plays and another loop is going round | Queues this loop; it takes over at the current loop's B. Press again to cancel |
| The arrangement plays and the play-head is not in a loop | Cues this loop: at the next bar line it is switched on and playback jumps to its A. Press again to cancel. With the play-head already inside this loop's region it is switched on at once |
| Stopped | Selects that loop |

- The pad is fully lit while the arrangement is playing that loop.
- With no arrangement, or no loop region, the `SONG` button flashes four times and the display says "No arrangement" or "No loop region" (`NONE`). Nothing else happens.
- Not available while recording: "Not while recording" (`CANT`).
- To go back to the clips, launch a clip as usual.
- With `LEARN` held the loop pads set things up and start nothing: tapping them in order sets the loop chain, and holding one while turning `SELECT` sets that loop's number of passes, both as in arranger view.
- Holding, latching and fading a loop's FX is done in arranger view only. A latch set there comes back with the loop when its grid pad switches it on.

## Loop 3 with FX

With `Arranger Loop` set to 3, a third lane appears below the purple one. Its loop is **orange**, with a green A and a red B. It is the purple loop once more, with settings of its own:

- Everything in [Loop 2 with FX](#loop-2-with-fx) holds for it in the same way: coupled to the yellow loop at first, its own values for the same 25 parameters, hold to hear them, `SHIFT` + tap to latch, fades from its green and red pads, `BACK` to reset, a number of passes, the loop copy with its FX, a pad in the grid.
- Its name on the display is "Loop 3 FX" (`ARL3`). The messages say "Loop 3" where purple's say "Loop 2", for example "Loop 3 FX latched". On the 7-segment display they are the same for both.
- Each of the two loops has its own latch and its own remembered fade.
- In the grid layout its pad is the bottom one of the sidebar, below the purple pad.

**Only one set of FX is heard at a time.**

- The FX in force are those of the loop that is switched on, if they are latched.
- Holding a pad in the body of the purple or the orange loop outranks that for as long as you hold, whichever of the two is switched on. Letting go hands back to the latched loop's FX, or to the song's.
- A latched, repeating fade waits while another loop's FX are held in, and sets off from its start afterwards.

A use for coupling: leave all three loops coupled, so they are the same passage, and give purple and orange different FX. A [loop chain](#the-loop-chain) of yellow, purple, orange then plays the passage with the song's FX, with purple's and with orange's, one after the other, with nothing copied.

## Fugue

Fugue writes three layers that vary the pattern of a clip, each on a track of its own, with one press. For synth, MIDI and CV clips.

1. In the clip, press `SELECT` to open its menu and go to **Fugue** (`FUGU`), after Arpeggiator and Randomizer.
2. On **Roll** (`ROLL`), press `SELECT`. Three layers are written into the pattern's row. If the pattern is playing, they join at once, in time.
3. The display names what was rolled, for example "Bass / High / Canon".
4. Press `SELECT` again for another roll. **Previous** (`PREV`) brings back the roll before.
5. Leave the menu and work on the layers in their clips like on any other clip.

There is nothing to set. Each roll picks one role of each kind:

| Layer | Role | What it plays |
|---|---|---|
| Low | Bass (`BASS`) | One octave down, one note per beat, half bar or bar |
| Sparse | High (`HIGH`) | One octave up, every 2nd, 3rd or 4th note, softer |
| | Long (`LONG`) | The same pitches, one chord per half bar, bar or two bars, held until the next, softer |
| Busy | Echo (`ECHO`) | The same notes later, softer |
| | Canon (`CANO`) | The same notes a fifth higher, later |
| | Mirror (`MIRR`) | The pattern upside down around its first note |
| | Fast (`FAST`) | The whole pattern at 2, 3 or 4 times its speed, repeated, softer |

- **Where the layers go.** Synth and MIDI: three new tracks cloned from the pattern's track, created by the first roll and reused by later ones. CV, and MIDI on an MPE zone or to an internal destination: the three clip slots below the pattern on the same track; without three sections below, "No 3 slots below" (`CANT`).
- **Overwriting.** The first time a press would replace notes, the Deluge asks "Overwrite?". After a yes it does not ask again until you leave the Fugue menu.
- **Previous** remembers the choices of a roll, not its notes: edits made in a layer's clip in between are overwritten. With nothing to go back to: "No earlier roll" (`NONE`).
- A role that would push notes out of the playable range is replaced by another of its kind, or the layer is left out.
- A synth whose preset has never been saved to the card cannot be cloned.
- Each layer's clip has the pattern's length. Velocity, probability, iterance and fill are taken from the source notes; automation and MPE are not copied.
- A roll cannot be undone with `BACK`, and it clears the undo history.

## Chord strum

Two new sidebar columns for keyboard view make the notes of a chord start one after another. For synth, MIDI and CV clips.

Choose them like any other sidebar column: hold the column's top pad and turn ◄► until the display shows **Strum** (`STRM`) or **Strum sync** (`STSY`).

| Pad (1 = bottom) | Strum | Strum sync |
|---|---|---|
| 8 | Direction: alternate | same |
| 7 | Direction: down (highest note first) | same |
| 6 | Direction: up (lowest note first) | same |
| 5 | 100 ms between notes | 8th |
| 4 | 50 ms | 16th |
| 3 | 25 ms | 32nd |
| 2 | 10 ms | 64th |
| 1 | Off | Off |

- **Tap** a pad to latch it, **hold** it for as long as you need it.
- **Strum** counts in milliseconds, the same at any tempo. **Strum sync** takes the gap from the tempo at the moment you press; it does not lock to the grid and works with playback stopped.
- A chord is everything that starts from one pad press: chord pads, the chord library, the chord column, chord memory. Single pads pressed together do not strum.
- The first note sounds at once. Letting go before the strum has finished cancels the notes that have not started (unless Hold is above 0, see below).
- The two columns share one setting: the speed pad pressed last counts, and direction is shared.
- Strummed notes are recorded when they sound, each with its own velocity.

### Changing a speed pad

Hold a speed pad and turn ▼▲.

- Strum: 5 ms to 500 ms.
- Strum sync: from a 64th to one bar. Tap the sync pad that is already lit to switch it between even and triplet.

The four pads of each column are independent, and their values are saved with the song.

### Velocity, speed curve and hold

Hold a **direction pad** and turn ▼▲ to change a setting. **Press ▼▲** while holding the direction pad to move on to the next setting.

| Setting | Shown on press | Range | What it does |
|---|---|---|---|
| Velocity ramp | `RAMP` | −100 to +100 % | Minus: the first note is loudest and the chord fades. Plus: the chord swells and the last note is loudest. No note is louder than you played |
| Speed curve | `CURV` | −100 to +100 % | Plus: the strum speeds up towards its last note. Minus: it slows down. The whole strum takes as long as before |
| Hold | `HOLD` | 11 steps either side of off, 50 ms to 2 s | Plus: the notes ring on after you let go, the strum is played to its end, and all notes end together. Minus: each note is cut short, even while you hold the chord |

- On the 7-segment display the hold time shows in seconds: `0.50`, `-0.20`, `OFF`.
- All three follow the direction of the stroke, and only act on strummed chords.
- A note that is ringing on ends at its time wherever you have gone in the meantime.
- All three are saved with the song, per clip.

## Pattern roll

Keep folders of single-row drum patterns on the SD card and swap a kit row's notes for a random one, again and again while the clip plays, until one fits. For kit clips.

### Pools

A pool is a folder directly inside `PATTERNS/RHYTHMIC/DRUM`, for example `PATTERNS/RHYTHMIC/DRUM/HATC`. It holds ordinary single-row pattern files, the kind the Deluge saves itself. Names of up to four characters show on the 7-segment display without scrolling. Up to 48 pools are listed.

Every kit row remembers its own pool. The pools are saved with the song.

### Rolling

| Do this (in the kit clip) | It does |
|---|---|
| Hold `LOAD` + turn ▼▲ | Chooses the pool of the selected row; the display shows the folder name |
| Hold `LOAD` + turn ◄► right | Roll: a random pattern from the row's pool replaces the row's notes, at once |
| Hold `LOAD` + turn ◄► left | Back to the pattern before, step by step, as far as the notes the row had at first |
| Hold `LOAD` + hold `AFFECT ENTIRE` + turn ◄► right | Rolls every row that has a pool, each from its own |

- The selected row is the one you auditioned last. For several rows at once, hold `LOAD` first, then their audition pads, then turn.
- The same can be done from the menu: **Pattern Roll** (`PROL`) in a kit row's sound menu has **Pool** (`POOL`), **Roll** (`ROLL`) and **Previous** (`PREV`); press `SELECT` on Roll or Previous. With `AFFECT ENTIRE` on, the kit's menu has Roll and Previous for all rows that have a pool.
- A pattern keeps its own length: it repeats in a longer row and is cut off in a shorter one. Only the notes change; the row's sound, mute and automation stay.
- One roll is one undo step, also when many rows are rolled.
- What you have copied for pasting is still there after a roll.
- The display shows the name of the pattern, or "Rolled 5 rows". Other messages: "No pool chosen" (`POOL`), "No patterns in pool" (`EMPT`), "No pattern pools" (`NONE`), "No earlier pattern" (`NONE`).
- The stock `LOAD` + press ◄► still opens the pattern browser.

## Song files

Songs saved with this build carry a few extra entries: the loops with their FX, the loop chain, the strum settings of a clip, and each kit row's pool. They are only written once the feature has been used, so an untouched song is saved exactly as before. Community firmware 1.3 skips entries it does not know, so these songs still load there, without the extras.

## Building

As for the community firmware: `./dbt build release`. The result is `build/Release/deluge.bin`.
