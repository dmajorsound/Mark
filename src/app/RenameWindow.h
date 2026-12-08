#pragma once
#include "Lang.h"
// Batch renaming before the analysis: rules on the left (applied in order), the preview Old -> New on the right,
// templates (named rule sets) on top. Renames the files on disk; Undo puts the last batch back.
#include "Library.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace mark {

class RenameView : public juce::Component, private juce::ListBoxModel {
public:
    RenameView(Library& lib, std::vector<int> items);
    ~RenameView() override;
    void setItems(std::vector<int> items);           // the files the rules apply to
    std::function<void()> onClose;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

    // (tests) rules as a template would set them
    void setRulesForTests(std::vector<RenameRule> r) { rules = std::move(r); selected = rules.empty() ? -1 : 0; rebuildEditor(); update(); }

private:
    // the preview list
    int getNumRows() override { return (int)plans.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selectedRow) override;

    void update();               // plans again, preview and button
    void rebuildEditor();        // the fields of the selected rule
    void addRule(RenameRule::Type t);
    void loadTemplates();
    void saveTemplates();
    void applyTemplate(int i);
    juce::Rectangle<int> rulesArea() const;
    juce::Rectangle<int> editorArea() const;

    Library& lib;
    std::vector<int> items;
    std::vector<RenameRule> rules;
    int selected = -1;
    std::vector<RenamePlan> plans;
    int changing = 0, counters = 0, empties = 0;
    bool messageIsError = false;   // the message line in red

    juce::ComboBox templates;
    juce::TextButton saveTpl { T("Save as template") }, delTpl { T("Delete") };
    juce::TextButton addBtn { T("Add rule") }, upBtn { T("Up") }, downBtn { T("Down") }, removeBtn { T("Remove") };
    juce::TextButton undoBtn { T("Undo last rename") }, renameBtn { T("Rename") }, closeBtn { T("Close") };
    juce::ListBox preview { "preview", this };
    juce::OwnedArray<juce::Component> fields;        // the selected rule's editors
    struct Tpl { juce::String name; std::vector<RenameRule> rules; };
    std::vector<Tpl> tpls;
    juce::String message;                            // after renaming: "12 files renamed" / errors
};

class RenameWindow : public juce::DocumentWindow {
public:
    RenameWindow(Library& lib, std::vector<int> items);
    void closeButtonPressed() override { setVisible(false); }
    RenameView& view() { return *rv; }
private:
    RenameView* rv;
};

// rules <-> JSON (templates)
juce::var rulesToVar(const std::vector<RenameRule>& r);
std::vector<RenameRule> rulesFromVar(const juce::var& v);

} // namespace mark
