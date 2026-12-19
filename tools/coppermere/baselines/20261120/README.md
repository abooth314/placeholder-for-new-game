# Worksite authoring baseline

These are the prototype's own editable recipes and landscape tables immediately
before the 2026-11-20 worksite detail and proportion pass. They are authoring
inputs, not original game assets and not part of the runtime pack. The live
recipes remain in `src/modes/coppermere/content/`.

To reproduce this particular pass, create a separate scratch directory with a
`landscape/` subdirectory, copy the four attachments from this baseline into
that subdirectory, and run:

```powershell
python tools/coppermere/refine_worksites_20261120.py --baseline tools/coppermere/baselines/20261120 --destination <scratch>
python tools/coppermere/fit_proportions_20261120.py --source <scratch> --destination <separate-content-directory>
python tools/coppermere/author_fence_grades_20261120.py
```

The second command overwrites its destination's worksite recipes and two
landscape tables. Review later edits before applying a historical baseline to
live content. The separate Farm shed correction is recorded in the live detail
placement metadata and has its own one-time authoring script.
