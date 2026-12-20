"""Reading and writing files under out/Default, which the build wrote: as data, never followed.

Every read here opens a regular file without following a link where the system can tell
(O_NOFOLLOW), and checks that it is one where it cannot (Windows); a directory is real when it is
not a link or a junction. Everything the ThinLTO cache code reads under the build tree goes
through these.
"""

from __future__ import annotations

import hashlib
import os
import stat

O_BINARY = getattr(os, 'O_BINARY', 0)
O_NOFOLLOW = getattr(os, 'O_NOFOLLOW', 0)


class Refused(Exception):
    """The input is not what this code writes, or not of this tree"""


def regular(path):
    """Whether path is a regular file, and not a link to one"""
    try:
        return stat.S_ISREG(os.lstat(path).st_mode)
    except (FileNotFoundError, NotADirectoryError):
        return False


def real_dir(path):
    """Whether path is a directory, and not a link or junction to one"""
    try:
        info = os.lstat(path)
    except (FileNotFoundError, NotADirectoryError):
        return False
    return stat.S_ISDIR(info.st_mode) and not getattr(info, 'st_reparse_tag', 0)


def open_regular(path, flags=os.O_RDONLY, mode=0o644):
    """A file descriptor of a regular file, opened without following a link

    With O_CREAT (and O_EXCL, as the callers pass it) the file is new; otherwise path must be a
    regular file before it is opened and after.
    """
    if not flags & os.O_CREAT and not regular(path):
        raise Refused(f'{path} is not a regular file')
    fd = os.open(path, flags | O_BINARY | O_NOFOLLOW, mode)
    if not stat.S_ISREG(os.fstat(fd).st_mode):
        os.close(fd)
        raise Refused(f'{path} is not a regular file')
    return fd


def read_regular(path, limit):
    """The bytes of a regular file, at most limit of them"""
    with os.fdopen(open_regular(path), 'rb') as stream:
        size = os.fstat(stream.fileno()).st_size
        if size > limit:
            raise Refused(f'{path} is over {limit} bytes')
        data = stream.read(size + 1)
    if len(data) != size:
        raise Refused(f'{path} changed while it was read')
    return data


def sha256_file(path):
    digest = hashlib.sha256()
    with os.fdopen(open_regular(path), 'rb') as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


def same_file(left, right):
    """Whether two regular files hold the same bytes"""
    with os.fdopen(open_regular(left), 'rb') as a, os.fdopen(open_regular(right), 'rb') as b:
        if os.fstat(a.fileno()).st_size != os.fstat(b.fileno()).st_size:
            return False
        while True:
            x, y = a.read(1 << 20), b.read(1 << 20)
            if x != y:
                return False
            if not x:
                return True


def set_times(path, when):
    """Sets a file's access and modification times, on the link itself where it can"""
    if os.utime in os.supports_follow_symlinks:
        os.utime(path, (when, when), follow_symlinks=False)
    else:
        os.utime(path, (when, when))


def write_text(path, text):
    """Writes a small text file: through a new file next to it, then a rename over the old one"""
    path = os.fspath(path)
    if os.path.lexists(path) and not regular(path):
        raise Refused(f'{path} is not a regular file')
    partial = path + '.partial'
    if os.path.lexists(partial):
        os.remove(partial)
    fd = open_regular(partial, os.O_WRONLY | os.O_CREAT | os.O_EXCL)
    with os.fdopen(fd, 'w', encoding='utf-8', newline='\n') as stream:
        stream.write(text)
    os.replace(partial, path)
