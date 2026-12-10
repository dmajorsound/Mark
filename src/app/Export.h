#pragma once
// Export of one or several submissions: the REAPER marker CSV and the QC report (HTML and/or PDF, as the sheet
// layout in the settings says). File names: <name>.csv (markers), <name>.html / .pdf (report), <name>_QC.csv; <name> comes from the layout's file name pattern
// (standard "{file}_feedback": the submission's name and "_feedback").
#include "Library.h"
#include "SheetLayout.h"

namespace mark {

enum class ExportWhat { Markers, Report, Both, QcList };

// the QC report: its blocks, and the whole page in a layout (nullptr: the active layout from the settings)
SheetContent reportContent(const Item& it, const Preset& preset, double fps, const SheetLayout& layout);
juce::String reportHtml(const Item& it, const Preset& preset, double fps, const SheetLayout* layout = nullptr);
// the QC list for a spreadsheet: every finding with timecode in / out, status and note (also the whole-file checks)
juce::String qcListCsv(const Item& it, double fps);
juce::File qcListFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout = nullptr);

// the name of the files for a submission, without ending: the layout's pattern filled in ({file} {student} {first} {last} {date}).
// The submission's name loses Moodle's prefix; oneFolder (all together in one folder): the student's name goes in front
// when the file's name lacks it, so two "Mix.wav" do not land on the same name.
juce::String exportBaseName(const Item& it, const SheetLayout& layout, bool oneFolder = false);

juce::File markersFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout = nullptr);
juce::File reportFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout = nullptr);

// writes the files of every ready item into the folder; returns how many files were written
int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error);

} // namespace mark
