# In-game feedback

Press **F10** at the title, in Settings, or in a battlefield. Choose Bug Report
or Suggestion and enter Details. Summary is optional. **Ctrl+Enter** saves.
**F10**, **Escape**, **Cancel**, and the corner close button discard the draft.
Bug reports initially include both attachments. Suggestions start with both off.
Right-click a spelling mark or press **Shift+F10** on the word for offline
suggestions. **Ignore Once** applies to the occurrence. **Add to Dictionary**
saves a personal word list beside the profile's settings. **Ctrl+Z** and
**Ctrl+Y** undo and redo edits within the report.

The report holds local simulation and captures the native game frame before
drawing the form. The session snapshot includes the build and platform,
settings and bindings, recent console output and commands, frame timings,
runtime faults, and the current screen. A battlefield also contributes the
map, seed, catalog, game and camera state, all live actors, detailed values and
movement state for the player and selected actor, nearby colliders and supports,
path failures, projectiles, recent events, and audio and renderer counters.

**Save Report** writes a unique directory under the active profile's
`feedback-inbox`. It includes `report.md`, `report.json`, and the selected
`screenshot.png` and `diagnostics.json` attachments when available. The desktop
playtest uses `out/playtest/profile/feedback-inbox`. Standalone runs use
`user/feedback-inbox` beside the executable by default. Reports stay on disk.

The form uses the battlefield HUD's dark olive surfaces, brass accents, and
ivory text. The screenshot preview shows the captured frame.
The Windows event thread remains active during report writes. A failed write
leaves the draft and its original frame open for retry.
