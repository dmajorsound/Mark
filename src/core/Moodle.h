#pragma once
// MARK core: Moodle. Names from "Download all submissions" (folders "Lena Huber_106181_assignsubmission_file_" or
// file names with that prefix), and the offline grading worksheet (CSV), read and written back with only the
// grade and the feedback comment changed. Plain C++, no JUCE.
#include <string>
#include <vector>

namespace mark {

struct MoodleName {
    bool ok = false;
    std::string fullName;   // "Lena Huber" (as in Moodle; "Participant" when graded anonymously)
    std::string id;         // "106181"
    std::string prefix;     // "Lena Huber_106181_assignsubmission_file_": the folder name Moodle expects back
};

// looks at every part of a path (folders and the file name) for Moodle's pattern
MoodleName parseMoodlePath(const std::vector<std::string>& pathParts);

// "Lena Huber" -> last "Huber", first "Lena"; "Anna Maria Müller-Lang" -> "Müller-Lang", "Anna Maria"
// lastNameFirst: the school's Moodle writes "Huber Lena" (see nameOrderVote): the first word is the last name
void splitName(const std::string& fullName, std::string& first, std::string& last, bool lastNameFirst = false);
// Which way round does Moodle write the names? Students name their files "Lastname_Firstname_Exercise": a file that
// starts with the first word of the Moodle name says "last name first" (+1), one that starts with its last word says
// "first name first" (-1); 0 when the file name tells nothing.
int nameOrderVote(const std::string& fullName, const std::string& fileName);

std::vector<std::vector<std::string>> parseCsv(const std::string& text);
std::string writeCsv(const std::vector<std::vector<std::string>>& rows);   // every field quoted, like Moodle

struct Worksheet {
    std::vector<std::vector<std::string>> rows;   // rows[0] = header
    bool bom = false;
    int colId = -1, colName = -1, colEmail = -1, colStatus = -1, colGrade = -1, colMax = -1, colFeedback = -1, colModified = -1;
    bool load(const std::string& text);           // false: not a Moodle grading worksheet
    static std::string idOf(const std::string& identifier);   // "Participant 106181" / "Teilnehmer/in106181" -> "106181"
    int rowFor(const std::string& id) const;      // -1 if not there
    std::string field(int row, int col) const;
    void set(int row, int col, const std::string& value);
    std::string text() const;
    double maxGrade() const;                      // the first numeric "Maximum grade", 0 if none
};

} // namespace mark
