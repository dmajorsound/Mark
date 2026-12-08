#pragma once
// MARK core: grading. Criteria with points, the automatic suggestion from the checks, grade (scale from the settings)
// or exercise points, pass rules and the late penalty. Plain C++, no JUCE.
#include "Preset.h"
#include <string>
#include <vector>

namespace mark {

// one step of the grade scale (Notenschlüssel): kept in the app settings, not in the preset
struct GradeStep {
    int grade = 1;
    std::string labelDe, labelEn;
    double minPercent = 0.0;   // lower limit, inclusive
    bool passed = true;
};
struct GradeScale {
    std::string name = "Austria 1-5";
    std::vector<GradeStep> steps;      // best first
    double roundPercentTo = 1.0;       // the percent is rounded to this before the grade is looked up (0 = no rounding)
    static GradeScale austrian();      // 1 from 90 %, 2 from 78 %, 3 from 64 %, 4 from 50 %, 5 below
    const GradeStep& stepFor(double percent) const;
};

// what Bernd decided for one submission (the suggestion is used where he set nothing)
struct ReviewInput {
    std::vector<double> points;        // per criterion; < 0 = take the suggestion
    double exercisePoints = -1.0;      // Points mode: the total Bernd gives; < 0 = take MARK's suggestion
    int lateDays = 0;
    bool waiveLate = false;
};

struct Result {
    std::vector<double> suggested, points;   // per criterion
    double total = 0, totalMax = 0;
    double percentRaw = 0;                   // before the late penalty
    double latePenaltyPercent = 0;
    double percent = 0;                      // after the late penalty (0..100)
    bool passed = false;
    std::vector<std::string> notPassedReasons;
    // Grade mode
    int grade = 0;
    std::string gradeLabelDe, gradeLabelEn;
    // Points mode: the points given (Bernd's, else the suggestion); percent then is these points of the maximum
    double exercisePoints = 0;
    double suggestedExercisePoints = 0;
    bool pointsGiven = false;          // Bernd typed the total
};

Result computeResult(const Grading& g, const GradeScale& scale, const std::vector<Check>& checks, Verdict qc, const ReviewInput& in);

std::string formatNumber(double v, int maxDecimals = 1);   // 8.5, 10, 7.25 -> "7.3"

} // namespace mark
