# Console queue

[Documentation](README.md)

dc-load-ip serves one `kos-tool` client at a time. When several shells,
scripts or agents share one Dreamcast, a second upload can break the first
one's session. enDjinn's [`environ.sh`](../environ.sh) and the tools in
[`tools/dctool/`](../tools/dctool) queue clients on a lock instead, and give
the console to whoever asked first. They are zsh scripts and need zsh's
`zsh/system` module.

## Setting up

`environ.sh` is the maintainer's shell setup. Source it from zsh:

```sh
source /path/to/enDjinn/environ.sh
```

It sources `/opt/toolchains/dc/kos/environ.sh`, adds `/opt/toolchains/dc/bin`
to `PATH`, puts `tools/dctool` on `PATH`, sets default `DCTOOL_HOST` and
`PFX_HOST` addresses, and finally sources `environ.local.sh` from the same
directory if it exists.

Machine-specific settings belong in `environ.local.sh`, which git ignores.
Copy [`environ.local.sh.example`](../environ.local.sh.example) and set:

| Variable | Meaning |
| --- | --- |
| `DCTOOL_HOST` | Address of the Dreamcast running dc-load-ip. |
| `PFX_HOST` | Address of the PixelFX HDMI mod, used for remote restarts. |
| `PFX_USER`, `PFX_PASSWD` | PixelFX login. Leave empty to be asked when a restart is needed. |

## How the queue works

Whoever holds `/tmp/dctool-<host>.lock` owns the console. A client that wants
it draws a numbered ticket in `/tmp/dctool-<host>.queue/` and waits; only the
client with the lowest ticket tries the lock, so clients get the console in
the order they asked. [`dctool-lock.zsh`](../tools/dctool/dctool-lock.zsh)
does this for `kos-tool-queued`, `dctool_lock` and `dctool-run`.

A client that finds the console busy prints who holds it (from
`/tmp/dctool-<host>.who`) and its ticket, and waits up to
`DCTOOL_LOCK_WAIT` seconds (default 900; 10800 for `dctool-run`). If it is
still not its turn it gives up its ticket and exits with status 75.

The lock and every ticket are POSIX locks held by their processes, which the
kernel releases when a process ends, however it ends. A ticket whose owner has
gone is removed by the next client in line, so a killed waiter does not hold
up the queue. The `/tmp` files are not the locks themselves and need no
cleaning up.

`kos-tool-queued` takes the same arguments as `kos-tool`. Except for `--ready`
probes, it waits in line for the console and then replaces itself with
`kos-tool`, so the lock lasts exactly as long as that process. The host is
`DCTOOL_HOST`, or the host given with `-t HOST[:PORT]`.

Plain `kos-tool` is the real tool and takes no lock. On a shared console, use
`kos-tool-queued`, `dctool-run`, or hold `dctool_lock`.

## Holding the console for several runs

`dctool_lock` takes the same lock for the current shell, so that a sequence
of uploads, resets and captures is not interleaved with anyone else's.
Inside it, use plain `kos-tool`; `kos-tool-queued` skips the lock its shell
already holds. `dctool_unlock` releases it, as does closing the shell.

```sh
dctool_lock || return
kos-tool -t "$DCTOOL_HOST" -x bin/my-game.elf
# … more runs that must not be interleaved …
dctool_unlock
```

`dctool_clients` lists running `kos-tool` processes other than `--ready`
probes.

`dctool_queue [HOST]` shows the state of one console (default `DCTOOL_HOST`):

- **holder:** the process that holds the lock, from the `.who` file.
- **running:** the `kos-tool` client running on that console.
- **waiting:** the tickets in line, first in line first, each with who drew
  it. A ticket marked `(gone)` belongs to a client that has ended; the next
  client removes it.
- **also has the lock file open:** any other process with the lock file
  open, such as a shell from before the queue had tickets.

A shell that sourced an older `environ.sh` keeps the old `dctool_lock`, which
takes the lock without a ticket and so goes past the line. Source
`environ.sh` again, or start a new shell, after updating enDjinn.

## Checking that the console is ready

`ensure_dctool_ready` checks that dc-load-ip answers `kos-tool --ready`,
waiting up to six seconds. If it does not, it restarts the console through the
PixelFX system-restart endpoint and waits up to 30 seconds for the loader.
It holds the console lock while it does this, and asks for `DCTOOL_HOST` and
the PixelFX details if they are not set.

