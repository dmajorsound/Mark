#pragma once
#include "../core/Fingerprint.h"
#include <map>
#include <set>
// The files of a review session: decoded and analysed in the background (batch is the standard: every dropped file
// is analysed at once, two at a time). Only the selected file keeps its audio in memory; the others keep their
// report, overview peaks and spectrogram.
#include "../core/Analysis.h"
#include "../core/Grading.h"
#include "../core/Moodle.h"
#include "../core/Markers.h"
#include "../core/Preset.h"
#include "../core/Rename.h"
#include "../core/Rpp.h"
#include "../core/Sync.h"
#include <mutex>
#include "../speech/Speech.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <memory>

namespace mark {

// min/max overview, 256 samples per bucket, per channel
struct Peaks {
    int bucket = 256;
    std::vector<std::vector<float>> mn, mx;
};

// spectrogram magnitudes: cols x rows (log frequency 30 Hz .. 20 kHz, row 0 = lowest), 0..255 = -120..0 dB.
// Column c is centred at startSec + (c + 0.5) * secondsPerCol.
struct Spectro {
    int cols = 0, rows = 0;
    double startSec = 0.0, secondsPerCol = 0.0;
    std::vector<uint8_t> v;
};

// Two FFT sizes like a multi-resolution analyser: 8192 points below ~500 Hz (fine frequency steps for the bass),
// 2048 above (sharp in time), blended between 350 and 700 Hz. Rows between two FFT bins are interpolated, so the
// low end has no steps. s0..s1: the sample range, cols: the time columns. cancel: stops early (returns nullptr).
std::shared_ptr<Spectro> computeSpectro(const Audio& a, int64_t s0, int64_t s1, int cols, int rows,
                                        const std::atomic<int>* generation = nullptr, int myGeneration = 0);

struct Reel;

// test hook (snapshot tool only): called after a file is decoded
extern std::function<void(Audio&, juce::String& format, const juce::File&)> decodeHookForTests;

struct Item {
    juce::File file;                      // (split mono: the first file of the set)
    juce::Array<juce::File> parts;        // split mono set: one file per channel (L R C LFE Ls Rs / L R), File() if missing
    enum class State { Queued, Analysing, Ready, Failed } state = State::Queued;
    juce::String error, format;           // format, e.g. WAV, PCM 48 kHz 24 bit
    std::shared_ptr<const Audio> audio;   // only for the selected item
    Report report;
    std::vector<Check> checks;        // the findings that count (without the ignored ones)
    // findings Bernd clicked away: out of the list, the QC suggestion, the points and the sheets; their markers hidden
    std::set<std::string> ignoredChecks;
    // findings Bernd judged himself: his status instead of the machine's (pass, warn or fail), kept with the review
    std::map<std::string, Status> checkByHand;
    std::vector<Check> ignoredList;
    Verdict verdict = Verdict::Approved;
    std::vector<Marker> markers;
    int nextMarkerId = 1;
    // automatic markers Bernd deleted: check and time; the analysis does not set them again
    std::vector<std::pair<std::string, double>> deletedAutos;
    std::shared_ptr<const Peaks> peaks;
    std::shared_ptr<const Spectro> spectro;
    std::vector<uint32_t> fingerprint;    // for the duplicate check (Fingerprint.h)

    // the student (from Moodle's folder or file name), shown as "Huber, Lena"
    MoodleName moodle;
    std::string firstName, lastName;
    juce::String displayName() const;
    int order = 0;                    // when it was added (the list's "as added" order)

