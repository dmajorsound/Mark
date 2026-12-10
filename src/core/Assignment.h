#pragma once
// MARK core: reads an assignment text (as the students got it in Moodle) and draws the delivery rules and the
// grading criteria from it: sample rate, bit depth, channels, loudness, true peak, length, what is handed in,
// and lines such as "Mix: 8 points". Rules of thumb on the wording (German and English), no language model:
// what it finds is a first draft that Bernd corrects in the criteria window.
#include "Preset.h"
#include <string>
#include <vector>

namespace mark {

struct AssignmentDraft {
    double sampleRate = -1.0;       // -1 = not named
    int bits = -1, channels = -1, stereoFormat = -1, material = -1;
    bool hasLufs = false, hasTruePeak = false, me = false;
    double lufs = 0.0, truePeak = 0.0;
    double lengthSec = -1.0;        // an exact length; -1 = none (or only a range, see lengthNote)
    bool lengthIsRange = false;
    double totalPoints = -1.0;
    std::vector<Criterion> criteria;
    std::vector<std::string> found;   // what was read, one line each, in MARK's language
    bool empty() const { return found.empty(); }
};

AssignmentDraft parseAssignment(const std::string& text);
// puts what was found into the preset; everything else stays as it is
void applyAssignment(const AssignmentDraft& d, Preset& p);

} // namespace mark
