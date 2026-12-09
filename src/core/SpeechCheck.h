#pragma once
// M&E check (music and effects without dialogue): what was found and how it is judged.
// The search itself (Silero VAD -> Demucs vocals -> Whisper) is in src/speech; this part has no dependencies,
// so the judging and the singing test can be unit-tested.
#include <cstddef>
#include <string>
#include <vector>

namespace mark {

enum class Status;

// one stretch where a voice was found
struct SpeechHit {
    enum class Kind { Words, Walla, Singing };
    double t0 = 0.0, t1 = 0.0;     // seconds from the file start
    Kind kind = Kind::Walla;
    std::string text;              // what Whisper understood (Words), empty otherwise
    int words = 0;                 // understood words
    double confidence = 0.0;       // Whisper's mean token probability 0..1
    double vocalDb = -120.0;       // level of the separated voice (RMS dBFS)
    double heldShare = 0.0;        // sustainedPitchShare of the voice (singing holds notes)
    bool maybeSung = false;        // understood words, but the voice holds notes like singing: listen
    std::string language;          // "de", "en" ... (Whisper's guess)
};

struct MeResult {
    bool done = false;             // the search ran over the whole file
    std::string error;             // why it could not run (models missing ...), in English (translated where shown)
    bool needModels = false;       // the speech models are not downloaded yet
    double modelMegabytes = 0.0;   // ... and how big they are
    std::vector<SpeechHit> hits;   // Words and Walla; Singing is kept to explain, never judged
    double voiceSeconds = 0.0;     // time Silero VAD marked as voice
    int regions = 0;               // stretches separated and listened to
};

// Speech sense and grammar: every sentence Whisper understood, judged by a small local language model
struct SenseHit {
    enum class Verdict { Ok, Grammar, Nonsense, Unclear };
    double t0 = 0.0, t1 = 0.0;     // seconds from the file start
    std::string text;              // the sentence as Whisper heard it
    std::string language;          // "de", "en"
    Verdict verdict = Verdict::Ok;
    std::string reason;            // the model's short reason (in the language of the sentence)
    double confidence = 0.0;       // Whisper's mean token probability: low = maybe misheard, not the student's fault
};

struct SenseResult {
    bool done = false;
    std::string error;             // why it could not run, in English (translated where shown)
    bool needModels = false;       // the models are not downloaded yet
    double modelMegabytes = 0.0;
    std::vector<SenseHit> sentences;
    int flagged() const { int n = 0; for (auto& s : sentences) if (s.verdict == SenseHit::Verdict::Grammar || s.verdict == SenseHit::Verdict::Nonsense) ++n; return n; }
};

// a stretch of text Whisper heard (one of its segments), in file seconds
struct TimedText {
    double t0 = 0.0, t1 = 0.0;
    std::string text, language;
    double confidence = 0.0;
};
// Joins Whisper's segments and cuts them into sentences at . ! ? (not after abbreviations or numbers), at a pause of
// more than 1.5 s and at a change of language. Times inside a segment are spread by the characters. Sentences under
// three words are dropped (a "Yes." has nothing to judge).
std::vector<SenseHit> splitSentences(const std::vector<TimedText>& segments);

// Parses the language model helper's answer for one sentence: one line "OK", "GRAMMAR: <reason>" or
// "NONSENSE: <reason>" (anything else: Unclear). Plain function so it can be unit-tested.
SenseHit::Verdict parseSenseVerdict(const std::string& answer, std::string& reason);

// How strict the M&E check is (per preset):
//   0 lenient: only clearly understandable sentences fail; walla is ignored
//   1 normal:  understandable words fail; walla is a note (Info)
//   2 strict:  every voice-like stretch fails, walla included
// Returns the status for one hit; Status::Pass means "not reported".
Status meStatus(const SpeechHit& h, int sensitivity);

// Singing or speaking? The share of the voiced time a separated voice (mono, fs) spends on held notes:
// pitch steady within half a semitone for at least 150 ms. Speech glides and rarely holds a pitch; singing holds it.
// Returns 0..1 (0 when there is no voiced time).
double sustainedPitchShare(const float* x, size_t n, double fs);
constexpr double kSingingShare = 0.40;   // above: singing (left alone in an M&E)

// Whisper's typical inventions on noise and music ("Thank you.", subtitle credits ...): never counted as words
bool isWhisperFiller(const std::string& text);

} // namespace mark
