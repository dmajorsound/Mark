#pragma once
// Export of one or several submissions: the REAPER marker CSV and the QC report (HTML, opens in every browser and
// prints to PDF). File names: <submission>_markers.csv, <submission>_report.html, <submission>_QC.csv.
#include "Library.h"

namespace mark {

enum class ExportWhat { Markers, Report, Both, QcList };

juce::String reportHtml(const Item& it, const Preset& preset, double fps);
// the QC list for a spreadsheet: every finding with timecode in / out, status and note (also the whole-file checks)
juce::String qcListCsv(const Item& it, double fps);
juce::File qcListFileFor(const Item& it, const juce::File& folder);

juce::File markersFileFor(const Item& it, const juce::File& folder);
juce::File reportFileFor(const Item& it, const juce::File& folder);

// writes the files of every ready item into the folder; returns how many files were written
int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error);

} // namespace mark
