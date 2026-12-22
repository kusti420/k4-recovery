#!/usr/bin/env python3
"""Exercise the actual diagnostics through UiLogger with a nonblocking Print sentinel."""
import pathlib, re, sys, tempfile, subprocess
source = pathlib.Path(sys.argv[1] if len(sys.argv)>1 else 'recovery_ui/screen_ui.cpp').read_text()
logger = pathlib.Path("recovery_main.cpp").read_text()
def body(s, name):
    return s[s.index(name):s.index('\n}',s.index(name))+2]
assert "std::lock_guard<std::mutex> lg(updateMutex);" in body(source, "void ScreenRecoveryUI::PrintV(")
assert "std::lock_guard<std::mutex> lg(updateMutex);" in body(source, "bool ScreenRecoveryUI::ApplyTheme(")
sites=[]
for name in ['bool ScreenRecoveryUI::LoadTheme(', 'bool ScreenRecoveryUI::LoadThemeFrom(', 'bool ScreenRecoveryUI::ApplyTheme(', 'void ScreenRecoveryUI::draw_screen_locked(', 'std::unique_ptr<GRSurface> ScreenRecoveryUI::LoadBitmap(']:
    sites += re.findall(r'(?:P?LOG\(ERROR\)|UiAssetError\().*?;(?=\s*$)',body(source,name),re.M)
assert len(sites)==17,sites
cpp=r'''
#include <sstream>
#include <string>
#include <cstdio>
#include <cstdarg>
#include <cerrno>
#include <cstring>
#include <vector>
#include <mutex>
std::vector<std::string> kernel;
namespace android::base {
enum LogId { DEFAULT };
enum LogSeverity { ERROR };
const char kSeverityChars[]="E";
void KernelLogger(LogId, LogSeverity, const char*,const char*, unsigned, const char* msg) { kernel.emplace_back(msg); }
}
std::mutex updateMutex;
thread_local bool drawing;
int reentry;
struct UI {
  void Print(const char* fmt,...) {
    va_list ap; va_start(ap,fmt); vfprintf(stdout,fmt,ap); va_end(ap);
    if (drawing) { ++reentry; return; }
    std::lock_guard<std::mutex> lk(updateMutex);
  }
} display, *ui=&display;
''' + body(logger,"static void UiLogger(") + r'''
struct Log {
  std::ostringstream stream;
  int err;
  explicit Log(int e):err(e) {}
  ~Log() {
    if(err) stream << ": " << strerror(err);
    UiLogger(android::base::DEFAULT,android::base::ERROR,"recovery",__FILE__,__LINE__,stream.str().c_str());
  }
};
#define LOG(x) Log(0).stream
#define PLOG(x) Log(errno).stream
'''
if 'static void UiAssetError(' in source:
    cpp+='template <typename... Parts>\n'+body(source,'static void UiAssetError(')
cpp+='''
int main(){
  std::string id="test", dir="dir", e="bad", why="missing", filename="icon", kThemeChoice="choice";
  auto* name=&id;
  int result=-1, ms=50;
  struct Theme { std::string id="test",title_image="title",font="f",big_font="b",rain_font="r",mid_font="m",body_font="bo",name_font="n"; } t, theme_;
  std::lock_guard<std::mutex> lk(updateMutex);
  drawing=true;
'''+'\n'.join('errno=EACCES; '+x for x in sites)+'''
  for (auto& m : kernel) fprintf(stderr, "%s\\n",m.c_str());
  return reentry;
}
'''
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['g++','-std=c++17','-Wall','-Werror','-x','c++','-o',d+'/test','-'],input=cpp,text=True,check=True)
    p=subprocess.run([d+'/test'],capture_output=True,text=True,timeout=5)
    k=p.stderr.splitlines()
    out=p.stdout.splitlines()
    print(f"asset diagnostics: {len(sites)} sites, {p.returncode} Print reentries, {len(k)} kernel, {len(out)} stdout")
    assert len(k)==17 and 'Permission denied' in k[14] and 'using the default' in k[15]
    assert out==['ERROR:   recovery: '+s for s in k],out
    if p.returncode: sys.exit(17 if p.returncode == 17 else 1)
