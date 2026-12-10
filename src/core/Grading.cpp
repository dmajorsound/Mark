#include "I18n.h"
#include "Grading.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

GradeScale GradeScale::austrian() {
    GradeScale s;
    s.steps = {
        { 1, "Sehr gut", "Excellent", 90.0, true },
        { 2, "Gut", "Good", 78.0, true },
        { 3, "Befriedigend", "Satisfactory", 64.0, true },
        { 4, "Genügend", "Sufficient", 50.0, true },
        { 5, "Nicht genügend", "Insufficient", 0.0, false },
    };
    return s;
}

const GradeStep& GradeScale::stepFor(double percent) const {
    static const GradeStep none { 0, "-", "-", 0.0, false };
    if (steps.empty()) return none;
    double p = percent;
    if (roundPercentTo > 0) p = std::round(p / roundPercentTo) * roundPercentTo;
    for (const auto& s : steps) if (p + 1e-9 >= s.minPercent) return s;
    return steps.back();
}

Grading Grading::standard() {
    Grading g;
    g.criteria = {
        { N("Technical"), 40.0, { "rate", "bits", "channels", "length", "lufs", "tp", "clip", "gaps", "stereo", "stfmt", "phase", "sync", "syncpop", "session", "layout", "lfe", "center", "surrounds", "front", "downmix", "data", "me" } },
        { N("Sound design"), 30.0, {} },
        { N("Overall impression"), 30.0, {} },
    };
    return g;
}

Result computeResult(const Grading& g, const GradeScale& scale, const std::vector<Check>& checks, Verdict qc, const ReviewInput& in) {
    Result r;
    const size_t n = g.criteria.size();
    r.suggested.assign(n, 0.0);
    r.points.assign(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        const Criterion& c = g.criteria[i];
        double s = c.maxPoints;
        for (const auto& k : checks) {
            if (std::find(c.checks.begin(), c.checks.end(), k.id) == c.checks.end()) continue;
            if (k.status == Status::Warn) s -= g.warnDeduct;
            if (k.status == Status::Fail) s -= g.failDeduct;
        }
        r.suggested[i] = std::max(0.0, s);
        const double given = i < in.points.size() ? in.points[i] : -1.0;
        r.points[i] = given >= 0 ? std::min(given, c.maxPoints) : r.suggested[i];
        r.total += r.points[i];
        r.totalMax += c.maxPoints;
    }
    r.percentRaw = r.totalMax > 0 ? 100.0 * r.total / r.totalMax : 0.0;
    if (in.lateDays > 0 && !in.waiveLate)
        r.latePenaltyPercent = std::min(g.lateMaxPercent, g.latePercentPerDay * in.lateDays);
    r.percent = std::max(0.0, r.percentRaw - r.latePenaltyPercent);

    // pass rules
    r.passed = true;
    if (r.percent + 1e-9 < g.passPercent) {
        r.passed = false;
        char b[96]; std::snprintf(b, sizeof b, tr("below the pass limit (%s %% of %s %%)"), formatNumber(r.percent).c_str(), formatNumber(g.passPercent).c_str());
        r.notPassedReasons.push_back(b);
    }
    if (g.blockingFailFails && qc == Verdict::NeedsCorrection) { r.passed = false; r.notPassedReasons.push_back(tr("needs correction (QC)")); }
    if (g.minPercentPerCriterion > 0)
        for (size_t i = 0; i < n; ++i)
            if (g.criteria[i].maxPoints > 0 && 100.0 * r.points[i] / g.criteria[i].maxPoints + 1e-9 < g.minPercentPerCriterion) {
                r.passed = false; r.notPassedReasons.push_back(trf("{1} below the minimum", tr(g.criteria[i].name)));
            }

    // grade or exercise points
    if (g.mode == Grading::Mode::Points) {
        // the suggestion from the criteria (late days included), rounded; Bernd's own total wins
        double sug = g.pointsMax * r.percent / 100.0;
        if (g.pointsRounding > 0) sug = std::round(sug / g.pointsRounding) * g.pointsRounding;
        r.suggestedExercisePoints = std::min(g.pointsMax, std::max(0.0, sug));
        r.pointsGiven = in.exercisePoints >= 0;
        r.exercisePoints = r.pointsGiven ? std::min(g.pointsMax, in.exercisePoints) : r.suggestedExercisePoints;
        // what is shown and exported is these points: 5 of 5 is 100 %, whatever the criteria said
        r.percent = g.pointsMax > 0 ? 100.0 * r.exercisePoints / g.pointsMax : 0.0;
        // the pass rule of points mode replaces the percent rule
        r.passed = true;
        r.notPassedReasons.clear();
        if (r.exercisePoints + 1e-9 < g.passPoints) {
            r.passed = false;
            r.notPassedReasons.push_back(trf("below {1} points", formatNumber(g.passPoints)));
        }
        if (g.blockingFailFails && qc == Verdict::NeedsCorrection) { r.passed = false; r.notPassedReasons.push_back(tr("needs correction (QC)")); }
        return r;
    }
    if (g.mode == Grading::Mode::Grade) {
        const GradeStep* st = &scale.stepFor(r.percent);
        // a pass limit above the scale's own moves only the limit between passed and not passed
        if (!r.passed && st->passed) for (const auto& s : scale.steps) if (!s.passed) { st = &s; break; }
        r.grade = st->grade; r.gradeLabelDe = st->labelDe; r.gradeLabelEn = st->labelEn;
        if (r.passed && !st->passed) r.passed = false;
    }
    return r;
}

std::string formatNumber(double v, int maxDecimals) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", maxDecimals, v);
    std::string s = b;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

} // namespace mark
