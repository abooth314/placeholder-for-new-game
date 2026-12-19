"""Compatibility entry point for the replacement procedural authoring."""
import runpy
from pathlib import Path
if __name__ == "__main__":
    runpy.run_path(str(Path(__file__).with_name("author_rebuild.py")), run_name="__main__")
