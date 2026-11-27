// Small helper functions used by several classes.
#include "utils.h"
#include <climits>
#include <unistd.h>
using namespace std;

// startsWith("hello.txt", "he") is true.
bool startsWith(const string& text, const string& prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    return text.substr(0, prefix.size()) == prefix;
}

// True if the text is made of digits only, e.g. "1234".
bool isNumber(const string& text) {
    if (text.empty()) {
        return false;
    }
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
    }
    return true;
}

// The folder we are in right now, or "" if it can't be read.
string getCurrentDir() {
    char buffer[PATH_MAX];
    if (getcwd(buffer, sizeof(buffer)) == nullptr) {
        return "";
    }
    return buffer;
}

// Replaces the shell's home folder with ~ (used in the prompt).
// Example, if the shell was started in /home/me/project:
//   /home/me/project       -> ~
//   /home/me/project/src   -> ~/src
//   /usr/bin               -> /usr/bin   (outside the home folder: unchanged)
string tildePath(const string& path, const string& home) {
    if (path == home) {
        return "~";
    }
    if (startsWith(path, home + "/")) {
        return "~" + path.substr(home.size());
    }
    return path;
}

// The opposite of tildePath: turns "~" and "~/src" into real paths.
string expandTilde(const string& path, const string& home) {
    if (path == "~") {
        return home;
    }
    if (startsWith(path, "~/")) {
        return home + path.substr(1);
    }
    return path;
}
