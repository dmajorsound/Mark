#include "Lang.h"
#include "MarkData.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace mark {

void loadLanguageTable() {
    static bool done = false;
    if (done) return;
    done = true;
    loadTranslations(std::string(MarkData::de_txt, (size_t)MarkData::de_txtSize));
}

// MARK's settings file (the same as MainComponent's): the language is needed before the first window is built
static juce::PropertiesFile::Options settingsOptions() {
    juce::PropertiesFile::Options o;
    o.applicationName = "MARK"; o.folderName = "dmajorsound"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";   // i18n: no
    return o;
}

void initLanguageFromSettings() {
    loadLanguageTable();
    juce::PropertiesFile f(settingsOptions());
    setLanguage(f.getValue("language", "de") == "en" ? Lang::En : Lang::De);   // German unless English was chosen
}

static juce::String swap(const juce::String& s, Lang to) { return juce::String::fromUTF8(retranslate(s.toStdString(), to).c_str()); }

void retranslateTree(juce::Component& c, Lang to) {
    if (auto* b = dynamic_cast<juce::Button*>(&c)) { const auto t = b->getButtonText(); if (t.isNotEmpty()) b->setButtonText(swap(t, to)); }
    else if (auto* l = dynamic_cast<juce::Label*>(&c)) { if (!l->isBeingEdited()) l->setText(swap(l->getText(), to), juce::dontSendNotification); }
    else if (auto* cb = dynamic_cast<juce::ComboBox*>(&c)) {
        for (int i = 0; i < cb->getNumItems(); ++i) cb->changeItemText(cb->getItemId(i), swap(cb->getItemText(i), to));
        if (cb->getSelectedId() == 0 && cb->getText().isNotEmpty()) cb->setText(swap(cb->getText(), to), juce::dontSendNotification);
    }
    if (auto* w = dynamic_cast<juce::TopLevelWindow*>(&c)) w->setName(swap(w->getName(), to));
    for (auto* ch : c.getChildren()) retranslateTree(*ch, to);
    c.repaint();
}

void retranslateAllWindows(Lang to) {
    auto& d = juce::Desktop::getInstance();
    for (int i = 0; i < d.getNumComponents(); ++i)
        if (auto* c = d.getComponent(i)) retranslateTree(*c, to);
}

} // namespace mark
