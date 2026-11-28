#ifndef COMMAND_H
#define COMMAND_H

#include <string>
#include <vector>
using namespace std;

// One command with its arguments and redirections.
// Example:  sort -r < in.txt >> out.txt
//   args       = {"sort", "-r"}
//   inputFile  = "in.txt"
//   outputFile = "out.txt", append = true
struct Command {
    vector<string> args;
    string inputFile;         // file after <        (empty if there is none)
    string outputFile;        // file after > or >>  (empty if there is none)
    bool append = false;      // true for >>, false for >
};

// Commands connected with |
// Example:  cat f.txt | sort | head &
struct Pipeline {
    vector<Command> commands;
    bool background = false;  // true if the pipeline ended with &
};

#endif
