"""Every destructive menu action asks one confirmation, whatever the text
visibility, with "No" first, and says what is erased and what follows."""
import re, sys
src = open("recovery.cpp").read()
head = open("recovery_ui/include/recovery_ui/ui_strings.h").read()
fail = []
body = src[src.index("Device::BuiltinAction PromptAndWait"):]
for action, conf in (("WIPE_DATA", "kFormatData"), ("WIPE_CACHE", "kWipeCache"), ("WIPE_SYSTEM", "kFormatSystem")):
    m = re.search(r"case Device::%s:(.*?)\n      case " % action, body, re.S)
    case = m.group(1) if m else ""
    if "ConfirmDestructive(device, ui_strings::%s)" % conf not in case:
        fail.append("%s does not ask ui_strings::%s" % (action, conf))
    if "IsTextVisible" in case or re.search(r"Wipe\w+\([^)]*confirm_func", case):
        fail.append("%s skips or varies its confirm with text visibility" % action)
m = re.search(r"static bool ConfirmDestructive.*?\n}", src, re.S)
if not m or "ShowText(true)" not in m.group(0):
    fail.append("ConfirmDestructive does not show text before asking (keys are ignored while hidden)")
if "system_formatted" not in src or "kRebootNoSystem" not in src:
    fail.append("Reboot to System does not warn after Format system")
if 'Items(const Confirm& c) { return {"No",' not in head:
    fail.append('confirm rows do not start with "No"')
if "will not start until you install a ROM" not in head:
    fail.append("Format system does not say the phone will not start")
for f in fail:
    print("FAIL", f)
sys.exit(1 if fail else 0)
