#ifndef COMPLETER_H
#define COMPLETER_H

#include "builtins.h"
#include <string>
#include <vector>

// Finds TAB completions: command names (builtins and programs in $PATH) for
// the first word of a command, and file / folder names for everything else.
class Completer {
public:
    explicit Completer(const BuiltinRegistry& builtins);

    // Returns the possible completions of the word that ends at `cursor`,
    // and sets wordStart to the position where that word begins.
    std::vector<std::string> complete(const std::string& line, size_t cursor, size_t& wordStart) const;

private:
    const BuiltinRegistry& builtins;

    std::vector<std::string> findCommands(const std::string& prefix) const;
    std::vector<std::string> findFiles(const std::string& prefix) const;
};

#endif
