MARK VERSION – test build (Mac, Apple Silicon and Intel)

Download **MARK_FILEVER_installer_mac.dmg**, open it and follow the three steps in its window.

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
