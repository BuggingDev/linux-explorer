#include "GitStatus.h"

#include <iostream>
#include <map>

using namespace std::string_view_literals;

int main()
{
    constexpr auto data = " M src/file.txt\0A  src/staged\0?? src/new/\0"
                          " M src/sub/one\0M  src/sub/two\0?? src/ a -> b \0"
                          "?? src/line\nbreak\0 M src2/outside\0!! src/ignored\0"
                          "?? src/incomplete"sv;
    using States = std::map<std::string_view, int>;
    States states;
    GitStatus::forEachChild(data, "src/", [&](auto name, int state) {
        states[name] = state;
    });
    const States expected = {{"file.txt", 1}, {"staged", 2}, {"new", 1}, {"sub", 1},
                             {" a -> b ", 3}, {"line\nbreak", 3}};
    if (states != expected || GitStatus::collapsedFolder(data, "src/")) {
        std::cerr << "Incorrect child badges\n";
        return 1;
    }

    constexpr auto collapsed = "?? src/new/\0"sv;
    if (!GitStatus::collapsedFolder(collapsed, "src/new/")
        || GitStatus::collapsedFolder(collapsed, "src/")
        || GitStatus::collapsedFolder(collapsed, "")) {
        std::cerr << "Incorrect untracked folder expansion\n";
        return 1;
    }
}
