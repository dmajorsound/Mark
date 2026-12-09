#pragma once
// The Grade tab of the right column: QC verdict, the points (Points mode: one total, e.g. 4 of 5; Grade mode: points
// per criterion; MARK's suggestion until Bernd types a value), late days, the result (points or grade, passed or not)
// and the feedback text with the spell check.
#include "Library.h"
#include "Lang.h"
#include "SpellCheck.h"
#include "Theme.h"

namespace mark {

// a text editor that underlines misspelled words (red, wavy) and offers suggestions on right-click
class SpellEditor : public juce::TextEditor, private juce::Timer {
public:
    SpellEditor();
    std::function<juce::String()> language;      // "de" / "en"
    std::function<void()> onEdited;
    void recheck() { startTimer(10); }
    int misses() const { return ranges.size(); }
    void paintOverChildren(juce::Graphics&) override;
    void addPopupMenuItems(juce::PopupMenu&, const juce::MouseEvent*) override;
    void performPopupMenuAction(int) override;
private:
    void timerCallback() override;
    juce::Array<juce::Range<int>> ranges;
    juce::StringArray menuSuggestions;
    juce::Range<int> menuRange;
};

class GradePanel : public juce::Component {
public:
    explicit GradePanel(Library& l);
    void refresh();                               // the selected file changed (or its analysis / the preset)
    void resized() override;
    void paint(juce::Graphics&) override;
    std::function<void()> onChanged;              // a value changed (worklist and footer update)
    std::function<juce::String()> feedbackLanguage;
    SpellEditor& commentEditor() { return content.comment; }
    std::function<void()> onEditPhrases;          // "Edit the phrases ..." in the phrases menu: Settings > Texts

private:
    struct Content : juce::Component {
        Content(GradePanel& o) : owner(o) {}
        void paint(juce::Graphics&) override;
        void resized() override;
        int preferredHeight(int width) const;
        GradePanel& owner;
        juce::TextButton qcButtons[3];
        juce::OwnedArray<juce::TextEditor> points;    // Grade mode: points per criterion
        juce::TextEditor total;                       // Points mode: the points given (empty = MARK's suggestion)
        bool pointsMode() const;
        juce::TextEditor late;
        juce::TextButton waive { T("Waive") };
        SpellEditor comment;
        juce::TextButton fixTypos { T("Fix typos") };   // autocorrect the feedback text (Cmd+Z takes it back)
        juce::TextButton phrasesBtn { T("Phrases") };   // ready sentences per criterion (Settings > Texts)
        juce::String fixNote;                        // "4 corrections" for a moment
        juce::Rectangle<int> qcLabel, qcNote, critLabel, lateLabel, resultBox, commentLabel, totalRow;
        std::vector<juce::Rectangle<int>> critRows;
    };
    void rebuildCriteria();
    void showPhrases();
    void changed();
    Library& lib;
    juce::Viewport viewport;
    Content content { *this };
    bool loading = false;
    int criteriaFor = -1;
};

} // namespace mark
