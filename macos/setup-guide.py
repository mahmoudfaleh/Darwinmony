"""Package Droidmony's existing virtual guest setup profile from Main.cable()."""
import json
from pathlib import Path
import re
import sys

source = Path(__file__).resolve().parents[1] / "app/src/main/java/moe/n4tsu/ash/Main.java"
text = source.read_text()
matches = re.findall(r'put\(new File\(f, "oobe_page.json"\), (".*?")\);', text)
if len(matches) != 1:
    raise SystemExit("Review upstream guest setup profile before packaging")
profile = json.loads(matches[0])
if not isinstance(json.loads(profile), list):
    raise SystemExit("Invalid upstream setup profile")
Path(sys.argv[1]).write_text(profile)
