#pragma once
// MARK core: an exercise preset (the delivery rules) and the traffic-light check of a report against it.
#include "Analysis.h"
#include <string>
#include <vector>

namespace mark {

enum class Status { Pass, Warn, Fail, Info };

// a criterion of the exercise (e.g. Technical 20, Sound design 20, Overall impression 15)
struct Criterion {
    // a fixed key: the points given are kept under it, so they stay with their criterion when criteria are added,
    // removed or moved. Old presets have none: "c1", "c2" ... in their order (see ensureCriterionIds)
    std::string id;
    std::string name;
    double maxPoints = 10.0;
    std::vector<std::string> checks;   // machine checks that count here ("lufs", "tp", "clip" ...): WARN / FAIL deduct points
};

struct Grading {
    // Points (the standard): one total per submission, e.g. 4 of 5. MARK suggests it from the criteria and the checks,
    // Bernd types the points he gives. Grade: the percent of the criteria points looked up in the grade scale.
    enum class Mode { Grade, Points } mode = Mode::Points;
    std::vector<Criterion> criteria;
    double pointsMax = 5.0;            // Points mode: the maximum
    double pointsRounding = 0.5;       // Points mode: the suggestion is rounded to this
    double passPoints = 3.0;           // Points mode: passed from this many points (3 of 5 = more than half)
    double passPercent = 50.0;         // Grade mode: pass limit in percent of all criteria points
    bool blockingFailFails = true;     // "Needs correction" (QC) means not passed, whatever the points
    double minPercentPerCriterion = 0; // 0 = off; else every criterion needs at least this much
    double warnDeduct = 2.0, failDeduct = 5.0;   // automatic suggestion per WARN / FAIL check in a criterion
    double latePercentPerDay = 5.0, lateMaxPercent = 20.0;
    // what goes into Moodle's Grade column in Grade mode: 0 the German grade name (a Moodle scale, e.g. "Gut"),
    // 1 the English name, 2 the grade number (only for a Moodle scale 1-5 entered as numbers), 3 the percent
    int moodleGradeAs = 0;
    static Grading standard();         // Technical 40 (all checks), Sound design 30, Overall impression 30
};

// gives every criterion without a key one: "c<position>" when that is free (older presets and reviews counted by
// position), else a new unique key; a key used twice gets a new one for the second criterion
void ensureCriterionIds(Grading& g);
std::string newCriterionId();          // "k" + 12 random hex digits


struct Preset {
    std::string name;
    std::string folder;               // a group in the lists (a class, a kind of delivery); empty = none
    // file
    double sampleRate = 48000.0;      // 0 = any
    int minBits = 24;                 // 0 = any (not checked for MP3/AAC)
    int channels = 2;                 // 0 = any
    double expectedLengthSec = 0.0;   // 0 = not checked
    double lengthToleranceSec = 0.0;  // 0 = sample-exact for WAV (MP3/AAC: one frame)
    // loudness
    double targetLufs = -23.0;
    double passTolLu = 1.0, warnTolLu = 2.0;
    double truePeakMax = -1.0;        // PASS at or below
    double truePeakWarn = 0.0;        // WARN up to here, FAIL above
    // stereo and errors
    bool realStereo = true;           // mono-as-stereo is flagged (WARN)
    bool checkSilenceGaps = true;     // digital silence inside the programme (WARN)
    // 5.1: the channel order expected in an interleaved file (split mono files are named, so their order is clear)
    int surroundOrder = 1;            // 1 ITU/SMPTE (L R C LFE Ls Rs), 2 film / Pro Tools (L C R Ls Rs LFE)
    // M&E: a mix without dialogue. MARK searches for voices (Silero VAD, Demucs, Whisper) and has no loudness target.
    bool meCheck = false;
    bool hintMarkers = true;          // Info markers: loudest moment, loud / quiet passages, silence at start / end, loudness jumps
    // loudness markers (Info): loud / quiet passages, loudness jumps and drops. For mixing exercises; off unless switched on
    // (an editing exercise has no mix to judge)
    bool loudnessHints = false;
    int meSensitivity = 1;            // 0 lenient, 1 normal, 2 strict (see meStatus in SpeechCheck.h)
    // extra analyses, switched on per preset (hints only: Info markers, no points off)
    bool musicCheck = false;          // music cut: beat jumps, loop seam (check id "music")
    bool senseCheck = false;          // speech: sense and grammar of every sentence, German and English (check id "sense")
    // what is handed in: 0 audio only, 1 audio with picture, 2 audio with a REAPER session and picture
    // (1, 2: a missing picture / session is reported, checks "picture" and "session")
    int material = 0;
    // stereo deliveries: 0 any, 1 one interleaved file, 2 multi-mono (one file per channel: Mix.L, Mix.R); check "stfmt"
    int stereoFormat = 0;
    // copies: two submissions are reported as alike from this similarity (percent, 80-100; check "dup")
    double dupPercent = 80.0;
    // sync against the picture (check "sync"): the offset to the reference mix or the guide track of the exercise video,
    // the 2-pop against the flash frame, and hints where a transient misses a picture event by a few frames
    bool syncCheck = false;
    // what the sync is judged by (Bernd chooses per exercise; all on by default):
    //   syncByReference: the whole sound against the reference mix or the guide track ("sync", a verdict)
    //   syncByPop:       the 2-pop against the flash frame ("syncpop", a verdict)
    //   syncByTransients: picture cuts against the transients of the sound ("synchint", hints only)
    //   syncByContent:   movement in the picture (hits, stops) against the sound ("synccontent", hints only)
    bool syncByReference = true, syncByPop = true, syncByTransients = true, syncByContent = true;
    //   syncByAI: what the picture shows against what the sound is (the Mac's own recognisers; "syncai", hints only).
    //   Off by default: it takes longer and is switched on per exercise.
    bool syncByAI = false;
    double syncTolFrames = 1.0;       // PASS within this many frames; WARN up to twice that; FAIL beyond
    // the assignment as the students got it (pasted from Moodle or read from a screenshot); the criteria can be drawn from it
    std::string assignment;
    bool sheetAppendix = true;        // the feedback sheet: page 2 with all measurements
    // grading: criteria, grade or points, pass rules, late penalty
    Grading grading = Grading::standard();
    // what is evaluated: the checks left out of this preset (ids as in Check::id; their markers go too)
    std::vector<std::string> disabledChecks;
    bool isDisabled(const std::string& checkId) const;
    // the quick selection on the Start page (one per session list, not a named exercise)
    bool quick = false;
    int quickVersion = 0;             // 2: the Start page of 0.5.7 (no phase tile: the check is off there)

    static std::vector<Preset> builtIn();
};

struct Check {
    std::string id, label, value, hint;
    Status status = Status::Info;
    bool byHand = false;          // Bernd set the status himself (the machine's own is in `machine`)
    Status machine = Status::Info;
};

std::vector<Check> evaluate(const Report& r, const Preset& p);

// QC verdict of all checks: no WARN/FAIL -> Approved, WARN only -> Approved with notes, any FAIL -> Needs correction
enum class Verdict { Approved, ApprovedWithNotes, NeedsCorrection };
Verdict verdictOf(const std::vector<Check>& checks);
const char* verdictText(Verdict v);

} // namespace mark
