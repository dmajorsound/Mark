#pragma once
// Export of one or several submissions: the REAPER marker CSV and the QC report (HTML and/or PDF, as the sheet
// layout in the settings says). File names: <submission>_markers.csv, <submission>_report.html, <submission>_QC.csv.
#include "Library.h"
#include "SheetLayout.h"

namespace mark {

enum class ExportWhat { Markers, Report, Both, QcList };

// the QC report: its blocks, and the whole page in a layout (nullptr: the active layout from the settings)
SheetContent reportContent(const Item& it, const Preset& preset, double fps, const SheetLayout& layout);
juce::String reportHtml(const Item& it, const Preset& preset, double fps, const SheetLayout* layout = nullptr);
// the QC list for a spreadsheet: every finding with timecode in / out, status and note (also the whole-file checks)
juce::String qcListCsv(const Item& it, double fps);
juce::File qcListFileFor(const Item& it, const juce::File& folder);

juce::File markersFileFor(const Item& it, const juce::File& folder);
juce::File reportFileFor(const Item& it, const juce::File& folder);

// writes the files of every ready item into the folder; returns how many files were written
int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error);

} // namespace mark
