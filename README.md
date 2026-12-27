# mdoor

Run a DOS door from **Mystic BBS on Windows**, including 64-bit Windows.
mdoor starts a fresh DOS machine for each call, connects the game's COM1
port to the caller, and returns control to Mystic when the batch file ends.
There is no DOS window to manage and no separate DOSBox installation.

This is for doors that talk to a serial port, either directly or through
a DOS FOSSIL driver. The caller sees what the door sends to COM1. A game
that only writes to the DOS screen will appear blank.

mdoor handles Telnet commands and quotes literal `FF` bytes, including
during binary transfers such as ZMODEM. Mystic still handles login and
the caller's connection. One [Mystic menu entry](#4-add-one-menu-entry-for-ssh-and-telnet)
can serve both SSH and Telnet callers.

## Set up a door

These instructions target Mystic 1.12 A48 for Windows. The example uses
`C:\MYSTIC` for Mystic and `C:\DOORS\GAME` for one DOS game. Substitute
your own directories and the startup command from your door's manual.

### 1. Install mdoor

Download the Windows ZIP from **Releases** on the project's GitHub page.
Choose the build that matches **Mystic**, even if Windows itself is 64-bit.

| Mystic build | Download |
| --- | --- |
| Win32 | `mdoor-windows-x86.zip` |
| Win64 | `mdoor-windows-x64.zip` |

Copy `mdoor.exe` to `C:\MYSTIC`. The emulator is built in. Supply your
own game and, if needed, its DOS FOSSIL driver.

### 2. Prepare the game directory

Put the game, configuration and support files in `C:\DOORS\GAME`.
Configure the door to use **COM1** and read `D:\DOOR.SYS`. Inside DOS
the drives look like this.

