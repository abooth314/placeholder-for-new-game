# Three.js workshop dependency

The offline mount workshop embeds the unmodified `three.min.js` from the
`three@0.159.0` npm archive. This is a third-party viewer dependency, not game
art and not a license for this project. Its MIT license is in `LICENSE` beside
this file. The workshop builder verifies the file hash and, if the source
archive is present, verifies that archive as well.

- Source archive: `https://registry.npmjs.org/three/-/three-0.159.0.tgz`
- Archive SHA-256: `9282f12c4fd79ea7d35325ca2a3c86451bbb5c0c64a7120dbd4707617c004fcd`
- `build/three.min.js` SHA-256: `7b1c5d75b28d9de15042e2b374f83566d8c7146697af8fdeb4558b0fb528a585`
- Archive npm integrity (SHA-512): `eCmhlLGbBgucuo4VEA9IO3Qpc7dh8Bd4VKzr7WfW4+8hMcIfoAVi1ev0pJYN9PTTsCslbcKgBwr2wNZ1EvLInA==`

The original archive is cached under `.dependencies/downloads/`. The project
does not need Three.js to build or run the native game.
