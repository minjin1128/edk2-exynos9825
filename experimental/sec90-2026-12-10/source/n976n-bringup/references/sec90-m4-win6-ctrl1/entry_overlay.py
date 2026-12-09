"""Install the M4 six-core control AP code into a reconstructed .4.16 stage."""
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ISSUED = "08d7e0592c768b6279788d95c10debcd9dde8aa451224f9d2518750efda85588"


def apply(stage):
    target = Path(stage) / "N976nPlatformPkg/Library/PlatformBootManagerLib/A55Entry.S"
    if sha256(target.read_bytes()).hexdigest() != ISSUED:
        raise ValueError("AP entry overlay requires the issued .4.16 parent")
    target.write_bytes((HERE / "entry/A55Entry.S").read_bytes())
