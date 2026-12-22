"""Start the real settings loader and theme selection again after Android cleanup."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from aftermath import aftermath

tree = Path(__file__).resolve().parents[2]
base = '--base' in sys.argv
with tempfile.TemporaryDirectory() as work:
    tmp = Path(work)
    ui = tree / 'recovery_ui'
    if base:
        archive = subprocess.check_output(['git', 'archive', '05d4ac2b', 'recovery_ui'], cwd=tree)
        subprocess.run(['tar', 'xf', '-'], input=archive, cwd=tmp, check=True)
        ui = tmp / 'recovery_ui'
    source = (ui / 'screen_ui.cpp').read_text()
    start = source.index('bool ApplyTheme(const std::string& name) {')
    apply = source[start:source.index('\n}', start)+2]
    cpp = tmp / 'boot.cpp'
    cpp.write_text(r'''
#include "recovery_ui/custom_settings.h"
#include "recovery_ui/read_small.h"
#include "theme.h"
#include <iostream>
namespace android::base {
std::string Trim(std::string s) {
  auto a = s.find_first_not_of(" \t\r\n");
  return a == s.npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
}
struct Screen {
  std::string id = "default";
  std::string CurrentTheme() { return id; }
  bool ApplyTheme(const std::string& name, bool persist) {
    if (persist || (name != "default" && access(("themes/" + name + "/theme.conf").c_str(), R_OK) != 0)) return false;
    id = name;
    return true;
  }
} screen, *g_themed_ui = &screen;
std::string kThemeChoice;
''' + apply + r'''
int main(int, char** argv) {
  std::string root = argv[1];
#ifdef OLD
  kThemeChoice = root + "/cache/recovery/theme";
#else
  choice_store::Prepare(root);
  kThemeChoice = root + choice_store::kTheme;
#endif
  auto settings = custom_settings::Load(root + custom_settings::kFile);
  custom_settings::ThemeAtStart(settings);
  std::cout << screen.id << " " << settings.automount;
}
''')
    for owner in (False, True):
        flags = ['-DK4_OWNER_BRUTALIST'] if owner else []
        if base:
            flags += ['-DOLD']
        binary = tmp / 'boot'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I'+str(ui),
                        '-I'+str(ui/'include'), *flags, str(cpp), '-o', str(binary)], check=True)
        def boot():
            return subprocess.check_output([binary, tmp], cwd=tree, text=True)
        cache = tmp / 'cache'
        old = cache / 'recovery'
        new = cache / 'k4recovery'
        if cache.exists():
            shutil.rmtree(cache)
        old.mkdir(parents=True)
        data = {'theme': 'retro-crt\n', 'settings': 'automount=0\n', 'timezone': 'Europe/Tallinn\n',
                'clock_offset': '1790446533777\n', 'themes/x/theme.conf': 'name=x\n'}
        for name, value in data.items():
            (old/name).parent.mkdir(parents=True, exist_ok=True)
            (old/name).write_text(value)
        before = boot()
        aftermath(cache)
        after = boot()
        assert before == after == 'retro-crt 0', (before, after)
        assert all((new/name).read_text() == value for name, value in data.items())
        (old/'theme').write_text('default')
        assert boot() == after
        aftermath(cache)
        shutil.rmtree(cache)
        expected = ('brutalist-type' if owner else 'default') + ' 1'
        assert boot() == expected and not cache.exists()
        cache.mkdir()
        assert boot() == expected
        ids = ['default'] + sorted(p.parent.name for p in (tree/'themes').glob('*/theme.conf'))
        assert len(ids) == 18
        for value in ids:
            (new/'theme').write_text(value + '\n')
            (new/'theme').chmod(0o600)
            aftermath(cache)
            assert boot() == value + ' 1', (owner, value)
            assert (new/'theme').read_text() == value + '\n'
        print('owner' if owner else 'public', len(ids), 'saved theme reloads OK')
        for value in ('', ' ', 'unknown', 'x'*33000, 'default', 'retro-crt'):
            (new/'theme').write_text(value)
            want = value + ' 1' if value in ('default', 'retro-crt') else expected
            assert boot() == want, (owner, value[:10])
        shutil.rmtree(cache)
        cache.mkdir()
        assert boot() == expected
        print('owner' if owner else 'public', 'migration, Android cleanup, explicit choices and fallback OK')
