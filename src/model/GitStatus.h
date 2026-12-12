#pragma once

#include <string_view>

namespace GitStatus {

// Normal mode can collapse the open directory itself into one "?? dir/"
// record. In that case Git must list the children to distinguish ignored files.
inline bool collapsedFolder(std::string_view data, std::string_view prefix)
{
    return !prefix.empty() && data.size() == prefix.size() + 4
        && data.substr(0, 3) == "?? " && data.substr(3, prefix.size()) == prefix
        && data.back() == '\0';
}

// git status --porcelain=v1 -z --no-renames gives one NUL-terminated
// record per path, always relative to the repository root. Only the first
// path component under the open folder can have a visible badge.
template<class Visitor>
void forEachChild(std::string_view data, std::string_view prefix, Visitor visit)
{
    while (!data.empty()) {
        const auto end = data.find('\0');
        if (end == std::string_view::npos)
            break;
        const auto record = data.substr(0, end);
        data.remove_prefix(end + 1);
        if (record.size() <= 3 || record[2] != ' ' || record[0] == '!')
            continue;
        auto path = record.substr(3);
        if (path.substr(0, prefix.size()) != prefix)
            continue;
        path.remove_prefix(prefix.size());
        const auto slash = path.find('/');
        const auto child = path.substr(0, slash);
        if (child.empty())
            continue;

        // Folders with changes (including untracked directories ending
        // in '/') are orange. Staged and untracked files have distinct dots.
        int state = 1;
        if (slash == std::string_view::npos) {
            if (record[0] == '?' && record[1] == '?')
                state = 3;
            else if (record[0] != ' ' && record[0] != '?')
                state = 2;
        }
        visit(child, state);
    }
}

} // namespace GitStatus
