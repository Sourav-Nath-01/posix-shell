// The list of commands typed so far. See history.h.
#include "history.h"
#include <fstream>
using namespace std;

History::History(const string& path) {
    filePath = path;

    // Load the commands saved by earlier sessions (one command per line).
    ifstream file(filePath);
    string line;
    while (getline(file, line)) {
        if (!line.empty()) {
            lines.push_back(line);
        }
    }

    // Keep only the newest MAX_SIZE commands.
    while (lines.size() > MAX_SIZE) {
        lines.erase(lines.begin());
    }
}

void History::add(const string& line) {
    bool isBlank = (line.find_first_not_of(" \t") == string::npos);
    if (isBlank) {
        return;
    }
    if (!lines.empty() && lines.back() == line) {
        return;   // don't store the same command twice in a row
    }

    lines.push_back(line);
    if (lines.size() > MAX_SIZE) {
        lines.erase(lines.begin());   // forget the oldest command
    }
    save();   // save now, so nothing is lost if the terminal is closed
}

const vector<string>& History::entries() const {
    return lines;
}

void History::save() const {
    ofstream file(filePath);
    for (const string& line : lines) {
        file << line << "\n";
    }
}
