# UI strings

One style for every page (checked by `tests/custom/strings.py`):

- Sentence case: "ADB sideload", "Wipe cache", "Format data". Only the first word and names are capitalised.
- No shouting: no "!" and no all-caps words except acronyms (ADB, OTA, ROM, USB, SD, OS, UTC, PIN, ZIP, EFS; ON as a status tag).
- Menu rows have no leading or trailing spaces; the theme draws the padding.
- ASCII only; the recovery fonts have no other glyphs.
- One name per thing: the home tile, its page header and any other entry use the same words.
- Confirmations: a question title, then what is erased, then the consequence. "No" is the first row and the default; the yes row says what happens ("Yes, format data").
- Shared wording lives in `recovery_ui/include/recovery_ui/ui_strings.h`; host renders include it, so tests show what the phone shows.
