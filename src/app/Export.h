#pragma once
// Export of one or several submissions: the REAPER marker CSV and the QC report (HTML, opens in every browser and
// prints to PDF). File names: <submission>_MARK_markers.csv, <submission>_MARK_report.html.
#include "Library.h"

namespace mark {

enum class ExportWhat { Markers, Report, Both };

juce::String reportHtml(const Item& it, const Preset& preset, double fps);

juce::File markersFileFor(const Item& it, const juce::File& folder);
juce::File reportFileFor(const Item& it, const juce::File& folder);

// writes the files of every ready item into the folder; returns how many files were written
int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error);

} // namespace mark
