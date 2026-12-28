"""Short-lived export fixtures. Keep caller-owned inputs and test receipts outside these scopes."""

from contextlib import contextmanager
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import shutil
import struct
import tempfile


@contextmanager
def package_copy(source, work, name):
    """Only the fresh copy may be corrupted by a negative test."""
    with tempfile.TemporaryDirectory(dir=work, prefix=name + "-") as folder:
        yield Path(shutil.copytree(source, folder, dirs_exist_ok=True))


@contextmanager
def junction(link, target):
    """Own only the directory entry we created, including on partial setup failure."""
    link.mkdir()
    original = link.lstat()
    try:
        _set_junction(link, target)
        yield link
    finally:
        # Never resolve the link for deletion or traverse the target.
        if not os.path.samestat(original, link.lstat()):
            raise RuntimeError(f"Refusing to remove a replaced junction: {link}")
        link.rmdir()


def _set_junction(link, target):
    """Create a directory junction in our scratch tree, without a shell or elevation."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                  wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.DeviceIoControl.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                      ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.CreateFileW(str(link), 0x40000000, 7, None, 3, 0x02200000, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        substitute = ("\\??\\" + str(target.resolve())).encode("utf-16-le")
        display = str(target.resolve()).encode("utf-16-le")
        paths = substitute + b"\0\0" + display + b"\0\0"
        data = struct.pack("<IHHHHHH", 0xA0000003, 8 + len(paths), 0, 0, len(substitute),
                           len(substitute) + 2, len(display)) + paths
        buffer = ctypes.create_string_buffer(data)
        returned = wintypes.DWORD()
        if not kernel.DeviceIoControl(handle, 0x900A4, buffer, len(data), None, 0, ctypes.byref(returned), None):
            raise ctypes.WinError(ctypes.get_last_error())
    finally:
        kernel.CloseHandle(handle)
