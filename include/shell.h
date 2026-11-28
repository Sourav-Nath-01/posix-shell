#ifndef SHELL_H
#define SHELL_H

#include "builtins.h"
#include "completer.h"
#include "executor.h"
#include "history.h"
#include "job_manager.h"
#include "line_editor.h"
#include "parser.h"
#include <string>
using namespace std;

// The shell: reads a line, parses it and runs it, until "exit" or Ctrl-D.
// It owns all the other parts:
//
//   Shell
//    |-- LineEditor       reads keys in raw mode; uses History and Completer
//    |-- Parser           line -> tokens -> pipelines ($VAR and *.txt are expanded)
//    |-- Executor         fork/exec, pipes, redirections
//    |-- JobManager       process groups, the terminal, jobs/fg/bg
//    |-- BuiltinRegistry  name -> Builtin object (CdCommand, LsCommand, ...)
//    `-- History          last 20 commands, saved to ~/.posix_shell_history
class Shell {
public:
    Shell();
    int run();

    // The parts keep references to each other, so a Shell must not be copied.
    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;

private:
    // Members are created in this order (see the constructor in shell.cpp).
    string home;            // folder the shell was started in, shown as ~
    bool interactive;       // true when a person types in a terminal
    History history;
    JobManager jobManager;
    BuiltinRegistry builtins;
    Completer completer;
    LineEditor lineEditor;
    Parser parser;
    Executor executor;

    void registerBuiltins();
    string makePrompt() const;
    bool readNextLine(string& line);
};

#endif