A `kos-tool` client that was started without the lock is never killed by
default. `ensure_dctool_ready` waits `DCTOOL_WAIT` seconds (default 0) for it
to finish and otherwise reports the console busy with status 75.
`DCTOOL_FORCE=1` stops such clients instead.

A PixelFX restart also disturbs anything else attached to the console, such
as HDMI capture, so it is meant only for a loader that does not respond. For
an ordinary reset use the loader instead:
`kos-tool-queued -t "$DCTOOL_HOST" -r`.

## Running programs: dctool-run

[`dctool-run`](../tools/dctool/dctool-run) runs one or more programs on the
console, each in its own folder, and never restarts the console. It needs
only zsh, `kos-tool` and GNU `timeout` (`gtimeout` from Homebrew's coreutils),
not the rest of enDjinn, so any project can call it from enDjinn's checkout.

```sh
dctool-run -o build/hw --stage build/assets/afx --video \
  base=build/a/game.elf test=build/b/game.elf
```

For each program, in order, it:

1. waits in line for the console (it goes back in line before each program,
   unless `--hold` keeps the console for all of them),
2. checks that dc-load-ip is idle,
3. runs the program with `kos-tool` under a timeout (`--timeout`, default
   900 s; the program should end itself, the timeout is a backstop),
4. checks that dc-load-ip comes back,
5. gives the console to the next client, and prints one line:
   `NAME rc=STATUS SECONDSs FOLDER`.

Each run's folder, `OUT/NAME-YYYYmmdd-HHMMSS/` (`--out`, default
`./build/hw`), is mounted as `/pc` on the console unless `--mount` names
another, so files the program writes to `/pc` land in it. It holds
`console.log` (everything the program printed), `run.txt` (the ELF, its
sha256 and git commit, the console, times and status) and any captures:

| Option | Capture |
| --- | --- |
| `--video` | the HDMI capture, 60 fps h264, `video.mp4`; `--video-size` (default 1920x1080) and `--video-bitrate` (default 12M) |
| `--stills SECS` | a 640x480 still every SECS seconds, `still_NNN.jpg` |
| `--audio` | the HDMI capture's sound, every sample, `audio.wav` (through [`hdmi-audio.swift`](../tools/dctool/hdmi-audio.swift)) |
| `--capture-after REGEX` | start the captures when `console.log` matches REGEX, not at the upload |

The capture devices are opened by name: `DCTOOL_HDMI_VIDEO` and
`DCTOOL_HDMI_AUDIO` (default the Live Gamer Ultra's).

Captures run only while `dctool-run` holds the console: they stop before it
gives the console to the next client. A capture that failed (no file, or
ffmpeg or the recorder reported an error) is named in the summary line and
in `run.txt`.

With `--mount`, several clients may share one folder as `/pc`. `--clean GLOB`
removes matching files from it just before the upload and `--collect GLOB`
moves matching files from it into the run folder after the run, both while
the console is held, so one client cannot delete or pick up another's files.
Both take only plain files directly in the mounted folder, never folders or
symlinks; they refuse a pattern with `/` or `..`, or one that matches every
name (`*`), and `run.txt` lists what they removed or moved.

If dc-load-ip does not answer before a run, or does not come back after one,
`dctool-run` saves one HDMI frame of the screen as `hang.png`, says so and
stops with status 3 or 4, without trying the remaining programs. It never
resets the console, through the loader or the PixelFX: a person looks first.
The timeout stops `kos-tool`, not the program on the console, so a run that
times out always ends the queue this way.

It keeps the Mac awake for the whole queue (`caffeinate -dimsu`): a Mac that
sleeps mid-run stalls `kos-tool` and the timeout's clock alike and leaves the
console running without a host. It also refuses to start while the Mac is in
a dark wake (awake for maintenance with the display off, which
`pmset -g systemstate` shows as no `Graphics` capability), after first trying
to wake it fully.

It refuses an ELF whose image leaves under 1 MB of the 16 MB of RAM
(`--min-free-kb`), since such a program dies before KOS prints anything and
leaves the console without a loader. `--report CMD` runs CMD with the run
folder as its last argument after each run, for a project's own checks.
`dctool-run --help` lists every option and exit status.
