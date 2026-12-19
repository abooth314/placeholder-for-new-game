"""Regenerate the editable Kilnwater reconstruction from repository survey data.

The retired original kit is preserved with its hash manifest in
out/kilnwater-rebuild-20261118/rejected-mode.zip. External research files are
read only by the separately invoked author_survey.py, never by this step.
"""
from author_scene import run

if __name__ == '__main__':
    run()
