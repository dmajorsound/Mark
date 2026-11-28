#pragma once
// The feedback sheet for the student (a friendly, printable web page in German or English) and the export back to
// Moodle: the filled grading worksheet, a ZIP with one folder per student (Moodle's folder names) and a course
// overview for Bernd.
#include "Library.h"

namespace mark {

struct FeedbackInfo {
    juce::String lang = "de";        // "de" / "en"
    juce::String teacher, course;
    double fps = 25.0;
};

juce::String feedbackHtml(const Item& it, const Preset& preset, const FeedbackInfo& info);
juce::String feedbackFileName(const Item& it, const juce::String& lang);   // Feedback_Huber_Lena.html
// the short text for Moodle's "Feedback comments" column
juce::String moodleComment(const Item& it, const Preset& preset, const FeedbackInfo& info);
// the value for Moodle's "Grade" column ("" = no grade, e.g. "needs correction")
juce::String moodleGrade(const Item& it, const Preset& preset);

struct MoodleExportResult {
    juce::File folder;
    int students = 0, graded = 0, withoutMoodle = 0, notInWorksheet = 0, notReady = 0;
    bool worksheetWritten = false;
    juce::String warning;
};

// writes "MARK Export <name> <date>" into the parent folder
MoodleExportResult exportForMoodle(Library& lib, const FeedbackInfo& info, const juce::File& parent);

} // namespace mark
