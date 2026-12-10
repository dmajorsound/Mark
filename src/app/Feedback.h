#pragma once
#include "SheetLayout.h"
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

// the sheet's blocks, and the whole page in a layout (nullptr: the active layout from the settings)
SheetContent feedbackContent(const Item& it, const Preset& preset, const FeedbackInfo& info, const SheetLayout& layout);
juce::String feedbackHtml(const Item& it, const Preset& preset, const FeedbackInfo& info, const SheetLayout* layout = nullptr);
// "<file>_feedback.html" (the pattern is in the layout); oneFolder (all sheets together): "<Last>_<First>_<file>_feedback.html" if the name lacks the student
juce::String feedbackFileName(const Item& it, const juce::String& lang, bool oneFolder = false, const SheetLayout* layout = nullptr);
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

// the exercise's name (Moodle's worksheet, else the preset)
juce::String exerciseName(Library& lib);
// the class report: numbers, what went wrong most often, what to teach next, everyone in a table (names can be hidden)
juce::String statisticsHtml(Library& lib, const FeedbackInfo& info, const juce::String& exercise);
// the course over several exercises (the students of the list, from the history of the Moodle exports)
juce::String courseProgressHtml(Library& lib, const FeedbackInfo& info);
// writes "<exercise>_feedback" into the parent folder (exercise: from the worksheet name, else the preset)
MoodleExportResult exportForMoodle(Library& lib, const FeedbackInfo& info, const juce::File& parent);

} // namespace mark
