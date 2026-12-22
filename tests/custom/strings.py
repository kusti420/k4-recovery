"""Lint of user-visible strings against docs/UI-STRINGS.md."""
import re, sys
FILES = ["recovery.cpp", "recovery_ui/device.cpp", "install/adb_install.cpp",
         "recovery_ui/include/recovery_ui/ui_strings.h", "recovery_ui/include/recovery_ui/custom_settings.h",
         "recovery_ui/include/recovery_ui/custom_settings_page.h", "recovery_ui/include/recovery_ui/theme_picker.h"]
ACRONYMS = {"ADB", "OTA", "ROM", "USB", "SD", "OS", "UTC", "PIN", "OK", "ZIP", "EFS", "ON"}
BAD = ["may not longer", "CAN NOT", "ADB Sideload", "Mount / unmount", "Mount/unmount system", "View recovery logs"]
hits = []
for path in FILES:
    for n, line in enumerate(open(path), 1):
        code = line.split("//")[0]
        if "LOG(" in code or "Print(" in code or code.lstrip().startswith("*") or "#include" in code:
            continue
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', code):
            if not re.search(r"[A-Za-z]{2}", lit) or "/" == lit[:1] and " " not in lit:
                continue
            why = []
            if lit != lit.strip() and re.match(r"^\s+[A-Z]", lit): why.append("leading space")
            if "!" in lit and " " in lit: why.append("exclamation")
            caps = [w for w in re.findall(r"\b[A-Z]{2,}\b", lit) if w not in ACRONYMS]
            if caps and " " in lit: why.append("caps " + ",".join(caps))
            if any(ord(c) > 126 for c in lit): why.append("non-ASCII")
            why += ["banned '%s'" % b for b in BAD if b in lit]
            if why:
                hits.append("%s:%d %r: %s" % (path, n, lit, "; ".join(why)))
for h in hits:
    print("FAIL", h)
print("%d string hits" % len(hits))
sys.exit(1 if hits else 0)
