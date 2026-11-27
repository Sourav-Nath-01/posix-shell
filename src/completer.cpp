// Finds TAB completions. See completer.h.
#include "completer.h"
#include "utils.h"
#include <algorithm>
#include <cstdlib>
#include <dirent.h>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
using namespace std;

// Characters that end a word: spaces and the operators ; | & < >
static bool isWordBreak(char c) {
    return c == ' ' || c == '\t' || c == ';' || c == '|' || c == '&' || c == '<' || c == '>';
}

// After these characters a new command starts: "ls | gr<TAB>" completes a command.
static bool isCommandSeparator(char c) {
    return c == ';' || c == '|' || c == '&';
}

static bool isFolder(const string& path) {
    struct stat info;
    if (stat(path.c_str(), &info) != 0) {
        return false;
    }
    return S_ISDIR(info.st_mode);
}

Completer::Completer(const BuiltinRegistry& builtinRegistry) : builtins(builtinRegistry) {
}

vector<string> Completer::complete(const string& line, size_t cursor, size_t& wordStart) const {
    // The word being completed starts after the last space or operator before the cursor.
    wordStart = cursor;
    while (wordStart > 0 && !isWordBreak(line[wordStart - 1])) {
        wordStart--;
    }
    string word = line.substr(wordStart, cursor - wordStart);

    // It is a command name if it is the first word, or comes right after | ; or &
    size_t i = wordStart;
    while (i > 0 && (line[i - 1] == ' ' || line[i - 1] == '\t')) {
        i--;
    }
    bool isCommandName = (i == 0) || isCommandSeparator(line[i - 1]);

    // "./run.sh" or "bin/tool" are paths, so they complete as files even as a command name.
    bool looksLikePath = (word.find('/') != string::npos);

    if (isCommandName && !looksLikePath) {
        vector<string> commands = findCommands(word);
        if (!commands.empty()) {
            return commands;
        }
    }
    return findFiles(word);
}

// All builtins and programs in $PATH whose names start with `prefix`.
vector<string> Completer::findCommands(const string& prefix) const {
    set<string> found;   // a set keeps the names sorted and without duplicates

    vector<string> builtinNames = builtins.names();
    for (const string& name : builtinNames) {
        if (startsWith(name, prefix)) {
            found.insert(name);
        }
    }

    // $PATH is a list of folders separated by ':', e.g. "/usr/local/bin:/usr/bin:/bin"
    const char* pathVariable = getenv("PATH");
    if (pathVariable == nullptr) {
        pathVariable = "";
    }
    stringstream folderList(pathVariable);
    string folderPath;

    while (getline(folderList, folderPath, ':')) {
        DIR* folder = opendir(folderPath.c_str());
        if (folder == nullptr) {
            continue;
        }
        struct dirent* item = readdir(folder);
        while (item != nullptr) {
            string name = item->d_name;
            if (name != "." && name != ".." && startsWith(name, prefix)) {
                string fullPath = folderPath + "/" + name;
                bool isExecutable = (access(fullPath.c_str(), X_OK) == 0);
                if (isExecutable) {
                    found.insert(name);
                }
            }
            item = readdir(folder);
        }
        closedir(folder);
    }

    return vector<string>(found.begin(), found.end());
}

// Files and folders whose names start with `prefix`. The prefix may include a
// folder: "src/ma" looks in "src/" for names starting with "ma".
// Folders get a "/" at the end, so the user can keep completing inside them.
vector<string> Completer::findFiles(const string& prefix) const {
    // Split "src/ma" into the folder part "src/" and the name part "ma".
    string folderPart = "";
    string namePart = prefix;
    size_t lastSlash = prefix.rfind('/');
    if (lastSlash != string::npos) {
        folderPart = prefix.substr(0, lastSlash + 1);
        namePart = prefix.substr(lastSlash + 1);
    }

    string folderToOpen = folderPart;
    if (folderToOpen.empty()) {
        folderToOpen = ".";
    }

    vector<string> matches;
    DIR* folder = opendir(folderToOpen.c_str());
    if (folder == nullptr) {
        return matches;
    }

    // Hidden names (starting with '.') are only shown if the user typed the '.'
    bool showHidden = startsWith(namePart, ".");

    struct dirent* item = readdir(folder);
    while (item != nullptr) {
        string name = item->d_name;
        bool isHidden = (name[0] == '.');
        bool isDotOrDotDot = (name == "." || name == "..");

        if (!isDotOrDotDot && startsWith(name, namePart) && (showHidden || !isHidden)) {
            string match = folderPart + name;
            if (isFolder(folderToOpen + "/" + name)) {
                match += "/";
            }
            matches.push_back(match);
        }
        item = readdir(folder);
    }
    closedir(folder);

    sort(matches.begin(), matches.end());
    return matches;
}
