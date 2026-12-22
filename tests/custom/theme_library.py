"""Check the staged or unpacked Android UI library, including the path terminators."""
from pathlib import Path
import sys

library = Path(sys.argv[1]).read_bytes()
missing = [path for path in (b'/cache/k4recovery/theme', b'/cache/k4recovery/themes')
           if path + b'\0' not in library]
if missing:
    sys.exit(f'UI library missing constant path(s) {missing}')
print('PASS Android theme and user theme directory paths')
