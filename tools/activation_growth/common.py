"""Small shared IO/process safeguards; no native work occurs on import."""
from __future__ import annotations
import contextlib
import ctypes
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import shutil
import threading
import time
import uuid

ROLES = (0, 1, 2, 3, 5, 6)
GIB = 1024 ** 3
class LeaseBusy(TimeoutError): pass

def now(): return dt.datetime.now(dt.timezone.utc).isoformat()
def require(condition, message):
    if not condition: raise ValueError(message)

def retry(action, timeout=3.):
    deadline = time.monotonic() + timeout
    delay = .01
    while True:
        try: return action()
        except OSError as error:
            transient = getattr(error, "winerror", None) in (5, 32, 33) or isinstance(error, PermissionError) and error.errno in (None, 13)
            if not transient or time.monotonic() >= deadline: raise
            time.sleep(min(delay, max(0., deadline - time.monotonic())))
            delay = min(.1, delay * 2)

def read_bytes(path): return retry(Path(path).read_bytes)
def read(path): return json.loads(read_bytes(path).decode("utf-8-sig"))
def canonical(value): return json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()
def object_hash(value): return hashlib.sha256(canonical(value)).hexdigest()

def digest(path):
    def run():
        h = hashlib.sha256()
        with Path(path).open("rb") as stream:
            for block in iter(lambda: stream.read(1024 ** 2), b""): h.update(block)
        return h.hexdigest()
    return retry(run)

def identity(path):
    path = retry(lambda: Path(path).resolve(strict=True))
    return {"path": str(path), "bytes": retry(path.stat).st_size, "sha256": digest(path)}

def verify(pin):
    path = Path(pin["path"])
    require(retry(path.stat).st_size == pin["bytes"] and digest(path) == pin["sha256"], f"Pinned file changed: {path}")

def save(path, value):
    path = Path(path)
    retry(lambda: path.parent.mkdir(parents=True, exist_ok=True))
    temporary = path.with_name(f"{path.name}.{os.getpid()}.{threading.get_ident()}.{uuid.uuid4().hex}.tmp")
    text = json.dumps(value, indent=2, allow_nan=False) + "\n"
    retry(lambda: temporary.write_text(text, encoding="utf-8"))
    retry(lambda: os.replace(temporary, path))

def immutable_json(path, value):
    path = Path(path)
    if path.exists():
        require(read(path) == value, f"Preserve differing immutable manifest: {path}")
    else: save(path, value)

def verified_copy(source, destination):
    source, destination = Path(source), Path(destination)
    expected = digest(source)
    if destination.exists():
        require(digest(destination) == expected, f"Preserve differing evidence copy: {destination}")
    else:
        retry(lambda: destination.parent.mkdir(parents=True, exist_ok=True))
        temporary = destination.with_name(destination.name + "." + uuid.uuid4().hex + ".tmp")
        retry(lambda: shutil.copy2(source, temporary))
        require(digest(temporary) == expected, "Evidence copy SHA mismatch")
        retry(lambda: os.replace(temporary, destination))
    require(digest(destination) == expected, "Evidence changed after copy")
    return {"path": str(destination.absolute()), "bytes": destination.stat().st_size, "sha256": expected}

@contextlib.contextmanager
def mutex(name, wait_ms=30000):
    require(os.name == "nt", "Native experiment leases require Windows")
    from ctypes import wintypes as w
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.argtypes = [ctypes.c_void_p, w.BOOL, w.LPCWSTR]
    kernel.CreateMutexW.restype = w.HANDLE
    kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
    kernel.ReleaseMutex.argtypes = kernel.CloseHandle.argtypes = [w.HANDLE]
    handle = kernel.CreateMutexW(None, False, name)
    require(handle, "Cannot create experiment lease")
    owned = False
    try:
        result = kernel.WaitForSingleObject(handle, wait_ms)
        if result == 258: raise LeaseBusy("Another coordinated native writer owns the lease")
        require(result in (0, 128), "Experiment lease unavailable")
        owned = True
        yield
    finally:
        if owned: kernel.ReleaseMutex(handle)
        kernel.CloseHandle(handle)

def native_processes():
    from ctypes import wintypes as w
    class Entry(ctypes.Structure):
        _fields_ = [("size", w.DWORD), ("usage", w.DWORD), ("pid", w.DWORD), ("heap", ctypes.c_size_t),
                    ("module", w.DWORD), ("threads", w.DWORD), ("parent", w.DWORD), ("priority", w.LONG),
                    ("flags", w.DWORD), ("exe", w.WCHAR * 260)]
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateToolhelp32Snapshot.restype = w.HANDLE
    kernel.Process32FirstW.argtypes = kernel.Process32NextW.argtypes = [w.HANDLE, ctypes.POINTER(Entry)]
    kernel.CloseHandle.argtypes = [w.HANDLE]
    handle = kernel.CreateToolhelp32Snapshot(2, 0)
    require(handle != ctypes.c_void_p(-1).value, "Cannot inspect aggregate experiment cap")
    rows = []
    try:
        entry = Entry(); entry.size = ctypes.sizeof(entry)
        more = kernel.Process32FirstW(handle, ctypes.byref(entry))
        while more:
            name = entry.exe.lower()
            if name.startswith("curved_typed_") or name.startswith("curved_") and any(token in name for token in
                    ("activation", "typed_growth", "microarena", "reduced_gpu", "lstm_only_gpu", "typed_learning")):
                rows.append({"pid": entry.pid, "name": entry.exe})
            more = kernel.Process32NextW(handle, ctypes.byref(entry))
    finally: kernel.CloseHandle(handle)
    return rows

def commit_available():
    class Status(ctypes.Structure):
        _fields_ = [("length", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [(name, ctypes.c_uint64) for name in
                    ("physical", "available_physical", "commit", "available_commit", "virtual", "available_virtual", "extended")]
    value = Status(); value.length = ctypes.sizeof(value)
    require(ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(value)), "Cannot read commit headroom")
    return value.available_commit

def fnv1a_file(path):
    def run():
        value = 14695981039346656037
        with Path(path).open("rb") as stream:
            for block in iter(lambda: stream.read(1024 ** 2), b""):
                for byte in block: value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
        return f"{value:016x}"
    return retry(run)

def boundary_stop(output_root, control_root, reason):
    """Best effort: a storage/logging failure must not mask its root cause."""
    errors = []
    for directory in (Path(output_root), Path(control_root)):
        marker = directory / "STOP_NEW_JOBS"
        try:
            if marker.exists(): return {"marker": str(marker), "already_existed": True, "errors": errors}
            with retry(lambda: marker.open("x", encoding="utf-8")) as stream:
                stream.write(json.dumps({"owner": "activation_growth", "at_utc": now(), "reason": reason,
                                         "active_jobs_preserved": True}, indent=2) + "\n")
            return {"marker": str(marker), "errors": errors}
        except FileExistsError: return {"marker": str(marker), "already_existed": True, "errors": errors}
        except Exception as error: errors.append({"path": str(marker), "error": repr(error)})
    return {"marker": None, "errors": errors}
