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
the caller's connection. For SSH callers, see [SSH setup](#ssh-setup)
before enabling the door.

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
| `D:\` | Mystic's temporary folder for this node, for example `C:\MYSTIC\TEMP1` | Read-only through D |

The entire node folder is visible, including `door32.sys`, `DOOR.SYS`,
`DORINFO1.DEF` and `CHAIN.TXT` when present. mdoor uses the originals
in place. If the two directories overlap, files reachable through C remain
writable through C.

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

### 4. Add the Mystic menu entry

In Mystic's menu editor, choose **D3 – Execute DOOR32 Door Program**.
Put this single line in the **Data** field.

```text
C:\MYSTIC\MDOOR.EXE --no-window --telnet "%Pdoor32.sys" "C:\DOORS\GAME\START.BAT"
```

Keep `%P` as written. [Mystic expands it](https://wiki.mysticbbs.com/doku.php?id=menu_commands#external_doors)
to the current node's temporary directory with a trailing backslash. D3
creates the drop files and passes the connected socket to mdoor. Running
the same command at a Windows prompt with an old drop file won't reproduce
that handoff.

### 5. Test from a caller's terminal

Call in over Telnet, start the game, type a few commands and exit. Check
that Mystic accepts the **next** menu key. If the door transfers files,
test a binary download and check the received file's CRC. Hang up during
a second call and confirm the next caller can start the same game.

## SSH setup

**Keep SSH in Mystic.** In the Win32 and Win64 A48 builds, D3 passes the
network socket used by the SSH session. The door needs the terminal bytes
after Mystic has processed SSH. Neither `--raw` nor `--telnet` can use an
encrypted SSH socket directly.

For a board accepting both SSH and Telnet, the optional
`examples/connect.mps` script routes SSH callers through a local Telnet
connection **before login**. The caller stays connected over SSH. An inner
Mystic node handles login, menus and doors, so both kinds of caller use
the same D3 command above.

1. Configure a Mystic Telnet listener reachable at `127.0.0.1`. The example
   uses port `2323`. Bind a dedicated listener to loopback and adjust the
   port in the script to match.
2. Allow **two nodes per bridged SSH caller**. The inner node sees the
   loopback address. Check per-IP limits, logging and any special access
   rules for local callers. Keep normal login checks on the inner node.
3. Merge the example into your theme's `connect.mps`, or copy it into
   the theme's script directory if you have no existing connection script.
   Compile it with `mplc connect.mps` from that directory.
4. Test an SSH login and a direct Telnet login. Only the SSH call should
   open a second node. Exiting the game returns to the inner Mystic menu.
   Logging off that node ends the outer SSH call.

In A48, `door32.sys` starts with `2` for both Telnet and SSH. The DOS
drop files and the door command's `%` substitutions provide no reliable
transport indicator. A loopback peer can be a Telnet caller or a proxy.

The script checks Mystic's `ServerType` before invoking its
[outbound Telnet command](https://wiki.mysticbbs.com/doku.php?id=menu_commands#outbound_connections).
It affects every SSH login using that script. To restrict individual
menu entries, Mystic's [access control strings](https://wiki.mysticbbs.com/doku.php?id=access_control)
include `OS` for secure calls and `!OS` for other calls.

Both A48 MPL compilers accept the example. The
Windows executables have passed automated loopback tests under Wine.
Live Mystic logins, the SSH bridge, FOSSIL drivers and DDO F/X transfers
still need testing on a Windows BBS.

## Options and troubleshooting

```text
mdoor.exe [--no-window] [--telnet | --raw] door32.sys START.BAT
```

- `--telnet` is the default. At every launch, mdoor sends `DO BINARY` and
  `WILL BINARY` to request eight-bit data in both directions. It starts the
  game without waiting for a reply, preserves CR NUL and escapes data IACs.
  A client that refuses BINARY may still corrupt file transfers.
- `--raw` passes every byte unchanged. Use it only when the host hands the
  door a decoded TCP stream with no Telnet commands.
- `--no-window` skips attaching to the parent's console. Without it, mdoor
  can use an existing console for diagnostics. Neither mode opens a window.

| Symptom | What to check |
| --- | --- |
| Returns immediately | Use D3, check both quoted paths, and make sure no other node has the same game directory open. |
| Blank screen | Verify COM1 or the FOSSIL setup. DOS console output stays local. |
| Game asks for caller details | Check the game's drop-file format and its path on D. |
| Corrupt downloads | Check BINARY negotiation in both directions and the framing on the socket handed to mdoor. |
| SSH caller disconnects on launch | Verify that D3 is running on the inner Telnet node. |

Diagnostics go to standard error. mdoor returns the DOS errorlevel
(0–255), `256` for launch or emulator errors, and `257` for connection
loss or an output stall lasting 15 seconds.

## Source and license

See `BUILDING.md` in the source repository for build, test and release
instructions. mdoor is licensed under the GNU General Public License
version 2 or later. See `LICENSE`. It embeds
[libdosbox](https://gitlab.synchro.net/Deuce/libdosbox), based on DOSBox-X.
Each release includes the corresponding mdoor and libdosbox source archives.
