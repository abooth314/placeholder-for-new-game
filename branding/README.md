# Prototype playtest icon

The castle, curved landscape, routes and faction colors are an editable
geometric drawing in `tools/icon/PrototypeIcon.cs`. The provisional icon has
no title. To regenerate the multi-size Windows icon and its PNG preview:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/generate-icon.ps1
```

The icon in this directory is embedded into the Windows executable and used
by the running game window and its taskbar button. The PNG
preview is written to `out/branding/`. The shortcut targets the normal
`Playtest_Prototype.bat` launcher and uses this icon; its playtest build and
profile behavior are documented in `docs/BUILD_WORKFLOW.md`.

To create the desktop shortcut again, run the following from the repository
root. It preserves an existing shortcut with the same name rather than
overwriting it.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/create-playtest-shortcut.ps1
```

## Rimegate Valley shortcut icon

`tools/icon/ValleyIcon.cs` draws the snowy pass, gatehouse and team banners.
It uses the same multi-size Windows icon writer. The shortcut uses
`branding/rimegate-valley.ico` and opens `Playtest_Valley.bat`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/generate-icon.ps1 -Valley
powershell -NoProfile -ExecutionPolicy Bypass -File tools/create-playtest-shortcut.ps1 -Valley
```
