#pragma once
// Settings › Sheets: the layout editor for the feedback sheet and the QC report. Blocks on/off, their order
// (drag), width (full, 2/3, 1/2, 1/3) and each block's own title, text, size and colours; fonts with their sizes,
// colours, logo, header and footer text, paper, HTML and/or PDF;
// templates (save as, rename, delete, reset). A live preview shows the PDF as it will come out.
#include "Settings.h"
#include "SheetLayout.h"

namespace mark {

std::unique_ptr<juce::Component> makeSheetsPage(SettingsHost& host);

// an example submission for the preview when no file is loaded (Teaching: a student's mix; Studio: a master)
Item sampleItemForSheets(bool studio);

// tests: where there is no PDF writer (Linux), the snapshot renders the preview pages itself
int& sheetEditorStartBlockForTests();   // tests: the block open in the block editor (-1: none)
void setSheetPreviewRendererForTests(std::function<bool(const juce::String& html, const SheetLayout&, std::vector<juce::Image>& pages)> f);

} // namespace mark
