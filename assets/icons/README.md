# Procedural icon recipes

The shared character HUD uses these class portraits and ability icons. The
client matches the recipes by content ID, rasterizes them into the UI texture
atlas at startup, and draws the artwork in its authored colors. The remaining
recipes are available in the review gallery. Each drawing is composed as a
small symbol.

`icon_recipes.json` contains 100-by-100 vector drawings and a palette for each
icon. Each record has a category, a stable icon ID, a primary content subject,
and optional `also_represents` subjects for equivalent scenery. Synthetic
`action:` subjects identify primary, secondary, or shared actions that do not
have their own cataloged ability definition. There are separate records for
the six playable classes, all 18 cataloged extra abilities, other actions,
animals and objects, standalone structures across the bundled battlefields,
several kinds of trees, and all eight standalone mount designs. Mount icon
subjects match the IDs in `assets/mounts/designs.json`; they remain review
assets until a future mount system uses them. Modular construction pieces may
share the icon of their larger structure; natural scenery variants may share a
tree icon.

The recipe layers are ordered back to front. Paths use SVG path commands in
the 100-unit view box; circles, ellipses, rectangles, and nested transformed
groups are also supported. Paint is explicit hexadecimal RGB or `none`, with
stroke width and opacity. The three palette colors are the dark, middle and
highlight colors of the shared background. The review renderer defines the
common gradient, border and corner details in `frame.svg.in`, which the game
also uses.
The JSON is ordinary editable data; `tools/icons/author_icons.py` also retains
the editable procedural construction of every drawing. Update that source if
the recipes should remain reproducible from it; running it replaces the JSON.

From the repository root, Python 3 with its standard library is enough to
validate or produce an offline review page and standalone SVG previews:

```powershell
python tools/icons/author_icons.py --check
python tools/icons/render_icons.py --gallery out/icon-review/gallery.html --svg-dir out/icon-review/svg
python tools/icons/render_icons.py --category mount --gallery out/icon-review/mounts.html --svg-dir out/icon-review/mounts
```

Use `python tools/icons/author_icons.py` to regenerate the JSON after editing
the authoring source. The validation checks schema, paint and geometry, unique
drawings and IDs, content references, coverage of the current class ability
catalog, neutral animals, playable classes, and authored map building sites.
It also checks that every standalone mount has exactly one icon and that the
recipe book remains within the native reader's count and size limits.
The HTML and SVG files are review output, not a runtime integration. Raster
images used for review are likewise not game assets.
