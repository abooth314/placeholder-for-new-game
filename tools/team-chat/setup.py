"""Prepare the offline trainer under the repository's generated output directory."""

import argparse
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
from urllib.request import urlopen
import venv


HERE = Path(__file__).resolve().parent
SETUP = HERE.parent.parent / "out" / "team-chat" / "setup"
REVISION = "1b8ba06455dd44f80fc9c1ca9e22806157a57379"
ETTIN = f"https://huggingface.co/jhu-clsp/ettin-encoder-32m/resolve/{REVISION}"
MODEL_FILES = {
    "config.json": "5efc494125d8f38bb5c6ffe7f9fda14e97b270edb747eda336fc755d51288ed2",
    "tokenizer.json": "9fd55248d51d33976b324fc11592e28071da7d41e0e9401dfb7082e30574b7b1",
    "tokenizer_config.json": "3cd2017ff46d0a527e5d39cae39272eccfa1f19bb9f89b05d166aab2e38354e2",
    "special_tokens_map.json": "ea97ecdbcc73713039d8d64dbb05e3689495c96657fbd9a18f5bed381be81049",
    "README.md": "af0966cf06fc770f289fd6a81abbdb9d8ab2d010c8b38ae9aa46807547c5a8cd",
    "pytorch_model.bin": "f1e9d0b3bd5f454154e267f8f7b00fbba54174a920241041197b6f3f367fa278",
}
WHEELS = {
    "cpu": ("cpu", "2be20b2c05a0cce10430cc25f32b689259640d273232b2de357c35729132256d"),
    "cuda": ("cu126", "f6c79eac0018f9d131479ee1b7a68edb030619a316bfbc69275043aa4f338e4c"),
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fetch(url, target, expected):
    if target.is_file() and digest(target) == expected:
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    partial = target.with_suffix(target.suffix + ".part")
    print(f"Downloading {target.name}", flush=True)
    try:
        with urlopen(url, timeout=90) as response, partial.open("wb") as output:
            shutil.copyfileobj(response, output, length=1024 * 1024)
        if digest(partial) != expected:
            raise ValueError(f"SHA-256 mismatch for {target.name}")
        partial.replace(target)
    finally:
        partial.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", choices=WHEELS, default="cpu")
    args = parser.parse_args()
    if sys.version_info[:2] != (3, 12) or platform.system() != "Windows" or platform.machine().upper() != "AMD64":
        parser.error("The pinned installer requires Windows x64 and Python 3.12")

    variant, expected = WHEELS[args.backend]
    filename = f"torch-2.8.0+{variant}-cp312-cp312-win_amd64.whl"
    wheel = SETUP / filename
    url_name = filename.replace("+", "%2B")
    fetch(f"https://download-r2.pytorch.org/whl/{variant}/{url_name}", wheel, expected)
    for name, file_hash in MODEL_FILES.items():
        fetch(f"{ETTIN}/{name}", SETUP / "ettin-32m" / name, file_hash)

    temp = SETUP / "tmp"
    temp.mkdir(exist_ok=True)
    os.environ.update(TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))
    environment = SETUP / args.backend
    python = environment / "Scripts" / "python.exe"
    if not python.is_file():
        venv.EnvBuilder(with_pip=True).create(environment)
    pip = [str(python), "-m", "pip", "--isolated", "--disable-pip-version-check", "--no-cache-dir"]
    subprocess.run(pip + ["install", "--require-hashes", "--only-binary=:all:", "-r",
                          str(HERE / "requirements-win-py312.txt")], check=True)
    subprocess.run(pip + ["install", "--no-index", "--no-deps", str(wheel)], check=True)
    subprocess.run(pip + ["check"], check=True)
    print(f"Trainer Python: {python}\nBase model: {SETUP / 'ettin-32m'}")


if __name__ == "__main__":
    main()