    // Bernd's review: kept on disk (Reviews folder), so nothing is lost when MARK quits
    ReviewInput input;
    std::string comment;              // the feedback text for the student
    std::string callName;             // how the student is addressed on the sheet ("Hallo Lena,"); empty: the first name from Moodle (see History.h)
    int qcChoice = -1;                // -1 = MARK's suggestion, else (int)Verdict
    bool reviewed = false;            // Bernd changed something in the Grade tab
    // the criteria Bernd has seen for this file (by key): every criterion there when he began, and each one he typed
    // into or confirmed with Return since. A criterion added later is "open" for a file already reviewed until then.
    std::set<std::string> criteriaSeen;
    bool reviewLoaded = false;
    Result result;                    // computed from the checks and the input
    Verdict qc() const { return qcChoice >= 0 ? (Verdict)qcChoice : verdict; }
    double tcStart = 0.0;             // the timecode of the file's first sample (BWF, or the default start)
    int dolbyProgramme = 0;           // Dolby E: the programme shown (the last entry can be the file's PCM channels)
    // M&E voice search (runs after the analysis, one file at a time; slow: separation + recognition)
    bool removed = false;             // taken off the list (kept in memory until MARK quits: jobs may still hold it)
    bool meRunning = false;
    double meProgress = 0.0;
    juce::String meStage;
    // speech sense and grammar (Whisper, then the language model helper; also after the analysis)
    bool senseRunning = false;
    double senseProgress = 0.0;
    juce::String senseStage;
    std::shared_ptr<Reel> reel;       // the picture reference (video clips), nullptr until Bernd opens it
    // the student's REAPER project, shown as an arrangement under the player (the sound stays the file's)
    juce::File rppFile;
    std::shared_ptr<const RppProject> rpp;
    int rppFrames = 0;                // Bernd's correction of the offset (frames), on top of the start below
    int rppStart = -2;                // where the file begins in the project: -2 auto (its region, else the render
                                      // range), -1 the render range, -3 the project start, >= 0 that region (markers index)
    double rppStartSeconds() const;   // project time of the file's first sample (without the frame correction)
    juce::String rppStartName() const;
    // sync against the picture (runs after the analysis when the preset asks for it)
    SyncResult sync;
    bool syncRunning = false;
    juce::String syncKey;             // what the result was measured against (picture, its place, the reference)
    juce::String syncNote;            // why nothing could be measured
    bool pictureOff = false;          // audio only: the picture does not play along with this file
};

// where MARK keeps its data: macOS ~/Library/Application Support/dmajorsound/MARK, Windows %APPDATA%/dmajorsound/MARK
// Bernd can choose another folder (Settings › General › Data): then it is that one
juce::File appDataFolder();
juce::File defaultDataFolder();
bool moveAppDataFolder(juce::File to, juce::String& error);   // moves the data along; {} = back to the standard place

class Library : private juce::AsyncUpdater {
public:
    Library();
    ~Library() override;

    static bool canOpen(const juce::File& f);
    static bool canOpenOrFolder(const juce::File& f);   // a folder: every audio file in it (and its sub-folders)
    static bool isMoodleZip(const juce::File& f) { return f.hasFileExtension("zip"); }
    static bool isWorksheet(const juce::File& f) { return f.hasFileExtension("csv"); }
    static juce::String wildcard();

    // audio files, folders, a Moodle ZIP (unpacked into the data folder) and the grading worksheet (CSV);
    // already listed files are not added twice
    void add(const juce::Array<juce::File>& files);
    // a REAPER project to an item: read now; false (and error) when it cannot be read
    bool attachRpp(Item& it, const juce::File& rpp, juce::String& error);
    static bool isVideo(const juce::File& f);
    // the sync check of one file / of all files again (after the picture, its place or the reference changed)
    void startSync(Item& it);
    void startSyncAll();
    std::function<juce::File()> referenceFile;        // the preset's reference mix (kept by the main window), File() if none
    // one exercise video for every file (the Start page): the shared picture, placed at the files' start
    void setExerciseVideo(const juce::File& f);
    juce::File exerciseVideo() const;
    // Bernd's own judgment of a finding instead of the machine's (set = false: the machine's again)
    void setCheckByHand(Item& it, const std::string& id, bool set, Status s = Status::Pass);
    void detachRpp(Item& it);
    juce::String lastAddMessage;                      // e.g. Grading worksheet: 24 students
    bool studioMode = false;                          // Studio QC: masters, no grading
    int size() const { return (int)items.size(); }
    Item& at(int i) { return *items[(size_t)i]; }
    int selected() const { return sel; }
    // the list's order: 0 as added, 1 last name A-Z, 2 last name Z-A (kept for files added later)
    void setSortMode(int mode);
    int sortMode() const { return sortBy; }
    void select(int i);                               // loads the audio of that file (for the player)
    void remove(std::vector<int> items);              // off the list (the files and their reviews stay on disk)
    std::shared_ptr<Reel> sharedReel;                 // "Same picture for all files": one reel for every file
    void setDolbyProgramme(int item, int programme);  // Dolby E: decode and check another programme
    Item* current() { return sel >= 0 && sel < size() ? items[(size_t)sel].get() : nullptr; }

