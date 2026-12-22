"""Both theme paths must work before dynamic initialization in Android's UI library."""
from pathlib import Path
import subprocess

tree = Path(__file__).resolve().parents[2]
ui = tree / "recovery_ui"
source = (ui / "screen_ui.cpp").read_text()
paths = "\n".join(line for line in source.splitlines()
                  if " kThemeDirs[] =" in line or " kThemeChoice =" in line)
# Require constant initialization. Taking c_str() of an inline std::string at
# library startup produced pointers into the short buffer for both long paths.
program = r'''
#include "recovery_ui/choice_store.h"
#include <string_view>
''' + paths + r'''
static_assert(std::string_view(kThemeChoice) == "/cache/k4recovery/theme");
static_assert(std::string_view(kThemeDirs[0]) == "/cache/k4recovery/themes");
static_assert(std::string_view(kThemeDirs[1]) == "/system/etc/recovery-themes");
'''
subprocess.run(["g++", "-std=c++17", "-I"+str(ui/"include"), "-x", "c++", "-fsyntax-only", "-"],
               input=program, text=True, check=True)
print("PASS constant paths for theme choice, user and built-in themes")