| DOS path | Windows location | Access |
| --- | --- | --- |
| `C:\` | Folder containing the batch file, here `C:\DOORS\GAME` | Read and write |
| `D:\` | The node's temporary folder for Telnet, or a snapshot for SSH | Read-only through D |

The DOS batch file can use the same paths on either transport, including
`D:\DOOR.SYS`, `D:\DORINFO1.DEF` and `D:\CHAIN.TXT`. For Telnet, D maps
the entire node folder in place, including `door32.sys`. For SSH, Mystic
removes the DOS drops as soon as DD returns, so D maps a temporary copy.
If the directories overlap, files reachable through C remain writable
through C.

Use local Windows paths under 260 characters. Host directories can have
spaces. Use DOS 8.3 names for the batch file and files the game needs.
Only one caller can use a given game directory at a time. For independent
games on multiple nodes, give each node a separate copy of the game.

### 3. Write START.BAT

Create `C:\DOORS\GAME\START.BAT`. It runs from `C:\` **inside DOS**.
If the door drives COM1 itself, a typical batch file is

```bat
@echo off
C:\GAME.EXE D:\DOOR.SYS
```

If the game expects a **FOSSIL driver**, load a DOS driver that supports
an emulated UART before starting the game. Both run in the same DOS machine.

```bat
@echo off
C:\FOSSIL.COM
if errorlevel 1 goto done
C:\GAME.EXE D:\DOOR.SYS
:done
```

Replace the example filenames, arguments and driver success check as
needed. Some games take the drop-file directory or use a configuration
file instead of a command-line argument. COM1 starts at 115200 baud,
8N1, I/O base `0x3F8`, IRQ 4. The driver or game can change the UART settings.

### 4. Add one menu entry for SSH and Telnet

Use the included [MPL script](examples/mdoor.mps) for a board that accepts
SSH. Each caller stays on **one Mystic node**. You can use this setup on
an SSH-only board without enabling Mystic's Telnet server.

1. Copy `examples\mdoor.mps` into the script directory for your Mystic theme.
2. Edit `Runner` and `Batch` at the top of the script. Keep the trailing space
   in `Runner` and the double quotes around the batch file path. Use a path
   without spaces for `mdoor.exe` so Mystic's Windows command shell can run it.
3. In that directory, run `C:\MYSTIC\MPLC.EXE mdoor.mps`. Check that the
   compiler produced `mdoor.mpx`. Recompile after any change.
4. In the menu editor, add **GX – Execute MPL Program** with **Data** set
   to `mdoor`. The script runs the door itself. Leave out any separate D3
   or DD action on that menu key.

For another game, give the script a different base name, change `Batch`,
compile it and use the new base name as the GX data. If you previously
installed the two-node workaround, remove its SSH forwarding block from
`connect.mps` and recompile that script. This setup runs only when the
caller selects the game.

#### Telnet-only shortcut

On a Telnet-only board you can skip MPL. Choose **D3 – Execute DOOR32 Door
Program** and put this single line in the **Data** field.

```text
C:\MYSTIC\MDOOR.EXE --no-window --telnet "%Pdoor32.sys" "C:\DOORS\GAME\START.BAT"
```

Keep `%P` as written. [Mystic expands it](https://wiki.mysticbbs.com/doku.php?id=menu_commands#external_doors)
to the current node's temporary directory with a trailing backslash. D3
creates the drop files and passes the connected socket to mdoor. Running
the same command at a Windows prompt with an old drop file won't reproduce
that handoff.

### 5. Test from a caller's terminal

Try each transport you offer. Start the game, check the caller's name,
type a few commands and exit. Confirm Mystic accepts the next menu key
on the original node. Hang up during a second call and check that the next
caller can start the game. For file transfers, try a binary download over
each connection and verify the received file's CRC.

## How SSH works

```text
SSH caller ── SSH ── Mystic node ── loopback Telnet ── mdoor ── COM1 ── DOS game
```

Mystic handles SSH throughout. On Windows A48, D3 hands the door the
encrypted network socket for SSH callers. The drop files do not distinguish
SSH from Telnet. The script checks Mystic's `ServerType` at the menu
instead. Telnet takes the direct D3 path. For SSH (`ServerType = 2`),

1. `DD` runs `mdoor.exe --no-window --listen "%PDOOR.SYS" "C:\DOORS\GAME\START.BAT"`.
   The launcher starts a background worker. The worker locks the game
   directory, copies the node's regular files into a temporary subdirectory
   and listens on a free TCP port on `127.0.0.1`. The launcher writes the
   port to `MDOOR.PORT` in the node folder and returns. Mystic can now
   remove its original drop files.
2. The script reads and removes `MDOOR.PORT`, then uses Mystic's
   [outbound Telnet command](https://wiki.mysticbbs.com/doku.php?id=menu_commands#internet_related)
   (`IT`) to connect directly to the worker. The listener accepts one
   connection and closes. If no connection arrives in 15 seconds, the
   worker exits and releases the game.
3. Game exit or hangup ends the local connection and the worker removes
   its copies. A connected caller returns to the same Mystic menu.

Keep the node's temporary directory writable by Mystic and reserve
`MDOOR.PORT` for this script. The worker copies regular files at the top
level only, skipping links and subdirectories. Keep large files elsewhere.
Use this on a trusted Windows host. The local listener accepts the first
loopback client without authenticating it. No port forwarding is needed.

Both Windows A48 MPL compilers accept the example. Automated tests under
Wine exercise the mdoor side of both handoffs. A live Mystic SSH session,
including binary transfers through Mystic's outbound Telnet client, still
needs verification.

## Options and troubleshooting

```text
mdoor.exe [--no-window] [--telnet | --raw] door32.sys START.BAT
mdoor.exe [--no-window] --listen DOOR.SYS START.BAT
```

- `--telnet` is the default. At every launch, mdoor sends `DO BINARY` and
  `WILL BINARY` to request eight-bit data in both directions. It starts the
  game without waiting for a reply, preserves CR NUL and escapes data IACs.
  A client that refuses BINARY may still corrupt file transfers.
- `--raw` passes every byte unchanged. Use it only when the host hands the
  door a decoded TCP stream with no Telnet commands.
- `--listen` starts the single-use Telnet listener for the SSH script.
  It requires `DOOR.SYS` and cannot be combined with `--raw`.
- `--no-window` skips attaching to the parent's console. Without it, mdoor
  can use an existing console for diagnostics. Neither mode opens a window.

| Symptom | What to check |
| --- | --- |
| Returns immediately | Check the paths and make sure no other node has the same game directory open. |
| Blank screen | Verify COM1 or the FOSSIL setup. DOS console output stays local. |
| Game asks for caller details | Check the game's drop-file format and its path on D. |
| Corrupt downloads | Check BINARY negotiation in both directions and the framing on the socket handed to mdoor. |
| SSH caller disconnects on launch | Check that the menu key runs GX with the updated script. Direct D3 is for Telnet only. |

Diagnostics go to standard error. The `--listen` launcher returns 0 once
the worker is ready, or 256 on startup failure. DD cannot report the
background game's exit status. Direct D3 runs return the DOS errorlevel
(0–255), `256` for launch or emulator errors, and `257` for connection
loss or an output stall lasting 15 seconds.

## Source and license

See `BUILDING.md` in the source repository for build, test and release
instructions. mdoor is licensed under the GNU General Public License
version 2 or later. See `LICENSE`. It embeds
[libdosbox](https://gitlab.synchro.net/Deuce/libdosbox), based on DOSBox-X.
Each release includes the corresponding mdoor and libdosbox source archives.