    const std::vector<Preset>& presets() const { return presetList; }
    int presetIndex() const { return preset; }
    int quickIndex() const;   // the Start page's quick selection (always there)
    void setCheckIgnored(Item& it, const std::string& checkId, bool ignore);   // a finding away (or back)
    // the review back to the start: QC choice, points, late days, feedback text, ignored findings and markers,
    // edited marker texts; withMarkers: Bernd's own markers go too. The analysis and the REAPER project stay.
    void resetReview(Item& it, bool withMarkers);
    void computeResultForTests(Item& it) { computeResult(it); reviewChanged(it); }
    void setPreset(int i);                            // checks and automatic markers again, hand markers stay
    void setPresets(std::vector<Preset> p, int index);    // after the preset editor
    const GradeScale& scale() const { return gradeScale; }
    // the start timecode for files without a BWF time reference (Settings); e.g. 3600 = 01:00:00:00
    void setDefaultTcStart(double sec);
    double defaultTcStart() const { return defaultStart; }
    void setScale(const GradeScale& s);

    // where the reviews are kept: the open grading folder's "Reviews" folder, else (File()) <data folder>/Reviews.
    // Set it while the list is empty (before the files of a folder are added).
    void setReviewsFolder(const juce::File& f) { reviewsFolder = f; }
    juce::File reviewsFolderInUse() const;
    // the reviews of the files in the list (and their voice notes) copied to another place, which is used from now
    // on: when the list becomes a grading folder
    void copyReviewsTo(const juce::File& folder);
    // the maximum or a criterion's points changed after grading: Bernd's own points scaled along (4 of 5 -> 8 of 10),
    // rounded to the grading's rounding. from / to: the grading before and now (the same criteria by key)
    void rescaleHandPoints(const Grading& from, const Grading& to);
    // the criteria not looked at yet for a file already reviewed (added after its review), by position in the grading
    std::vector<int> openCriteria(const Item& it) const;
    // how many files have points of Bernd's own that such a change touches
    int handPointsTouched(const Grading& from, const Grading& to) const;

    // Bernd changed something of the review (points, comment, QC, markers): result again, saved soon
    void reviewChanged(Item& it);
    void saveDirtyReviews();                          // (a timer calls it; also on quit)

    // the Moodle grading worksheet of this session (if one was dropped)
    bool hasWorksheet() const { return worksheetLoaded; }
    Worksheet& worksheet() { return sheet; }
    juce::File worksheetFile() const { return sheetFile; }

    // ---- M&E voice search: models and jobs ----
    // the three speech models (Silero VAD, Demucs vocals, Whisper small): in the app (Resources/Models) or
    // downloaded into <data folder>/Models
    static juce::File modelFile(const char* fileName);
    static bool speechModelsReady();
    static double missingModelMegabytes();
    void downloadSpeechModels();                      // in the background; then the waiting files are searched
    bool downloadingModels() const { return downloading; }
    juce::String modelDownloadText;                   // "Whisper small: 42 %" / "Download failed ..."
    double modelDownloadProgress = 0.0;
    bool modelDownloadFailed = false;                 // the last download stopped with an error
    void startSpeechSearch();                         // every file of an M&E preset that has not been searched
    // ---- speech sense and grammar: Silero VAD + Whisper (as above) and a language model (mark-sense helper) ----
    static bool senseModelsReady();                   // VAD, Whisper and the language model
    static juce::File senseHelper();                  // the mark-sense program next to MARK (Contents/MacOS)
    // what the current preset needs and is not downloaded yet (M&E and / or the sense check)
    std::vector<SpeechModelInfo> missingModels() const;
    double missingMegabytes() const;

