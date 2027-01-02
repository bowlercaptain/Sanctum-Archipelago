import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

dev_only = set() if "--dev" in sys.argv[1:] else {"dev.py", "tests.py"}
root = Path(__file__).resolve().parents[1]
(root / "release").mkdir(exist_ok=True)
for world in ("sanctum", "sanctum2"):
    output = root / "release" / f"{world}.apworld"
    with ZipFile(output, "w", ZIP_DEFLATED) as archive:
        for path in sorted((root / "world" / world).rglob("*")):
            if path.is_file() and "__pycache__" not in path.parts and path.suffix != ".pyc" and path.name not in dev_only:
                archive.write(path, path.relative_to(root / "world").as_posix())
    print(output)
