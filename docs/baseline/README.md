# GTK 2 baseline

**This is history. It describes the old GTK 2 version and is not updated.** For the
program as it is now, see `docs/screenshots` and the Help window.

How mhWaveEdit looked and behaved before the GTK 4 port (roadmap: #48).
Compare against this to tell a regression from existing behaviour.

Recorded on 28 December 2026 from the code of commit `9437b3d` with GTK 2.24.33,
SoX_ng 14.8.0.1 and the default build options. The app ran under Xvfb with
the `mwm` window manager, the plain GTK 2 theme, an empty home directory, the
`dummy` sound driver and generated audio. Each picture shows the window
contents without the frame.

## Windows

### Main window (`mainwindow.c`)
| File | Shows |
|------|-------|
| `main-empty.png` | No file loaded |
| `main-loaded.png` | File loaded, default window size |
| `main-selection.png` | Part of the file selected |
| `main-playing.png` | Playing, with a selection and mark 1 |
| `main-busy.png` | Long operation with progress in the status bar |
| `main-wide.png` | Wide enough for the whole toolbar, slider labels and buffer position on |
| `main-recorded.png` | A finished recording (silence) |
| `help.png` | "mhWaveEdit Help", opens on the Keyboard shortcuts page |
| `about.png` | "About mhWaveEdit" |

### Preferences (`configdialog.c`, sound drivers)
| File | Shows |
|------|-------|
| `prefs-interface.png`, `prefs-sound.png`, `prefs-playback.png`, `prefs-files.png`, `prefs-quality.png`, `prefs-other.png`, `prefs-advanced.png` | "Preferences", one picture for each tab |
| `prefs-colors.png` | "Colors", from Customize colors |
| `driver-alsa.png`, `driver-jack.png`, `driver-pulse.png` | Settings of each sound driver (`sound-*.c`) |

### Effects (`effectbrowser.c`)
`effects-window.png` is the default size. The panel pictures use a window of
700x650 so that the whole panel and list fit.

| File | Panel |
|------|-------|
| `effect-volume.png` | Volume adjust/fade (`volumedialog.c`) |
| `effect-samplerate.png` | Convert samplerate (`sampleratedialog.c`) |
| `effect-sample-format.png` | Convert sample format (`samplesizedialog.c`) |
| `effect-map-channels.png` | Map channels (`mapchannelsdialog.c`) |
| `effect-combine-channels.png` | Combine channels (`combinechannelsdialog.c`) |
| `effect-add-channels.png` | Add channels from other file (`sandwichdialog.c`) |
| `effect-speed.png` | Speed (`speeddialog.c`) |
| `effect-pipe.png` | Pipe through program (`pipedialog.c`) |
| `effect-ladspa.png` | A small LADSPA test plugin with one control (`ladspadialog.c`) |
| `effect-sox-*.png` | Each of the 17 SoX effects (`soxdialog.c`) |
| `process-output.png`, `process-output-sox.png` | "Process output", from a pipe and from a failing SoX effect (`pipedialog.c`) |

### Recording (`recorddialog.c`)
| File | Shows |
|------|-------|
| `record-no-format.png` | "Record", just opened |
| `record-ready.png` | Format chosen |
| `record-recording.png`, `record-paused.png` | Recording and paused. The title shows the recorded time. |
| `record-custom-format.png` | "Custom format" |

### Files and sessions
| File | Shows |
|------|-------|
| `file-open.png` | "Load File" (`gtkfiles.c`) |
| `file-save-as.png` | "Save File" |
| `file-save-selection.png` | "Save selection as ..." |
| `file-browse-directory.png` | "Browse directory", from Preferences > Files |
| `file-choose-format.png` | "Unknown file type", when saving with an unknown extension (`user_choice()` in `um.c`) |
| `mp3-preferences.png` | "MP3 Preferences", when saving without default settings (`filetypes.c`) |
| `raw-format.png` | "Unknown file format", when opening an unknown file (`rawdialog.c`) |
| `sessions.png` | "Sessions", crash recovery at start-up (`session.c`) |

### Small dialogs
| File | Shows |
|------|-------|
| `position-cursor.png` | "Position cursor" (`gotodialog.c`) |
| `insert-silence.png`, `normalize-to.png` | "Insert Silence" and "Normalize to..." (`user_input_float()` in `um.c`) |
| `message-error-*.png` | Error messages: missing file, failed command, bad time limit, unknown sound driver |
| `message-warning-*.png` | Warnings: clipping, file not changed, delete session |
| `message-question-*.png` | Yes/No/Cancel: save changes, overwrite |
| `message-info-*.png` | Notices: only one channel, restart needed, session recovered |

The other messages in the app use the same dialogs from `um.c`.

## Smoke checklist
"Compared" means the saved samples were compared by a script.

| Line | Result |
|------|--------|
| Open a WAV file, a FLAC file, and a file dropped on the window | Works |
| Select, zoom, scroll | Works: mouse, keys, wheel and scroll bar |
| Cut, copy, paste, mix paste, undo, redo | Cut, copy, paste, paste over and redo compared: exact. Mix paste is the sum, within 1 step of 16 bit (dithering). The extra undo step after a paste (#56) has been fixed since. |
| Set marks and jump to them | Works |
| Play, loop, follow, change speed, stop | Works on screen. **Not tested:** the sound itself, because the dummy driver is silent |
| Apply one built-in, one LADSPA and one SoX effect | Normalize works (peak 0.708 to 1.000). LADSPA works (gain 0.5 halved the left channel only, as set in the panel). SoX effects work with SoX_ng since #49, except Reverb. **Broken:** Reverb fails with SoX_ng (#65) and Compress/Expand ignores the levels (#64). Both have been fixed since, and the crash with SoX effects on 24-bit and float files (#59) too. |
| Cancel a long operation with Esc | Works: a sample rate conversion of a 3 minute file stopped and left the file unchanged |
| Record a few seconds | Works: record, pause, finish and save gave 4 seconds of silence, which is all the dummy driver delivers. The wrong RMS value (#54) has been fixed since. |
| Save, close, reopen and compare | Works: a copy saved after reopening is identical, byte for byte |
| Change a preference and restart | Works for "Show time scale by default". The missing checkbox for the horizontal zoom slider (#55) has been added since. |
| Kill the app during an edit, then recover the session | Works only for an effect on the whole file (tested with Normalize): it comes back as an untitled 32-bit float file and matches a normal 16-bit save of the same edit within 2 steps of 16 bit (dithering). **Broken (#58):** after Cut, or Copy and Paste, nothing is offered and the edit is lost without a message. After Normalize on a selection, only that part comes back, as its own file. Fixed since. |
| Exit with two unsaved files: Save, Discard and Cancel | Works: Cancel kept both files open, Save wrote the first file, Discard left the second unchanged |

ALSA, JACK, PulseAudio and real sound hardware were not tested here.
The crash after stopping PulseAudio playback (#51) has been fixed since.

## Existing behaviour that may look like a regression
- Saving a file clears its undo history.
- `prefs-sound.png` shows the old fallback format, 4 channels and unsigned.
  Without saved settings it is now stereo and signed (#59).
- With the dummy driver, stopping playback leaves the cursor up to two seconds
  ahead of where it was seen. The driver accepts two seconds of sound at once.
  `BUGS` lists a similar problem for real drivers.
- The first "Save File" for a new recording opens on "Recently Used" and asks
  for a folder if no file was opened or saved before.
- On a file that has not changed, Save asks for confirmation and Cancel is
  the default button. Save as asks too.
- In the Edit menu, "Paste over" and "Crop" share the letter O.
- Message dialogs have no title of their own.
- At the default size, the main window cuts off the toolbar after Stop.