    // ---- batch renaming (before the analysis): the files on disk get the new names ----
    std::vector<RenamePlan> planRename(const std::vector<int>& items, const std::vector<RenameRule>& rules) const;
    int renameItems(const std::vector<int>& items, const std::vector<RenameRule>& rules, juce::StringArray& errors);   // files moved
    bool canUndoRename() const { return !lastRename.empty(); }
    int undoRename(juce::StringArray& errors);
    static juce::String originalName(const juce::File& f);   // from the folder's rename log, "" if not renamed

    std::function<void()> onChange;                   // message thread: something was analysed / loaded
    void waitForAll(int timeoutMs);                   // (tests)

private:
    struct Job;
    struct SpeechJob;
    struct SenseJob;
    struct ModelDownload;
    std::unique_ptr<ModelDownload> modelDownload;
    std::vector<RenameInput> renameInputs(const std::vector<int>& items) const;
    std::vector<std::pair<juce::File, juce::File>> lastRename;   // the last batch (from, to), for Undo
    bool downloading = false;
    void startSpeech(Item& it);
    void startSense(Item& it);
    void decideNameOrder();           // "Huber Lena" or "Lena Huber" in this Moodle? (from the students' file names)
    bool lastNameFirst = false;
    struct SyncJob;
    void syncFindings(Item& it, std::vector<Check>& checks, std::vector<Marker>& markers);
    void materialFindings(Item& it, std::vector<Check>& checks);
    double dupLimit() const;          // similarity (0-1) from which two submissions are reported
    std::mutex syncMutex;             // the caches below are filled by the sync jobs
    std::map<juce::String, std::shared_ptr<const PictureTrack>> pictureTracks;   // per video file
    std::map<juce::String, std::shared_ptr<const Audio>> guideTracks;             // per video / reference file
    std::map<juce::String, std::shared_ptr<const std::vector<SceneFrame>>> sceneFrames;   // per video: what the recogniser sees
    void handleAsyncUpdate() override;
    void apply(Item& it);
    void computeResult(Item& it);
    void loadReview(Item& it);
    void saveReview(Item& it);
    juce::File reviewFileFor(const Item& it) const;
    juce::File reviewsFolder;
public:
    // a voice note of a marker: <data folder>/Reviews/Notes/<the review's name>_note<marker id>.wav
    juce::File voiceNoteFile(const Item& it, int markerId) const;
private:
    juce::Array<juce::File> unpackZip(const juce::File& zip);
    std::vector<Item*> dirty;
    std::map<juce::String, FpMatch> dupCache;   // "<path a>|<path b>" -> how alike (computed once per pair)
    void duplicateFindings(Item& it, std::vector<Check>& checks, std::vector<Marker>& markers);

    GradeScale gradeScale = GradeScale::austrian();
    double defaultStart = 0.0;
    Worksheet sheet;
    juce::File sheetFile;
    bool worksheetLoaded = false;
    static bool decode(const juce::File& f, Audio& out, juce::String& format, juce::String& error);
    // a file or a split mono set; 5.1 interleaved in film order is put into ITU/SMPTE order
    static bool decodeItem(const juce::File& f, const juce::Array<juce::File>& parts, int dolbyProgramme, Audio& out, juce::String& format, juce::String& error);
public:
    // split mono files of one mix: "Mix.L.wav" ... "Mix.Lfe.wav" (Pro Tools) or "Mix_L.wav" ...; -1 if the name has no channel
    static int channelOfName(const juce::String& nameWithoutExtension, juce::String& setName);
private:
    std::vector<std::unique_ptr<Item>> items;
    std::vector<std::unique_ptr<Item>> removedItems;   // still alive for jobs that are running
    std::vector<Preset> presetList;
    int preset = 0, sel = -1, sortBy = 0, nextOrder = 0;
    void sortItems();
    juce::ThreadPool pool { 2 };
    juce::ThreadPool speechPool { 1 };   // one voice search at a time (it uses every core)
    std::shared_ptr<std::atomic<bool>> alive;
    friend struct Job;
    friend struct SpeechJob;
    friend struct SenseJob;
};

} // namespace mark
