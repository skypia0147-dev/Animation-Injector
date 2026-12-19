#include "runtime/IniText.h"
#include <cstdio>

using AnimationInjector::IniText::Set;

namespace {
int passed = 0, failed = 0;
void Check(const char* name, std::string text, const char* section, const char* key, const char* value,
    const std::string& expected) {
    Set(text, section, key, value);
    if (text == expected) {
        ++passed;
        return;
    }
    ++failed;
    std::printf("FAIL %s:\n%s\n", name, text.c_str());
}
}

int main() {
    const std::string file = "; 설정\r\n[Input]\r\n; aim = 1\r\nbAim=true\r\n\r\n[Debug]\r\nbDebug = false\r\n";
    Check("a value changes, the rest stays", file, "Input", "bAim", "false",
        "; 설정\r\n[Input]\r\n; aim = 1\r\nbAim = false\r\n\r\n[Debug]\r\nbDebug = false\r\n");
    Check("names ignore case", file, "debug", "BDEBUG", "true",
        "; 설정\r\n[Input]\r\n; aim = 1\r\nbAim=true\r\n\r\n[Debug]\r\nBDEBUG = true\r\n");
    Check("a key the section lacks goes after its last line", file, "Input", "fHold", "0.3",
        "; 설정\r\n[Input]\r\n; aim = 1\r\nbAim=true\r\nfHold = 0.3\r\n\r\n[Debug]\r\nbDebug = false\r\n");
    Check("a key of another section is not taken", file, "Input", "bDebug", "true",
        "; 설정\r\n[Input]\r\n; aim = 1\r\nbAim=true\r\nbDebug = true\r\n\r\n[Debug]\r\nbDebug = false\r\n");
    Check("a section the file lacks goes last", "[A]\nx = 1", "B", "y", "2", "[A]\nx = 1\n\n[B]\ny = 2\n");
    Check("a file that is not there", "", "B", "y", "2", "[B]\r\ny = 2\r\n");
    Check("the first of two lines, as the game reads it", "[A]\nx = 1\nx = 2\n", "A", "x", "3", "[A]\nx = 3\nx = 2\n");
    Check("a last line without its end", "[A]\nx = 1", "A", "x", "3", "[A]\nx = 3");
    Check("a byte order mark", "\xEF\xBB\xBF[A]\nx = 1\n", "A", "x", "3", "\xEF\xBB\xBF[A]\nx = 3\n");
    std::printf("IniText: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
