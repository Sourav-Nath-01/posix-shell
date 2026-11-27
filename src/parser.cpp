// Turns a command line into pipelines. See parser.h.
#include "parser.h"
#include <cstdlib>
#include <cstring>
#include <glob.h>
#include <iostream>
using namespace std;

static bool isOperatorChar(char c) {
    return c == ';' || c == '|' || c == '&' || c == '<' || c == '>';
}

static bool isSpace(char c) {
    return c == ' ' || c == '\t';
}

// Variable names are made of letters, digits and _, and don't start with a digit.
static bool isVariableChar(char c, bool isFirstChar) {
    bool isLetter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    bool isDigit = (c >= '0' && c <= '9');
    if (isFirstChar) {
        return isLetter;
    }
    return isLetter || isDigit;
}

// Reads the variable name that starts at `start`, e.g. "USER" in "$USER/notes".
// Returns "" if there is no name there (then the $ is just a normal character).
static string readVariableName(const string& line, size_t start) {
    size_t end = start;
    while (end < line.size() && isVariableChar(line[end], end == start)) {
        end++;
    }
    return line.substr(start, end - start);
}

// ---------- step 1: tokenize ----------

// Splits a line into words and operators.
//  - Operators don't need spaces around them: "ls|wc>out.txt" works.
//  - Quotes group words and are removed: echo "a   b" prints a   b
//  - $NAME is replaced by the variable's value, except inside '...'
bool Parser::tokenize(const string& line, vector<Token>& tokens) {
    Token word;             // the word being built
    bool haveWord = false;  // true once the word has started (even "" counts as a word)
    char openQuote = 0;     // the quote we are inside (" or '), or 0 if none

    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];

        // Inside '...' everything is taken as it is, until the closing quote.
        if (openQuote == '\'') {
            if (c == '\'') {
                openQuote = 0;
            } else {
                word.text += c;
            }
            continue;
        }

        // $NAME is replaced by the variable's value (outside quotes and inside "...").
        if (c == '$') {
            string name = readVariableName(line, i + 1);
            if (!name.empty()) {
                const char* value = getenv(name.c_str());
                if (value != nullptr && value[0] != '\0') {
                    word.text += value;
                    haveWord = true;
                }
                i += name.size();   // skip over the name
                continue;
            }
        }

        // Inside "..." everything else is taken as it is, until the closing quote.
        if (openQuote == '"') {
            if (c == '"') {
                openQuote = 0;
            } else {
                word.text += c;
            }
            continue;
        }

        if (c == '"' || c == '\'') {
            openQuote = c;
            haveWord = true;
            continue;
        }

        // A space or an operator ends the current word.
        if (isSpace(c) || isOperatorChar(c)) {
            if (haveWord) {
                tokens.push_back(word);
                word = Token();
                haveWord = false;
            }
            if (isOperatorChar(c)) {
                Token operatorToken;
                operatorToken.isOperator = true;
                operatorToken.text = string(1, c);
                bool isDoubleArrow = (c == '>' && i + 1 < line.size() && line[i + 1] == '>');
                if (isDoubleArrow) {
                    operatorToken.text = ">>";
                    i++;   // skip the second '>'
                }
                tokens.push_back(operatorToken);
            }
            continue;
        }

        // Any other character is part of a word. * ? [ outside quotes are wildcards.
        if (c == '*' || c == '?' || c == '[') {
            word.hasWildcard = true;
        }
        word.text += c;
        haveWord = true;
    }

    if (openQuote != 0) {
        cerr << "syntax error: unterminated quote\n";
        return false;
    }
    if (haveWord) {
        tokens.push_back(word);
    }
    return true;
}

// ---------- step 2: parse ----------

// Adds a word to a command's arguments. A word with a wildcard (like *.txt)
// is replaced by the matching file names, in sorted order. If no file matches,
// the word is kept as it was typed (this is what bash does too).
void Parser::addWord(const Token& word, vector<string>& args) {
    if (!word.hasWildcard) {
        args.push_back(word.text);
        return;
    }

    glob_t matches;
    memset(&matches, 0, sizeof(matches));
    int result = glob(word.text.c_str(), 0, nullptr, &matches);
    if (result == 0) {
        for (size_t i = 0; i < matches.gl_pathc; i++) {
            args.push_back(matches.gl_pathv[i]);
        }
    } else {
        args.push_back(word.text);   // no matching files
    }
    globfree(&matches);
}

bool Parser::syntaxError(const string& nearText) {
    cerr << "syntax error near '" << nearText << "'\n";
    return false;
}

// Example: "a | b > f & c ; d" gives three pipelines:
//   (a | b, output of b to f) in the background,  (c),  (d)
bool Parser::parse(const string& line, vector<Pipeline>& pipelines) {
    vector<Token> tokens;
    if (!tokenize(line, tokens)) {
        return false;
    }

    Pipeline pipeline;   // the pipeline being built
    Command command;     // the command being built

    for (size_t i = 0; i < tokens.size(); i++) {
        const Token& token = tokens[i];

        // A normal word: it is an argument of the current command.
        if (!token.isOperator) {
            addWord(token, command.args);
            continue;
        }

        // Redirection: the next token must be a file name.
        if (token.text == "<" || token.text == ">" || token.text == ">>") {
            bool hasFileName = (i + 1 < tokens.size()) && !tokens[i + 1].isOperator;
            if (!hasFileName) {
                return syntaxError(token.text);
            }
            string fileName = tokens[i + 1].text;
            i++;   // skip the file name

            if (token.text == "<") {
                command.inputFile = fileName;
            } else {
                command.outputFile = fileName;
                command.append = (token.text == ">>");
            }
            continue;
        }

        // Now the token is "|", ";" or "&", which means the current command is finished.
        if (command.args.empty()) {
            // Nothing before the operator. "ls ; ; pwd" is allowed,
            // but "| wc" and "ls | ;" are mistakes.
            if (token.text == "|" || !pipeline.commands.empty()) {
                return syntaxError(token.text);
            }
            continue;
        }
        pipeline.commands.push_back(command);
        command = Command();   // start a new, empty command

        if (token.text == "|") {
            continue;   // the pipeline goes on with the next command
        }

        // ";" or "&" ends the pipeline. "&" means: run it in the background.
        pipeline.background = (token.text == "&");
        pipelines.push_back(pipeline);
        pipeline = Pipeline();
    }

    // The end of the line also ends the last command and pipeline.
    if (!command.args.empty()) {
        pipeline.commands.push_back(command);
    } else if (!pipeline.commands.empty()) {
        return syntaxError("|");   // the line ended with "|", e.g. "ls |"
    }
    if (!pipeline.commands.empty()) {
        pipelines.push_back(pipeline);
    }
    return true;
}
