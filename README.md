# MARK

QC, feedback and grading for student sound submissions (film sound and animation classes). A dmajorsound tool.

MARK checks every dropped file against the delivery rules of an exercise (a preset), shows the findings as traffic
lights, sets numbered markers where something is wrong, and lets you listen, mark and comment. Markers go to REAPER
as a CSV.

**Status: 0.2.0, test build (Mac).** Video and the REAPER project view, meters, revision compare and speech / music /
sound-effect recognition follow in the next builds (see the concept in the project).

## What 0.2.0 does

- **Moodle:** drop the ZIP from "Download all submissions" (or its unpacked folder) and the grading worksheet (CSV).
  MARK knows every student from Moodle's folder names and lists them as "Last name, First name".
- **Grade tab (G):** QC decision (Approved / Notes / Correction), points per criterion (MARK suggests them from the
  checks), days late, the result as grade (grade scale in Settings) or exercise points, passed or not, and the
  feedback text with the system spell check (macOS).
- **Feedback sheet** for every student (German or English, friendly, printable web page) and **Export for Moodle**:
  the filled grading worksheet, `feedback_files_….zip` with Moodle's folder names, and a course overview.
- **Settings (Cmd ,):** feedback language, name and course, timecode frame rate, look, interface size, audio device,
  grade scale, and the preset editor (delivery rules, loudness, criteria, grade or points, pass limit, late penalty).
- Reviews are saved automatically (data folder › Reviews), so nothing is lost when MARK quits.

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

Fonts: Mulish, Red Hat Mono, Titillium Web (SIL Open Font License) and Ubuntu (Ubuntu Font Licence), in `resources/fonts`, built into the app. The sheets use Titillium Web for headings and Ubuntu for text (Latin subsets).
