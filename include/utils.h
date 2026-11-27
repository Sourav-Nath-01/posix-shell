#ifndef UTILS_H
#define UTILS_H

#include <string>

// Small helper functions used by several classes.

bool startsWith(const std::string& text, const std::string& prefix);
bool isNumber(const std::string& text);
std::string getCurrentDir();

// The shell's "home" is the folder it was started in, and it is shown as ~
//   tildePath("/start/folder/src", "/start/folder")  ->  "~/src"
//   expandTilde("~/src", "/start/folder")            ->  "/start/folder/src"
std::string tildePath(const std::string& path, const std::string& home);
std::string expandTilde(const std::string& path, const std::string& home);

#endif
