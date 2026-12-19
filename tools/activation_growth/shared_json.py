"""Bounded JSON snapshots with the best available Windows sharing.

FILE_SHARE_DELETE permits replacement on supporting filesystems. The enrolled
exFAT SSD can still deny replacement while a reader is open. Mutable telemetry
may therefore defer a contended snapshot; critical evidence must still publish.
Legacy pinned helpers remain unchanged.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import threading
import time


def open_shared(path):
    """Return a read-only binary stream with Windows read/write/delete sharing."""
    if os.name != "nt":
        return Path(path).open("rb")
    import ctypes
    from ctypes import wintypes
    import msvcrt

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                       ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    create.restype = wintypes.HANDLE
    close = kernel.CloseHandle
    close.argtypes = [wintypes.HANDLE]
    close.restype = wintypes.BOOL
    # GENERIC_READ; FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    # OPEN_EXISTING; FILE_FLAG_SEQUENTIAL_SCAN.
    handle = create(str(Path(path).absolute()), 0x80000000, 0x7, None, 3, 0x08000000, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        descriptor = msvcrt.open_osfhandle(int(handle), os.O_RDONLY | os.O_BINARY)
    except BaseException:
        close(handle)
        raise
    try:
        return os.fdopen(descriptor, "rb")
    except BaseException:
        os.close(descriptor)
        raise


def read_bytes(path, *, maximum_bytes=16 * 1024**2):
    if type(maximum_bytes) is not int or maximum_bytes < 0:
        raise ValueError("A nonnegative byte bound is required")
    with open_shared(path) as stream:
        if os.fstat(stream.fileno()).st_size > maximum_bytes:
            raise ValueError("Mutable JSON snapshot exceeds its byte bound")
        data = stream.read(maximum_bytes + 1)
    if len(data) > maximum_bytes:
        raise ValueError("Mutable JSON snapshot grew beyond its byte bound")
    return data


def read_json(path, *, maximum_bytes=16 * 1024**2):
    return json.loads(read_bytes(path, maximum_bytes=maximum_bytes).decode("utf-8-sig"))


def publish_json(path, value, *, critical=True):
    """Atomically publish, or defer telemetry on known Windows contention.

    Critical evidence retries for 30 seconds and raises on failure. Telemetry
    retries for 250 ms and returns False only for access/sharing/lock contention
    during replacement. Write errors, invalid JSON and unrelated OS errors raise.
    One pending snapshot per path/writer bounds deferred temporary storage.
    """
    path = Path(path)
    text = json.dumps(value, indent=2, allow_nan=False) + "\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    pending = path.with_name(f"{path.name}.{os.getpid()}.{threading.get_ident()}.snapshot.tmp")
    pending.write_text(text, encoding="utf-8")
    deadline = time.monotonic() + (30.0 if critical else 0.25)
    while True:
        try:
            os.replace(pending, path)
            return True
        except OSError as error:
            contention = os.name == "nt" and getattr(error, "winerror", None) in (5, 32, 33)
            if not contention:
                raise
            if time.monotonic() >= deadline:
                if critical:
                    raise
                return False
            time.sleep(0.02)
