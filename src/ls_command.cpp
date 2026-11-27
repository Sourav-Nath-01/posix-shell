// The ls builtin:  ls [-a] [-l] [files or folders...]
//   -a  also show hidden entries (names starting with '.')
//   -l  long format: permissions, links, owner, group, size, date, name
#include "builtins.h"
#include "utils.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <grp.h>
#include <iostream>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
using namespace std;

// A file or folder to print.
struct Entry {
    string name;        // what is printed, e.g. "notes.txt"
    string path;        // where it is, e.g. "docs/notes.txt"
    struct stat info;   // size, owner, permissions, dates ... (from stat/lstat)
};

// One line of "ls -l" output, split into its columns.
struct LongRow {
    string permissions;   // e.g. drwxr-xr-x
    string links;
    string owner;
    string group;
    string size;
    string date;
    string name;          // for a symbolic link: "name -> target"
};

// ---------- helpers ----------

// Used to sort entries by name. strcoll() compares names using the
// language settings, so the order is the same as the system's ls.
static bool compareByName(const Entry& first, const Entry& second) {
    return strcoll(first.name.c_str(), second.name.c_str()) < 0;
}

// Adds spaces on the left so the text is `width` characters wide (right-aligned).
static string padLeft(const string& text, size_t width) {
    if (text.size() >= width) {
        return text;
    }
    return string(width - text.size(), ' ') + text;
}

// Adds spaces on the right so the text is `width` characters wide (left-aligned).
static string padRight(const string& text, size_t width) {
    if (text.size() >= width) {
        return text;
    }
    return text + string(width - text.size(), ' ');
}

// The first letter of the permissions: d = folder, l = link, - = normal file ...
static char fileTypeLetter(mode_t mode) {
    if (S_ISDIR(mode)) return 'd';
    if (S_ISLNK(mode)) return 'l';
    if (S_ISCHR(mode)) return 'c';
    if (S_ISBLK(mode)) return 'b';
    if (S_ISFIFO(mode)) return 'p';
    if (S_ISSOCK(mode)) return 's';
    return '-';
}

// Builds the permission text, e.g. "-rw-r--r--".
static string permissionString(mode_t mode) {
    string result;
    result += fileTypeLetter(mode);

    // owner
    result += (mode & S_IRUSR) ? 'r' : '-';
    result += (mode & S_IWUSR) ? 'w' : '-';
    result += (mode & S_IXUSR) ? 'x' : '-';
    // group
    result += (mode & S_IRGRP) ? 'r' : '-';
    result += (mode & S_IWGRP) ? 'w' : '-';
    result += (mode & S_IXGRP) ? 'x' : '-';
    // others
    result += (mode & S_IROTH) ? 'r' : '-';
    result += (mode & S_IWOTH) ? 'w' : '-';
    result += (mode & S_IXOTH) ? 'x' : '-';

    // Special bits are shown in place of an 'x' (like /usr/bin/sudo or /tmp):
    // lower case if the 'x' is also set, upper case if not.
    if (mode & S_ISUID) {
        result[3] = (mode & S_IXUSR) ? 's' : 'S';
    }
    if (mode & S_ISGID) {
        result[6] = (mode & S_IXGRP) ? 's' : 'S';
    }
    if (mode & S_ISVTX) {
        result[9] = (mode & S_IXOTH) ? 't' : 'T';
    }
    return result;
}

// Like ls: files changed in the last 6 months show the time ("Nov 27 14:05"),
// older files show the year instead ("Jan 15  2024").
static string formatDate(time_t modifiedTime) {
    const time_t SIX_MONTHS_IN_SECONDS = 15778476;
    time_t now = time(nullptr);
    bool isRecent = (modifiedTime <= now) && (now - modifiedTime < SIX_MONTHS_IN_SECONDS);

    char buffer[64];
    struct tm* localTime = localtime(&modifiedTime);
    if (isRecent) {
        strftime(buffer, sizeof(buffer), "%b %e %H:%M", localTime);
    } else {
        strftime(buffer, sizeof(buffer), "%b %e  %Y", localTime);
    }
    return buffer;
}

static string ownerName(uid_t userId) {
    struct passwd* userInfo = getpwuid(userId);
    if (userInfo == nullptr) {
        return to_string(userId);   // unknown user: show the number
    }
    return userInfo->pw_name;
}

static string groupName(gid_t groupId) {
    struct group* groupInfo = getgrgid(groupId);
    if (groupInfo == nullptr) {
        return to_string(groupId);   // unknown group: show the number
    }
    return groupInfo->gr_name;
}

static LongRow makeLongRow(const Entry& entry) {
    LongRow row;
    row.permissions = permissionString(entry.info.st_mode);
    row.links = to_string(entry.info.st_nlink);
    row.owner = ownerName(entry.info.st_uid);
    row.group = groupName(entry.info.st_gid);
    row.size = to_string(entry.info.st_size);
    row.date = formatDate(entry.info.st_mtime);
    row.name = entry.name;

    // A symbolic link also shows where it points to: "link -> target"
    if (S_ISLNK(entry.info.st_mode)) {
        char target[PATH_MAX];
        ssize_t length = readlink(entry.path.c_str(), target, sizeof(target));
        if (length >= 0) {
            row.name += " -> " + string(target, length);
        }
    }
    return row;
}

