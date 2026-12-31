import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

dev_only = set() if "--dev" in sys.argv[1:] else {"dev.py", "tests.py"}
root = Path(__file__).resolve().parents[1]
output = root / "release" / "sanctum.apworld"
output.parent.mkdir(exist_ok=True)
with ZipFile(output, "w", ZIP_DEFLATED) as archive:
    for path in sorted((root / "world" / "sanctum").rglob("*")):
        if path.is_file() and "__pycache__" not in path.parts and path.suffix != ".pyc" and path.name not in dev_only:
            archive.write(path, path.relative_to(root / "world").as_posix())
print(output)
