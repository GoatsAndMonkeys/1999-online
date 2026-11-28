# Desktop launchers

Freedesktop `.desktop` entries that open one 1999 Online screen in a plain
window (`--window`), and quit when you back out of it (`--exit-on-back`):

| File | Screen |
| --- | --- |
| `1999online-winamp.desktop` | `amp` (MeshAmp, always the Winamp skin) |
| `1999online-monstermesh.desktop` | `monstermesh` |
| `1999online-wifi-pikachu.desktop` | `wifi` |
| `1999online-breeding.desktop` | `breeding` |
| `1999online-daycare.desktop` | `daycare` |

They expect a desktop build of `1999online` on `PATH` and an icon named
`1999online` (`assets/images/1999online.png`). Install them for one user with:

    install -m644 config/desktop/*.desktop ~/.local/share/applications/
    install -Dm644 assets/images/1999online.png ~/.local/share/icons/hicolor/128x128/apps/1999online.png

Saves are the palmtop's own files: settings under `$PC1999_CONFIG_DIR`, else
`$XDG_CONFIG_HOME/1999online`, else `~/.config/1999online`, and the game state
where `MM_STATE_DIR` / `LORD_SAVE_PATH` point. Run as the same user and the
window and the palmtop share one save.

MeshAmp plays through one shared `mpv` (socket at
`$XDG_RUNTIME_DIR/1999online/amp.sock`, else `/tmp/1999online-$UID/amp.sock`),
so music keeps playing after the window closes and the next window picks it
up. `now-playing.json` next to the socket says what is on.
