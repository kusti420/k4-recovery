"""Reset at the first possible exit, before USB restoration or an unlock prompt."""
from pathlib import Path
import subprocess
import tempfile

source = Path('recovery.cpp').read_text()
start = source.index('  } else if (sideload')
end = source.index('  } else if (rescue)', start)
branch = source[start:end]
assert branch.count('ApplyFromAdb(') == 1
guard = 'static bool ConsumeSideloadRequest()'
helper = ''
if guard in source:
    helper = guard + source.split(guard, 1)[1].split('\n}', 1)[0] + '\n}'
code = r'''
#include <cassert>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>
struct bootloader_message { char command[32]; char recovery[768]; } boot;
bool queue, synced;
int fault, checks, missed, calls, result;
constexpr auto COMMAND_FILE="command";
bool HasCache(){return true;}
int ensure_path_mounted(const char*) {return fault==1;}
int unlink(const char*) {
  if(fault==2){errno=EIO;return -1;}
  if(!queue){errno=ENOENT;return -1;}
  queue=false; return 0;
}
void sync(){synced=true;}
bool read_bootloader_message(bootloader_message* b,std::string*) {
  *b=boot;return fault!=3;
}
bool clear_bootloader_message(std::string*) {
  if(fault==4)return false;
  boot.command[0]=0;
  if(fault!=5)boot.recovery[0]=0;
  return true;
}
#define LOG(x) std::cerr
#define PLOG(x) std::cerr
constexpr int INSTALL_ERROR=1, INSTALL_REBOOT=2;
struct UI{
 void ShowText(bool){}
 void SetSideloadAutoReboot(bool){}
 void Print(const char*,int=0){}
} screen;
struct Device {int manual_install;} device_obj;
namespace ManualInstall {
 enum class Mode{kUnattended};
 struct Selection{Selection(int, Mode){}};
}
namespace custom_settings {void KeepAdbSettingAfterSideload(){}}
bool (*mount_data)(std::string*)=nullptr;
int ApplyFromAdb(Device*,bool,int*){
  ++calls;
  // Simulate the host pulling power as the package finishes or fails.
  if(queue || boot.command[0] || boot.recovery[0] || !synced) ++missed;
  return result;
}
''' + helper + '''
void run(bool sideload_auto_reboot){
  bool sideload=true,save_current_log=false;
  int status=0,next_action=0;
  auto ui=&screen;
  auto device=&device_obj;
  if(false){
''' + branch + '''
  }
  if(fault && (calls || status!=INSTALL_ERROR)) ++missed;
  if(!fault && (calls!=1 || !save_current_log)) ++missed;
}
int main(){
 for(bool automatic:{false,true})for(int source:{1,2,3})for(int rc:{0,1,3,7}){
   queue=source&1; boot={}; synced=false; calls=0; result=rc;fault=0;
   strcpy(boot.command,"boot-recovery");
   if(source&2)strcpy(boot.recovery,automatic?"recovery\\n--sideload_auto_reboot":"recovery\\n--sideload");
   run(automatic);++checks;
 }
 std::cout<<checks<<" resets, "<<missed<<" unsafe"<<std::endl;
 if(missed)return 1;
 for(fault=1;fault<=6;++fault){
   boot={};queue=true;calls=0;
   strcpy(boot.command,fault==6?"boot-fastboot":"boot-recovery");
   strcpy(boot.recovery,"recovery\\n--sideload");
   run(false);
   if(fault==6 && (!queue || strcmp(boot.command,"boot-fastboot")))++missed;
 }
 std::cout<<"6 cleanup faults, "<<missed<<" unsafe"<<std::endl;
 return missed!=0;
}
'''
with tempfile.TemporaryDirectory() as d:
    exe = str(Path(d)/'reset')
    subprocess.run(['g++','-std=c++17','-x','c++','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
