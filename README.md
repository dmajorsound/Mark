# MARK

QC, feedback and grading for student sound submissions (film sound and animation classes). A dmajorsound tool.

MARK checks every dropped file against the delivery rules of an exercise (a preset), shows the findings as traffic
lights, sets numbered markers where something is wrong, and lets you listen, mark and comment. Markers go to REAPER
as a CSV.

**Status: 0.1.0, first test build (Mac).** Feedback sheets, Moodle import/export, grading, video and REAPER project view,
speech / music / sound-effect recognition and the spell check follow in the next builds (see the concept in the project).

## What 0.1.0 does

- Drop WAV, AIFF, FLAC, MP3 or M4A files (several at once): all are analysed in the background (batch).
- Loudness after EBU R128 / ITU-R BS.1770-4: integrated, short-term curve, max short-term, loudness range; true peak
  (4x oversampling); sample rate, bit depth, channels, length.
- Errors at a place: clipping, dropouts (digital silence inside the mix), out-of-phase passages; mono as stereo and a
  silent channel for the whole file.
- Wave view and X-ray view (spectrogram, colour presets X-ray, Classic, Thermal, Phosphor, Viridis).
- Player (Space = play / stop), markers by hand (M), edit (E), ignore (I), REAPER marker CSV export (Cmd E).
- Presets: Film mix (-23 LUFS), Web / online (-14 LUFS), Broadcast short form (-23 LUFS, -3 dBTP).
- Dark, light or system look (click the MARK icon), hover hints in the footer, `?` shows all shortcuts.

## Layout of the code

| Folder | What |
|---|---|
| `src/core` | The analysis, presets, markers and the REAPER CSV. Plain C++17, no JUCE: the same on macOS and Windows. |
| `src/app` | The JUCE app: window, viewer, panels, player, update note. |
| `tests` | `core_tests` (EBU reference cases), `snapshot` (renders every page as PNG), `update_download`. |
| `installer` | The Mac installer and disk image (like OLAAF and Ahh). |
| `tools` | `check_text.py` (every character is in the built-in fonts), `make_dmg_background.py`. |

## Building

The installers are built on GitHub: **Actions → Build → Run workflow**. With a tag (e.g. `v0.1.0`) the run also
publishes a release with `MARK_0.1.0_installer_mac.dmg`.

On your own Mac (needs Xcode command line tools and CMake):

```
git clone https://github.com/juce-framework/JUCE.git juce
git clone https://github.com/dmajorsound/Mark.git
cd Mark
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR=../juce
cmake --build build --target MARK -j 8
open build/MARK_artefacts/Release/MARK.app
```

Fonts: Mulish and Red Hat Mono (SIL Open Font License, `resources/fonts`), built into the app.
