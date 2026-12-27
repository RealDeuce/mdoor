# mdoor

Run a DOS door from **Mystic BBS on Windows or Linux**.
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

These examples target Mystic 1.12 A48. Substitute your own paths and
the startup command from your door's manual. The DOS batch file works
the same way on both platforms.

### 1. Install mdoor

Download the package matching your **Mystic** build from
[GitHub Releases](https://github.com/RealDeuce/mdoor/releases/latest).

| Mystic build | Download |
| --- | --- |
| Win32 | `mdoor-windows-x86.zip` |
| Win64 | `mdoor-windows-x64.zip` |
| Linux x86-64 | `mdoor-linux-x64.tar.gz` |

**Windows** users can copy `mdoor.exe` to `C:\MYSTIC`. The emulator is
linked into the executable.

**Linux** users can extract the package into `/opt/mdoor` on an x86-64
host. Keep the supplied `libdosbox/` directory beside the executable.
The package is built on Ubuntu 24.04. On an older distribution with
glibc 2.34 or newer you can also build from source.

```sh
mkdir -p /opt/mdoor
tar -xzf mdoor-linux-x64.tar.gz -C /opt/mdoor
```

Supply your own game and, if needed, its DOS FOSSIL driver.

### 2. Prepare the game directory

Put the game, configuration and support files in `C:\DOORS\GAME` on
Windows or `/opt/doors/game` on Linux. Give Mystic's account write access
to the game directory and its own node folders.
Configure the door to use **COM1** and read `D:\DOOR.SYS`. Inside DOS
the drives look like this.

| DOS path | Host location | Access |
| --- | --- | --- |
| `C:\` | Folder containing the batch file | Read and write |
| `D:\` | The node's temporary folder for Telnet, or a snapshot for SSH | Read-only through D |

The DOS batch file can use the same paths on either transport, including
`D:\DOOR.SYS`, `D:\DORINFO1.DEF` and `D:\CHAIN.TXT`. For Telnet, D maps
the entire node folder in place, including `door32.sys`. For SSH, Mystic
removes the DOS drops as soon as DD returns, so D maps a temporary copy.
If the directories overlap, files reachable through C remain writable
through C.

Use DOS 8.3 names for the batch file and files the game needs. Host
directories can have spaces. Windows paths must be local and under 260
characters. Linux paths are case-sensitive.

#### Multi-node games

For a game that supports multiple callers, point each node at the same
game directory. Each caller sees the shared game files on `C:` and their
own drop files on `D:`. mdoor uses libdosbox's DOS file sharing modes
and byte-range locks. The game must use them to coordinate updates.

- Enable multi-node operation in the game and configure any per-node
  work files it requires. One `START.BAT` can serve every node.
- Use the same mdoor version on every node. The game can create, rename
  and delete files during play. An open file cannot be renamed or deleted,
  even in deny-none mode. Opening a writable file in DOS compatibility
  mode gives that node exclusive access until it closes the file.
- Use a filesystem with byte-range locks. On Linux, it must support
  `flock` on directories and `fcntl` locks on files. Keep the mapped
  directories in place during play. Schedule upgrades and changes by
  other host programs for downtime.
- For a single-player door that cannot coordinate writes, limit access
  to one caller or give each node its own game directory.

### 3. Write START.BAT

Create `START.BAT` in the game directory. Use DOS line endings (CRLF),
including on Linux. It runs from `C:\` **inside DOS**.
If the door drives COM1 itself, a typical batch file is

```bat
@echo off
C:\GAME.EXE D:\DOOR.SYS
```

If the door also needs a **node number**, use `%1` in the batch file.
The supplied MPL scripts and Telnet commands below pass Mystic's `%N`
to mdoor. On node 12, for example, the following runs
`C:\GAME.EXE D:\DOOR.SYS 12`.

```bat
@echo off
C:\GAME.EXE D:\DOOR.SYS %1
```

For a game that reads an environment variable, put `SET NODE=%1` before
starting the game. Substitute the variable name the game expects.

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

Use the package's `examples/mdoor.mps` for a board that accepts SSH.
In the source tree, the Windows script is in `examples/` and the Linux
script is in `examples/linux/`. Each caller stays on **one Mystic node**.
An SSH-only board can leave Mystic's Telnet server disabled.

1. Copy `mdoor.mps` into the script directory for your Mystic theme.
2. Edit `Runner` and `Batch` at the top of the script. Keep the trailing space
   in `Runner` and the double quotes around the batch file path. Use a path
   without spaces for the mdoor executable.
3. In that directory, run `C:\MYSTIC\MPLC.EXE mdoor.mps` on Windows or
   `/mystic/mplc mdoor.mps` on Linux. Adjust the path to Mystic's compiler.
   Check for `mdoor.mpx` and recompile after any change.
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
Program** and put the line for your platform in the **Data** field.

On Windows use

```text
C:\MYSTIC\MDOOR.EXE --no-window --telnet "%Pdoor32.sys" "C:\DOORS\GAME\START.BAT" %N
```

On Linux use

```text
/opt/mdoor/mdoor --telnet "%Pdoor32.sys" "/opt/doors/game/START.BAT" %N
```

[Mystic expands](https://wiki.mysticbbs.com/doku.php?id=menu_commands#external_doors)
`%P` to the node's temporary directory with a trailing separator and
`%N` to the node number. Keep both codes as written in the menu. D3
creates the drop files and passes the connected socket to mdoor. Running
the same command at a shell prompt with an old drop file won't reproduce
that handoff.

### 5. Test from a caller's terminal

Try each transport you offer. Start the game, check the caller's name,
type a few commands and exit. Confirm Mystic accepts the next menu key
on the original node. Hang up during a second call and check that the next
caller can start the game. For a multi-node game, log in twice at once
and confirm that each player sees the right name and shared game state.
For file transfers, try a binary download over each connection and verify
the received file's CRC.

## How SSH works

```text
SSH caller ── SSH ── Mystic node ── loopback Telnet ── mdoor ── COM1 ── DOS game
```

Mystic handles SSH throughout. In A48, D3 hands the door the
encrypted network socket for SSH callers. The drop files do not distinguish
SSH from Telnet. The script checks Mystic's `ServerType` at the menu
instead. Telnet takes the direct D3 path. SSH (`ServerType = 2`) takes
the following steps.

1. `DD` runs mdoor with `--listen`, `"%PDOOR.SYS"`, the batch file path and `%N`.
   mdoor copies the node's regular files into a temporary subdirectory
   and starts a background worker on a free TCP port on `127.0.0.1`.
   The launcher writes the port number to `MDOOR.PORT` in the node folder
   and returns. Mystic can now remove its original drop files.
2. The script reads and removes `MDOOR.PORT`, then uses Mystic's
   [outbound Telnet command](https://wiki.mysticbbs.com/doku.php?id=menu_commands#internet_related)
   (`IT`) to connect directly to the worker. The listener accepts one
   connection and closes. If no connection arrives in 15 seconds, the
   worker removes its copies and exits.
3. Game exit or hangup ends the local connection and the worker removes
   its copies. A connected caller returns to the same Mystic menu.

Keep the node's temporary directory writable by Mystic and reserve
`MDOOR.PORT` for this script. The worker copies regular files at the top
level only, skipping links and subdirectories. Keep large files elsewhere.
Use this on a trusted host. The local listener accepts the first
loopback client without authenticating it. No port forwarding is needed.

Automated tests exercise the mdoor side of both handoffs. A live Mystic
SSH session, including binary transfers through Mystic's outbound Telnet
client, still needs verification.

## Options and troubleshooting

```text
mdoor [--no-window] [--telnet | --raw] door32.sys START.BAT [node]
mdoor [--no-window] --listen DOOR.SYS START.BAT [node]
```

- `node` is an optional decimal node number. mdoor passes it to the DOS
  batch file as `%1` on both launch paths.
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
  Linux accepts this option as a no-op.

| Symptom | What to check |
| --- | --- |
| Returns immediately | Check the executable, batch file, drop-file paths and directory permissions. |
| Blank screen | Verify COM1 or the FOSSIL setup. DOS console output stays local. |
| Game asks for caller details | Check the game's drop-file format and its path on D. |
| Corrupt downloads | Check BINARY negotiation in both directions and the framing on the socket handed to mdoor. |
| SSH caller disconnects on launch | Check that the menu key runs GX with the updated script. Direct D3 is for Telnet only. |

Direct D3 runs return the DOS errorlevel (0–255). The `--listen` launcher
returns 0 once ready. DD cannot report the background game's exit status.
Launch failures return 256 on Windows and 125 on Linux. Connection loss or
a 15-second output stall returns 257 on Windows and 126 on Linux. Unix exit
codes overlap possible DOS errorlevels.

## Source and license

See `BUILDING.md` in the source repository for build, test and release
instructions. mdoor is licensed under the GNU General Public License
version 2 or later. See `LICENSE`. It embeds
[libdosbox](https://gitlab.synchro.net/Deuce/libdosbox), based on DOSBox-X.
Each release includes the corresponding mdoor and libdosbox source archives.
