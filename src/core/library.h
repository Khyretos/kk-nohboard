// The folder with keyboards: <category>/<name>/keyboard.json, with styles (*.style) next to it,
// pictures in <category>/images and styles for every keyboard in global/.
#pragma once
#include "model.h"

#include <string>
#include <vector>

namespace kk {

struct Entry {
    std::string category, name;
    std::vector<std::string> styles;
};

class Library {
public:
    explicit Library(fs::path root) : root_(std::move(root)) { scan(); }

    void scan();
    const std::vector<Entry>& entries() const { return entries_; }
    const std::vector<std::string>& globalStyles() const { return global_; }
    std::vector<std::string> categories() const;
    const Entry* find(const std::string& category, const std::string& name) const;

    // Whether there is something under this name, also when it was put there after scan() or, where the
    // system sees no difference, with other capitals.
    bool taken(const std::string& category, const std::string& name) const;
    bool styleTaken(const std::string& category, const std::string& name, const std::string& style, bool global) const;
    std::string freeStyle(const std::string& category, const std::string& name, const std::string& wanted) const; // "wanted 2" when it is taken

    const fs::path& root() const { return root_; }
    fs::path layoutFile(const std::string& category, const std::string& name) const;
    fs::path styleFile(const std::string& category, const std::string& name, const std::string& style, bool global) const;

    // Puts a folder from somewhere else in the library. Returns how many keyboards were found.
    // What is here stays: something else with the same name gets a number behind it.
    // incomplete: something couldn't be copied, for example because the disk is full.
    int import(const fs::path& from, bool* incomplete = nullptr);

private:
    fs::path root_;
    std::vector<Entry> entries_;
    std::vector<std::string> global_;
};

// Where a picture named in a style is: next to the layout's category, next to the style, or nowhere (empty).
fs::path findImage(const fs::path& root, const std::string& category, const std::string& keyboard, const std::string& image);

// A name that is safe as a file or folder name on every system.
std::string fileName(const std::string& wanted);

// Copies a picture into a folder. Returns the name it has there: another one when there is a different
// picture with that name.
std::string addPicture(const fs::path& picture, const fs::path& folder);

// Unpacks the keyboards that come with the program. Files that are already there are never touched.
int unpackMissing(const unsigned char* tgz, size_t size, const fs::path& to);

struct Settings {
    // The names in the file are those of the original program and of the first version of this one.
    int mouseSensitivity = 50, scrollHold = 50, pressHold = 0, capitalization = 0;
    bool shiftForSymbols = true, shiftForLetters = false;
    std::string category = "Normal", keyboard = "us_qwerty", style = "dark";
    bool globalStyle = false;
    std::string windowTitle = "KK NohBoard";
    int x = -1, y = -1; // -1: let the system choose
    bool hasPosition = false;

    // New in this version
    enum Background { FromStyle, Transparent, OwnColor };
    int background = FromStyle;
    Color ownColor{0, 255, 0};
    int scale = 100;
    bool frame = false, onTop = true, clickThrough = false;
    int mousePointer = 0; // 0 dot, 1 arrow
    bool scrollCount = false;
    std::string theme = "kompas-dark"; // "own": made from these colours
    Color themeBackground{29, 29, 27}, themeAccent{243, 148, 31}, themeButton{92, 57, 142};
    bool animations = true;
    bool firstRun = true;
#ifdef __linux__
    bool tray = false; // needs GTK there and wakes the program 20 times a second
#else
    bool tray = true;
#endif
    std::vector<int> panelKeys{0xA2, 0xA4, 'K'};

    bool prompts = false;
    bool promptTyping = false; // also show plain letters, not only shortcuts
    int promptSeconds = 2, promptSize = 40, promptLines = 3; // lines: how many are shown together
    bool promptRow = false; // next to each other instead of below each other
    int promptPlace = 7;    // 0-8: left to right, top to bottom; 9: where it was dragged to
    int promptX = 0, promptY = 0;
    Color promptKey{92, 57, 142}, promptText{255, 255, 255}, promptEdge{243, 148, 31};
    int promptPlate = 60; // how dark it is behind the keys, in percent

    Json extra = Json::object();

    static Settings parse(const std::string& text);
    std::string dump() const;
};

} // namespace kk
