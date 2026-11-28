#ifndef UTILS_H
#define UTILS_H

#include <string>
using namespace std;

// Small helper functions used by several classes.

bool startsWith(const string& text, const string& prefix);
bool isNumber(const string& text);
string getCurrentDir();

// The shell's "home" is the folder it was started in, and it is shown as ~
//   tildePath("/start/folder/src", "/start/folder")  ->  "~/src"
//   expandTilde("~/src", "/start/folder")            ->  "/start/folder/src"
string tildePath(const string& path, const string& home);
string expandTilde(const string& path, const string& home);

#endif
