#pragma once
// What each student got in earlier exercises, so the next review starts with it: "Last time (Ex 2, 12.11.):
// too loud, true peak · 3 of 5". Kept in <data folder>/history.json, written when an exercise is exported for Moodle.
// Only students with a name from Moodle (the file names change from exercise to exercise).
#include "Library.h"

namespace mark {

struct HistoryEntry {
    juce::String exercise, date;        // date as dd.mm.yyyy
    juce::String qc, result;            // "Approved with notes", "3 of 5" / "Grade 2"
    juce::StringArray issues;           // the warnings and fails, short names
    double percent = -1.0;              // the result in percent (-1: not graded, e.g. needs correction)
    bool correction = false;            // QC: needs correction
};

juce::String historyKey(const Item& it);   // "" when the student has no name from Moodle
// the entries of this student, newest first; the exercise given (the current one) is left out
std::vector<HistoryEntry> historyOf(const Item& it, const juce::String& currentExercise);
// writes or replaces the entry of this exercise for the student (at most 30 per student are kept)
void recordHistory(const Item& it, const HistoryEntry& e);
// every entry of this student, oldest first (the current exercise included)
std::vector<HistoryEntry> fullHistoryOf(const Item& it);

// how a student is addressed on the sheet: the call name set for this review, else the one saved for the student (names.json,
// kept from earlier exercises), else the first name from Moodle ("" without a name)
juce::String greetingName(const Item& it);
// saves (or, with an empty text, forgets) the call name of the student for the next exercises
void saveCallName(const Item& it, const juce::String& name);

} // namespace mark
