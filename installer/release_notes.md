MARK VERSION – test build (Mac, Apple Silicon and Intel)

Download **MARK_FILEVER_installer_mac.dmg**, open it and follow the three steps in its window.

New in 0.5.7:
- Start page: what is handed in (audio / audio with picture / audio, REAPER session and picture), exercise video, true peak value, copies threshold, sync tolerance
- "Assessment criteria ..." window before the import: paste the assignment text (or read a screenshot on the Mac) and MARK drafts the delivery rules and the points criteria; everything stays editable
- Video files (MP4, MOV ...) as submissions
- Sync check: offset to the reference mix or the guide track, 2-pop against the flash frame, hints where a transient misses a picture event
- Copies: adjustable similarity (80-100 %); stereo format check (interleaved / multi-mono)
- Every machine finding can be judged by hand (right-click: pass, warning, fail)
- Markers: delete automatic markers too, select several (Shift / Cmd), ignored markers struck through in red
- Music cut: cuts off the beat with ms / share of a beat / accuracy, off-beat cuts, bars that lose or gain beats, loops that are not whole bars
- Listening level slider (Alt+click: 0 dB) with Dim -10 and -20 dB
- Names: last and first name the right way round (from the students' file names); sorting fixed
- Loudness markers (passages, jumps, drops) only when switched on; no more "sound from the first sample" marker
- Feedback sheet: position of the status field adjustable

New in 0.5.6:
- Feedback sheet redesigned: plain and square, red rules (Spengergasse red), headings in Titillium Web, text in Ubuntu
- Header "Quality Control (QC) and Feedback Report" left, logo right
- Result row: points and percent left, verdict in a colored frame with a package icon (accepted / notes / rejected) in the middle, "Passed" right
- Page footer: Feedback exercise | teacher | date, with page numbers
- Students get the sheet (HTML + PDF), the marker CSV and voice notes; files are named after the submission + "_feedback" (adjustable)
- Layout settings: status display, icons, corner radius, rule color, footer and REAPER hint text
- Salutation on the sheet: set a student's preferred name by hand
- Settings export/import now includes texts and the sheet logo

New in 0.5.5:
- Grading by keyboard: Option 1 / 2 / 3 sets the QC (approved, notes, correction; again: MARK's suggestion). A digit starts the points, Return goes on to the next file not reviewed yet (also Shift Down). The views moved to Shift 1 / 2, the pages to Cmd 1 / 2 / 3.
- Listen to the problem spots (L, or the button in the marker panel): 2 s before each marker to 3 s after it, one after the other - the markers the list shows. L, Space or Esc stops.
- Dictate (D, or the button under the feedback): speak, MARK writes it down at the cursor (Whisper, on this computer). Voice notes at a marker (N; Shift N plays it): they go into the Moodle feedback ZIP as WAV and the sheet names them.
- Class report: every Moodle export writes "<exercise>_statistics.html" - numbers, what went wrong most often, what to teach next (editable), criteria, results, loudness against true peak, everyone in a table. "Hide names" for showing it in class.
- Earlier exercises: the grading shows what a student got last time (QC, points, the issues), from the earlier Moodle exports.
- REAPER project against the render: tracks on solo (a warning), muted tracks and items, items after the end or before the start of the file (notes with markers, for you only).
- Duplicates: submissions with almost the same audio are named in the findings (also trimmed, quieter or re-encoded). MARK only reports it; it is never on the student's sheet.
- REAPER session view: tracks and items as in REAPER - the track heights from the project, hidden tracks and collapsed folders hidden (and counted), each channel of an item in its own lane (mono, stereo, the take's channel mode), waveforms and colours, volume and pan envelopes. Vertical zoom (- / +, Alt + mouse wheel, double-click on a track header) and scrolling with a scroll bar. Missing audio files: a button finds them in another folder.
- One sentence for all: right-click on a warning or fail in the findings - the sentence goes to the feedback of every file with that finding (where it is not in it yet).
- Reference mix: A switches between the submission and your reference at the same place, the reference brought to the submission's loudness; Shift A chooses the reference (kept per preset).
- Course progress: every Moodle export also writes "course_progress.html" - the students of the list, one column per exercise, the result and the trend; names can be hidden.
- File list: sort by last name or first name, ascending or descending (Moodle names are "Last First", e.g. "Abramenko Dominika").
- Start: the loudness choice of the quick selection has "None" - loudness is then not evaluated.

New in 0.5.4:
- Findings: fails, warnings and hints first; passed checks and plain measurements folded into one row ("6 passed - 3 values - show"). Status as a dot and a word (OK, Warning, Fail, Hint) instead of coloured pills, also in the file list.
- Focus (Ctrl 0 or the button): only the waveform, the markers and the findings / grading.
- Every panel can be folded to a strip (the line button at the top right; a click on the strip opens it again) and zoomed over the window (the corners button, or Z with the mouse over it; Z again: back). The meter column can be dragged wider or narrower. The folds are kept.
- Markers: filter All / Technical / Music / Speech / Own (list and waveform); your own markers stand out (bar in the list, square in the waveform).
- Phrases: ready sentences per criterion under the feedback text, a click puts one in; edit them in Settings > Texts (German and English, with starting texts).
- Feedback sheet: page 1 short - comment, "What matters most" (up to three points, each with why and how to fix it in REAPER), your markers, the criteria as bars. Page 2: all measurements (per preset: off). Music and speech hints are worded as places to listen to, not faults. The why / how texts are editable in Settings > Texts.

New in 0.5.3:
- Start: a quick selection of what is evaluated (tiles), no preset loaded by itself; or pick a saved exercise preset.
- Presets: folders (by class or kind of delivery); every parameter has a checkbox (active / not active). A parameter that is not active is left out completely: no finding, no marker, no points, not on the sheet or the QC report. Help text for the criteria (points, automatic check).
- Extra analyses per preset (hints only, never points off): Music cut finds beats that jump at a cut and checks the loop seam (beat, click, level). Speech check: Whisper writes down every German and English sentence, a small language model on the Mac (Qwen3 4B, about 2.5 GB, downloaded once) marks sentences with doubtful grammar or sense. It can be wrong and Whisper can mishear: listen to the markers.
- Findings: warnings and fails can be ignored (x on the row); the result is calculated again, "n ignored - show" brings them back.
- Markers: a click (list or waveform) jumps there and keeps playing.
- Goniometer (stereo) and a 5.1 surround analyzer under the meters; click to hide.
- REAPER project: colours, item gain and polarity, FX on tracks and items, fades and crossfades as drawn, waveforms when the media is found, volume and pan envelopes per track (V / P, or the buttons). Regions: each rendered region file starts at its region; the start can be chosen; a project can be assigned by hand (right-click).
- Picture: off for audio-only deliveries, or remove all clips; the picture window is now Ctrl+9.
- File list: search by name, sort by last name A-Z / Z-A.
- Crash safety: the session is saved every few seconds; "Continue the last session" on the Start page.
- Reset single submissions or a whole exercise (with or without markers).
- After an export: "Show in Finder"; File > Show the last export. File > Finish the review empties the list and deletes MARK's temporary files (the unpacked Moodle ZIPs); points and comments stay.

New in 0.5.2:
- REAPER project under the player: drop the student's .rpp (it goes to the file with the same name or in the same folder, else to the selected file). Its tracks and items run on the viewer's time line with one playhead; the items playing now are lit and named. The offset comes from the project's render range and can be corrected with -1 fr / +1 fr / -1 s / +1 s (Auto resets). The sound is always the rendered file.
- Grading in points by default: one total per submission (e.g. 4 of 5), MARK suggests it from the checks, you overwrite it per submission. Passed from 3 of 5 (more than half). 5 of 5 now reads 100 %. Grading presets: save a grading and load it into any exercise.
- Sheets: each block has its own title, text, width (full, 2/3, 1/2, 1/3), text size, text and field colour; click a block to edit it. Font sizes next to the fonts; standard sizes 14 / 12 / 10 / 8 pt; footer "{date}, {time} / Bernd Dormayer". "Listen again" is now "Timecode positions to check", "Fine" is "Positive file parameters". New placeholder {first}.
- Picture: several video tracks (the top one is seen, gaps show the track below); drop a clip on the empty lane on top for a new track. Clips snap to frames or seconds of the timecode, to clip edges and the playhead. The ruler and empty track areas move the playhead, only grabbing a clip moves it. Timeline zoom (- + Fit, Cmd + scroll, pinch).
- Findings: a click jumps to the finding's timecode, another click to its next place.
- The marker list and the REAPER project can be made taller by dragging.
- Settings › General: choose the data folder (MARK moves reviews, presets, sessions and layouts there); export and import all settings as one file.
- Dolby E on two mono files (Mix.L / Mix.R) is decoded.
- German texts reworded; no more overlapping "Analysing" text in X-ray.

New in 0.5.1:
- MARK in German and English: Settings › General › Language (German is the start language). Everything switches at once: windows, menus, hints, findings, automatic markers, feedback sheets, QC reports and lists, spell check. The installer follows the Mac's language.
- Settings › Sheets: lay out the feedback sheet and the QC report (blocks, order, half width, fonts, sizes, colours, logo, header and footer, paper), save templates, write HTML and/or PDF.
- Dolby E: decoded frame by frame (0.5.0 could give silence on long masters); "decoded but silent" is reported as a fail.
- Split mono sets: 7.1 (L R C LFE Lss Rss Lrs/Lsr Rrs/Rsr), files dropped later join their set, a lone L or R file is reported with the missing side.
- Picture: TC offset field (e.g. 01:00:00:00 or -00:00:00:12) and -1 s / +1 s next to -1 fr / +1 fr.

New in 0.5:
- Rename files (Start page, or right-click in the file list): rules in order - cut at the front / end, find and replace (wildcards), Moodle's name and ID off, text at the front / end, numbering, a name from blocks ({last} {first} {id} {name} {n} {date} {folder}) - with a live preview, counters for equal names, templates and Undo. The files on disk are renamed; the student from Moodle stays known.
- Remove files from the list: Delete / Backspace in the file list, or right-click.
- Peak meters left of the viewer (per channel, peak hold, clip lights).
- Stereo downmix switch (S) for 5.1, 7.1 and Dolby E on headphones.
- The verdict under the file name in its colour: red for a fail, orange with notes, green for a pass.
- Moving progress bars while files are analysed (file list and viewer) and during the M&E voice search.
- Finish: choose single or several files in the list for markers, QC list and report (or Select all).
- Feedback: "Fix typos" corrects the text with the system's spelling (Cmd+Z takes it back).
- Markers: Option-click deletes one (automatic ones are ignored); Tab while writing goes on to the next marker.
- W: to the start of the file.
- Picture reference: lock clips; start a clip at a timecode you type; one video for all files.
- X-ray: drag the line between waveform and spectrum to change their heights (double-click resets).
- Hint markers (grey, for orientation, no effect on the result): loudest moment, highest true peak, loud and quiet passages, silence at the start / end, loudness jumps. Can be switched off in the preset.
- Moodle export folder: "<exercise>_feedback"; no MARK name in the feedback files.
- Moodle feedback ZIP: the sheet is called "<file>_feedback.html"; its footer shows only date and time.
- Dolby E: if it cannot be decoded, the finding says why.

New in 0.4.1:
- Disk image like the other dmajorsound installers: "Blocked? Open Privacy & Security" opens System Settings › Privacy & Security again (0.4.0 opened a web address), and the window has the shared design.

New in 0.4:
- M&E check (preset "M&E (music & effects, no dialogue)"): MARK searches the whole mix for voices (Silero VAD), separates them from music and effects (Demucs) and listens for understandable words (Whisper small). Every place with speech gets a marker with the timecode and the words it understood. Singing is allowed; walla depends on the strictness (lenient, normal, strict) in the preset. All offline; the speech models (about 550 MB) are downloaded once on the first M&E check.

New in 0.3:
- Picture reference (V): one video or several clips on a reel. Clips with a source timecode (MOV, MXF) go to their place, clips without one line up behind them and can be dragged; gaps stay black. Sync offset in frames.
- Dolby E: decoded and played; choose the programme (e.g. 5.1 or stereo of a 5.1+2 stream), all checks run on it, undecodable frames are marked. Decoded with FFmpeg (not Dolby certified): for checking, not for delivery.
- Studio QC mode, 5.1 checks (interleaved or split mono, ITU or film order).

New in 0.2:
- Moodle: drop "Download all submissions" (ZIP) and the grading worksheet (CSV); students listed by last name.
- Grade tab: QC decision, points per criterion with MARK's suggestion, days late, grade (grade scale) or exercise points, feedback text with spell check.
- Feedback sheet per student (German or English) and Export for Moodle (filled worksheet + feedback ZIP + course overview).
- Settings (Cmd ,): feedback language, name, course, frame rate, look, interface size, audio device, grade scale, preset editor.
- Reviews are saved automatically.

Also: loudness (EBU R128), true peak, clipping, dropouts, stereo checks, X-ray / wave view, markers, REAPER CSV, reports.