// ---------- printing ----------

static void printLongFormat(const vector<Entry>& entries, bool showTotal) {
    vector<LongRow> rows;
    for (const Entry& entry : entries) {
        rows.push_back(makeLongRow(entry));
    }

    // Find the widest value of each column so that the columns line up.
    size_t linksWidth = 0;
    size_t ownerWidth = 0;
    size_t groupWidth = 0;
    size_t sizeWidth = 0;
    for (const LongRow& row : rows) {
        linksWidth = max(linksWidth, row.links.size());
        ownerWidth = max(ownerWidth, row.owner.size());
        groupWidth = max(groupWidth, row.group.size());
        sizeWidth = max(sizeWidth, row.size.size());
    }

    // "total" is the disk space used, in 1 KB blocks. st_blocks counts
    // 512-byte blocks, so each file's count is divided by 2 (rounding up).
    if (showTotal) {
        long long totalBlocks = 0;
        for (const Entry& entry : entries) {
            totalBlocks += (entry.info.st_blocks + 1) / 2;
        }
        cout << "total " << totalBlocks << "\n";
    }

    for (const LongRow& row : rows) {
        cout << row.permissions << " "
             << padLeft(row.links, linksWidth) << " "
             << padRight(row.owner, ownerWidth) << " "
             << padRight(row.group, groupWidth) << " "
             << padLeft(row.size, sizeWidth) << " "
             << row.date << " "
             << row.name << "\n";
    }
}

static void printEntries(vector<Entry>& entries, bool longFormat, bool showTotal) {
    sort(entries.begin(), entries.end(), compareByName);

    if (longFormat) {
        printLongFormat(entries, showTotal);
        return;
    }
    for (const Entry& entry : entries) {
        cout << entry.name << "\n";
    }
}

// ---------- the ls command ----------

LsCommand::LsCommand(const string& homeFolder) {
    home = homeFolder;
}

// Prints what is inside one folder.
void LsCommand::listFolder(const string& name, bool showHidden, bool longFormat) {
    string folderPath = expandTilde(name, home);
    DIR* folder = opendir(folderPath.c_str());
    if (folder == nullptr) {
        cerr << "ls: cannot open directory '" << name << "': " << strerror(errno) << "\n";
        return;
    }

    vector<Entry> entries;
    struct dirent* item = readdir(folder);
    while (item != nullptr) {
        string itemName = item->d_name;
        bool isHidden = (itemName[0] == '.');

        if (showHidden || !isHidden) {
            Entry entry;
            entry.name = itemName;
            entry.path = folderPath + "/" + itemName;
            // lstat (not stat) so that a symbolic link is shown as a link
            if (lstat(entry.path.c_str(), &entry.info) == 0) {
                entries.push_back(entry);
            }
        }
        item = readdir(folder);
    }
    closedir(folder);

    printEntries(entries, longFormat, true);
}

// Flags and names can come in any order: "ls -l dir1 -a dir2", "ls file.txt -la" ...
void LsCommand::run(const vector<string>& args) {
    bool showHidden = false;   // -a
    bool longFormat = false;   // -l
    vector<string> names;      // files and folders given by the user

    for (size_t i = 1; i < args.size(); i++) {
        const string& arg = args[i];
        bool isFlag = (arg.size() > 1 && arg[0] == '-');
        if (!isFlag) {
            names.push_back(arg);
            continue;
        }

        // A flag can hold several letters, e.g. "-la".
        for (size_t j = 1; j < arg.size(); j++) {
            if (arg[j] == 'a') {
                showHidden = true;
            } else if (arg[j] == 'l') {
                longFormat = true;
            } else {
                cerr << "ls: invalid option -- '" << arg[j] << "'\n";
                return;
            }
        }
    }

    if (names.empty()) {
        names.push_back(".");   // no name given: list the current folder
    }

    // Like the real ls: first print the plain files, then the contents of each folder.
    vector<Entry> files;
    vector<string> folders;
    for (const string& name : names) {
        string path = expandTilde(name, home);
        struct stat info;
        if (stat(path.c_str(), &info) != 0) {
            cerr << "ls: cannot access '" << name << "': " << strerror(errno) << "\n";
            continue;
        }

        if (S_ISDIR(info.st_mode)) {
            folders.push_back(name);
        } else {
            Entry entry;
            entry.name = name;
            entry.path = path;
            entry.info = info;
            files.push_back(entry);
        }
    }

    printEntries(files, longFormat, false);

    for (size_t i = 0; i < folders.size(); i++) {
        bool somethingPrintedBefore = !files.empty() || i > 0;
        if (somethingPrintedBefore) {
            cout << "\n";   // blank line between sections
        }
        if (names.size() > 1) {
            cout << folders[i] << ":\n";   // a header when listing several things
        }
        listFolder(folders[i], showHidden, longFormat);
    }
}
