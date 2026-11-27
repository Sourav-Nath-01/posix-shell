#ifndef PARSER_H
#define PARSER_H

#include "command.h"
#include <string>
#include <vector>

// A piece of a command line: a word like "ls" or an operator like "|".
struct Token {
    std::string text;
    bool isOperator = false;    // true for ; | & < > >>
    bool hasWildcard = false;   // true if the word has an unquoted * ? or [
};

// Turns a command line into a list of pipelines, in two steps:
//
// 1. tokenize: split the line into words and operators,
//    and replace $NAME with the variable's value.
//        ls -l|grep $USER > out.txt &
//        ->  ls   -l   |   grep   sourav   >   out.txt   &
//
// 2. parse: group the tokens into commands and pipelines,
//    and replace wildcards like *.txt with the matching file names.
class Parser {
public:
    // Returns false (and prints why) if the line has a syntax error.
    bool parse(const std::string& line, std::vector<Pipeline>& pipelines);

private:
    bool tokenize(const std::string& line, std::vector<Token>& tokens);
    void addWord(const Token& word, std::vector<std::string>& args);
    bool syntaxError(const std::string& nearText);
};

#endif
