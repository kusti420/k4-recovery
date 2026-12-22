"""Check the real updater route even if a replay fixture omits a writer."""
from pathlib import Path
import re
import sys

root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
install = (root / "install/install.cpp").read_text()
screen = (root / "recovery_ui/screen_ui.cpp").read_text()
dashboard = (root / "recovery_ui/dashboard.inc").read_text()
branches = re.findall(r'command == "ui_print"\) \{(.*?)\} else if', install, re.S)
route = "ui->InstallerPrint(ui_print::Payload(line, space));"
if len(branches) != 1 or route not in branches[0] or install.count("->InstallerPrint(") != 1:
    sys.exit("ui_print must feed the installer console directly and exclusively")
writer = screen.split("void ScreenRecoveryUI::InstallerPrint(", 1)[1].split("\n}", 1)[0]
if "installer_out_.push_back(line)" not in writer or screen.count("installer_out_.push_back") != 1:
    sys.exit("installer output must have one writer")
if "InstallerRows(installer_out_, cols, console_lines_)" not in dashboard:
    sys.exit("console must render only updater lines")
print("PASS installer pipe and console source")
package = install.split("InstallResult InstallPackage(", 1)[1].split("\n}", 1)[0]
if package.index("sideload_status::Clear()") > package.index("ui->BeginOperation("):
    sys.exit("Previous sideload result can cover the first install frame")
# Keep recovery progress separate from the updater and from diagnostics.
for phase in ("Finding update package...", "Verifying update package...", "Installing update...", "Retry attempt: "):
    if install.count('ui->InstallStatus("' + phase + '"') != 1:
        sys.exit("Missing dedicated install step " + phase)
if install.count("ui->InstallStatus(") != 4:
    sys.exit("Check new recovery step for diagnostic output")
