# How to restore this project from a backup

Written for someone who is not a programmer. Two kinds of backup exist, and
either one is enough.

---

## Option 1: the `sf3500-source.zip` file

This is just a folder of files, compressed.

1. Right-click the zip → **Extract All…** and pick a folder.
2. That's it. You now have the whole project as ordinary files.

You can open `README.md` with any text editor to read what the project is.

**Limitation:** the zip has no history — it is the project as of the moment the
zip was made, not the record of how it got there.

---

## Option 2: the `sf3500-backup.bundle` file  (recommended)

This is the more complete backup: it contains the **entire history**, every
change ever committed, in a single file. It needs one command to unpack, and
that command needs Git installed.

### What is Git, and do I have it?

Git is the tool that records changes to a project. You almost certainly have it
if you installed GitHub Desktop, or you can get it from
[git-scm.com](https://git-scm.com).

To check, open a terminal (on Windows: press Start, type `cmd`, press Enter) and
type:

```
git --version
```

If it prints a version number, you're ready.

### Unpacking the bundle

In a terminal, go to the folder containing the bundle and run:

```
git clone sf3500-backup.bundle sf3500-restored
```

That creates a new folder called `sf3500-restored` containing the project and
all of its history.

If you get "does not appear to be a git repository", make sure you typed the
file name exactly, including `.bundle`.

### Checking it worked

```
cd sf3500-restored
git log --oneline
```

You should see a list of commits — the most recent at the top.

---

## What is NOT in either backup (and why)

The backup contains **the port's own code**. It deliberately does not contain:

| Missing | Size | Why | Where it comes from |
|---|---|---|---|
| `sf/` — game data + source | ~440 MB | Copyrighted game assets | The 2024 source release |
| `devkit/` — 3DO SDK | ~450 MB | Copyrighted | The 3DO SDK |
| `opera/` — emulator source | ~4 MB | Third party (GPL) | The libretro Opera core |
| `tools/zig-*` | ~6 GB | Compiler | [ziglang.org](https://ziglang.org) |
| build outputs | — | Regenerated | Rebuild it |

So restoring the backup gives you the code, not a ready-to-run game. To build,
see the *How to build it* section of `README.md`.

`.gitignore` lists exactly what is excluded, with the same reasoning.

---

## If you ever lose this machine

You need, in order of importance:

1. **`sf3500-backup.bundle`** — keep a copy somewhere that isn't this machine
   (email it to yourself, a USB stick, cloud storage). It is the only thing
   that cannot be regenerated.
2. The zip is a convenient extra, but the bundle is strictly better.
3. The copyrighted material above (game data, SDK) has to be obtained again
   separately — it is not something a backup should carry.
