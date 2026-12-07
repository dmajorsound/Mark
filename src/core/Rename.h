#pragma once
// Batch renaming of the loaded files, before the analysis: a list of rules applied in order to each name
// (without its extension). Pure functions, so the preview and the tests see exactly what will happen on disk.
#include <string>
#include <vector>

namespace mark {

struct RenameRule {
    enum class Type {
        TrimStart,      // cut n characters at the front
        TrimEnd,        // cut n characters at the end (before the extension)
        RemoveMoodle,   // "Lena Huber_106181_assignsubmission_file_Mix" -> "Mix" (the student stays known to MARK)
        Replace,        // find -> with (all places); with wildcards: * any text, ? one character
        Prefix,         // text at the front
        Suffix,         // text at the end
        Number,         // counter at the front or end: 01, 02 ... in the order of the list
        Schema          // the whole name from building blocks: {name} {last} {first} {id} {n} {date} {folder}
    };
    Type type = Type::TrimStart;
    int count = 0;                  // TrimStart / TrimEnd: characters; Number: first number
    int digits = 2;                 // Number: at least this many digits
    bool atEnd = false;             // Number: at the end instead of the front
    bool matchCase = false;         // Replace
    bool wildcards = false;         // Replace: * and ?
    std::string text, with;         // Replace: find/with; Prefix/Suffix: text; Number: separator; Schema: pattern
    bool enabled = true;
};

// what a name can be built from (filled per file by the app)
struct RenameInput {
    std::string name;               // the current name without extension
    std::string ext;                // ".wav"
    std::string last, first, id;    // the student (Moodle), empty if unknown
    std::string date;               // the file's date, 2026-12-07
    std::string folder;             // the name of the folder it is in
};

struct RenamePlan {
    std::string from, to;           // file names with extension
    bool changed = false;
    bool collision = false;         // a counter was added because another file would have the same name
    bool empty = false;             // the rules left nothing: kept the old name
    int parts = 0;                  // split mono set: the number of files renamed together (app)
};

// one name through all rules (index = position in the list, for Number and {n})
std::string applyRules(const std::vector<RenameRule>& rules, const RenameInput& in, int index);

// all names, unique within the folder: equal results get _2, _3 ... (names already taken by files that are not
// renamed count too: `taken` holds them, lower case)
// `index`: each file's position in the whole list (for Number and {n}); empty = 0, 1, 2 ...
std::vector<RenamePlan> planRenames(const std::vector<RenameRule>& rules, const std::vector<RenameInput>& in,
                                    const std::vector<std::string>& taken = {}, const std::vector<int>& index = {});

// characters no file name may have on macOS or Windows (/ \ : * ? " < > |) become "_", trailing dots and spaces go
std::string safeFileName(const std::string& s);

// a short line for the rule list: "Cut 4 at the front", "Replace "_final" with """ ...
std::string describe(const RenameRule& r);

} // namespace mark
