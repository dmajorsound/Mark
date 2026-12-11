// Systems without a picture and sound recogniser in MARK yet: the switch "AI picture" finds nothing.
#include "SceneAI.h"
#include "I18n.h"

namespace mark::sceneai {

bool available() { return false; }
bool pictureLabels(const std::string&, std::vector<SceneFrame>& out, std::string& error, const std::atomic<bool>*, double) {
    out.clear(); error = N("The picture recognition needs macOS."); return false;
}
bool soundLabels(const Audio&, std::vector<SoundWindow>& out, std::string& error, const std::atomic<bool>*) {
    out.clear(); error = N("The sound recognition needs macOS."); return false;
}

} // namespace mark::sceneai
