#!/usr/bin/python3 -IB
# NFS Hot Pursuit 2. GPL-3.0-or-later.
"""The installer's copy step: the game's files from the player's disc image into the game folder.

    copy_disc.py <disc image> <game folder> <port data folder>    everything: NFSHP2/ and data/ (the program + the port's own files)
    copy_disc.py --port-files <game folder> <port data folder>    a rebuild: the port's own files in data/ alone, from this version
    copy_disc.py --check <game folder>                            can the game be built from these files? (undoes a copy cut short first)

The disc's files go to <game folder>.part first. Then each of NFSHP2 and data takes its place in the game folder; what was there
waits in <game folder>.old, and goes back if anything fails, on Stop, or at the next run after a kill (recover). Nothing else in the
game folder is touched. Output: `PROGRESS <0-100> <text>`; on failure one `ERROR <message>` line and exit 1.
"""
import os
import shutil
import signal
import stat
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import hp2_disc as disc  # noqa: E402

PARTS = ("NFSHP2", "data")


class CopyError(Exception):
    pass


def say(kind, text):
    print("%s %s" % (kind, "".join(c for c in str(text) if c >= " " and c != "\x7f")), flush=True)


def size_of(folder):
    total = 0
    for root, _dirs, files in os.walk(folder):
        for name in files:
            try:
                total += os.lstat(os.path.join(root, name)).st_size
            except OSError:
                pass
    return total


def remove(path):
    if os.path.isdir(path) and not os.path.islink(path):
        shutil.rmtree(path)
    elif os.path.lexists(path):
        os.remove(path)


def extract(image, part):
    os.makedirs(os.path.join(part, "data"))
    total = max(1, os.path.getsize(image))
    p = subprocess.Popen([disc.BSDTAR, "-xf", image, "-C", part, "NFSHP2", disc.PROGRAM], stderr=subprocess.PIPE)
    try:
        while p.poll() is None:
            say("PROGRESS", "%d Copying the game's files" % min(97, size_of(part) * 97 // total))
            try:
                p.wait(2)
            except subprocess.TimeoutExpired:
                pass
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
    if p.returncode != 0:
        why = p.stderr.read().decode("utf-8", "replace").strip().splitlines()
        raise CopyError("Reading the disc image failed (%s)." % (why[-1] if why else "no reason given"))
    for root, dirs, files in os.walk(part):             # the disc's files come out read-only
        for name in dirs + files:
            path = os.path.join(root, name)
            os.chmod(path, os.stat(path).st_mode | stat.S_IWUSR)
    os.rename(os.path.join(part, disc.PROGRAM), os.path.join(part, "data", disc.PROGRAM))


def put_port_files(port_data, data):
    """The port's own data files over those in <game>/data; the program there stays. Each file changes in one rename."""
    for root, _dirs, files in os.walk(port_data):
        to = os.path.join(data, os.path.relpath(root, port_data))
        os.makedirs(to, exist_ok=True)
        for name in files:
            out = os.path.join(to, name)
            shutil.copyfile(os.path.join(root, name), out + ".new")
            os.replace(out + ".new", out)


def recover(dest):
    """Undo a swap that was cut short: what it had moved to <dest>.old goes back. <dest>.done: it was finished, only the old
    files were still being deleted."""
    if os.path.isdir(dest + ".old"):
        for name in PARTS:
            if os.path.lexists(os.path.join(dest + ".old", name)):
                remove(os.path.join(dest, name))
                os.makedirs(dest, exist_ok=True)
                os.rename(os.path.join(dest + ".old", name), os.path.join(dest, name))
        shutil.rmtree(dest + ".old")
    if os.path.isdir(dest + ".done"):
        shutil.rmtree(dest + ".done")


def swap(part, dest):
    recover(dest)
    os.makedirs(dest, exist_ok=True)
    os.makedirs(dest + ".old")
    try:
        for name in PARTS:
            if os.path.lexists(os.path.join(dest, name)):
                os.rename(os.path.join(dest, name), os.path.join(dest + ".old", name))
            os.rename(os.path.join(part, name), os.path.join(dest, name))
        signal.signal(signal.SIGTERM, signal.SIG_IGN)   # from here on it is done
        os.rename(dest + ".old", dest + ".done")
    except BaseException:
        recover(dest)
        raise
    shutil.rmtree(dest + ".done", ignore_errors=True)
    shutil.rmtree(part, ignore_errors=True)


def install(image, dest, port_data):
    part = dest + ".part"
    recover(dest)
    remove(part)
    try:
        extract(image, part)
        put_port_files(port_data, os.path.join(part, "data"))
        problem = disc.installed_problem(part)
        if problem:
            raise CopyError("The files on this disc image are not complete (%s)." % problem)
        swap(part, dest)
    finally:
        shutil.rmtree(part, ignore_errors=True)
    say("PROGRESS", "100 Copied")


def stopped(_signal, _frame):
    raise KeyboardInterrupt


def main(argv):
    signal.signal(signal.SIGTERM, stopped)
    try:
        if len(argv) == 3 and argv[1] == "--check":
            recover(argv[2].rstrip("/"))
            problem = disc.installed_problem(argv[2])
            if problem:
                raise CopyError("The game files in %s cannot be used (%s). Close this window and open the installer again, choose Remove "
                                "(your saves are kept), then install from your disc image." % (argv[2], problem))
        elif len(argv) == 4 and argv[1] == "--port-files":
            put_port_files(argv[3], os.path.join(argv[2], "data"))
        elif len(argv) == 4 and not argv[1].startswith("--"):
            install(argv[1], argv[2].rstrip("/"), argv[3])
        else:
            print(__doc__, file=sys.stderr)
            return 2
    except KeyboardInterrupt:
        return 143
    except (CopyError, OSError) as e:
        say("ERROR", e if isinstance(e, CopyError) else "The game files could not be copied: %s." % (e.strerror or e))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
