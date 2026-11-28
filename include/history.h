#ifndef HISTORY_H
#define HISTORY_H

#include <string>
#include <vector>
using namespace std;

// The commands typed so far. It keeps the newest 20 and saves them to a
// file after every command, so the history is still there after a restart.
class History {
public:
    static constexpr size_t MAX_SIZE = 20;

    explicit History(const string& filePath);   // loads the saved history

    void add(const string& line);               // ignores blank lines and repeats
    const vector<string>& entries() const;      // oldest first

private:
    string filePath;
    vector<string> lines;

    void save() const;
};

#endif
