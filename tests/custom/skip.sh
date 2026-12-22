#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT
{
cat <<'CPP'
#include "recovery_ui/command_unlock.h"
#include "recovery_ui/sideload_status.h"
#include <iostream>
#define LOG(x) std::cerr
enum Status { INSTALL_ERROR, INSTALL_SUCCESS, INSTALL_NONE };
struct UI {
  bool text=false, preview=false;
  std::string first;
  void ShowText(bool value) {text=value;}
  bool IsTextVisible(){return text;}
  void CommandInstallPreview(bool value){preview=value;}
  void Print(const char*,const char* s="Installation aborted.") {
    if(first.empty() && sideload_status::IsErrorLine(s))first=s;
  }
};
bool locked=true;
bool FixtureDataLocked(){return locked;}
#define DataLocked FixtureDataLocked
int asks=0;
bool data_unlock_prompt(UI*,bool wait) {
 if(locked) { ++asks; std::cout << (wait?"menu":"command") << " unlock #" << asks << " skipped\n"; }
 return !locked;
}
CPP
grep '^static bool unlock_asked' recovery.cpp || :
cat <<'CPP'
int main(int argc,char** argv) {
 UI surface;
 auto* ui=&surface;
 auto status=INSTALL_ERROR;
 const char* update_package=argv[1];
 command_unlock::Hooks hooks;
CPP
sed -n '/^      hooks.locked = /,/^      } else if (!SetupPackageMount/{ /else if (!SetupPackageMount/d;p; }' recovery.cpp
echo '}'
grep -m1 -F 'ui->Print("Installation aborted.' recovery.cpp
sed -n '/^    ui->CommandInstallPreview(false);/,+2p' recovery.cpp
grep -F '    if (status == INSTALL_NONE || ui->IsTextVisible()) {' recovery.cpp
sed -n '/^  static bool unlock_asked = false;/p; /^  if (!unlock_asked /,/^  }/p' recovery.cpp
cat <<'CPP'
 }
 std::cout<<"asks="<<asks<<" first_error=["<<surface.first<<"]\n";
 return asks != 1 || (command_unlock::NeedsUserStorage(update_package) &&
                      surface.first != command_unlock::kSkippedText);
}
CPP
} > "$D/skip.cpp"
g++ -std=c++17 -Irecovery_ui/include "$D/skip.cpp" -o "$D/skip"
hits=0
for path in /cache /sdcard /storage/emulated/0 /data/media/0; do
  "$D/skip" "$path/rom.zip" || ((++hits))
done
echo "Skip: 4 paths, $hits hits"
exit "$hits"
