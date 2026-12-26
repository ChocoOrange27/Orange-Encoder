# SPDX-License-Identifier: GPL-3.0-only
"""Orange Encoder Windows signing key. Only public SPKI and signatures leave CNG."""
from contextlib import contextmanager
import ctypes as c
from ctypes.wintypes import DWORD
import hashlib

NAME = "OrangeEncoder.Windows.Update.v1"
PROVIDER = "Microsoft Software Key Storage Provider"
ncrypt = c.WinDLL("ncrypt.dll")
crypt32 = c.WinDLL("crypt32.dll", use_last_error=True)
SIGNING_ONLY = 2  # NCRYPT_ALLOW_SIGNING_FLAG
PKCS1 = 2         # NCRYPT_PAD_PKCS1_FLAG


def require(status):
    if status:
        raise OSError(f"CNG error 0x{status & 0xffffffff:08x} for user key {NAME}")


def public_der(key):
    # X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO. pInfo contains pointers into
    # its own allocation, so keep that buffer alive through both encoding calls.
    def query(func, *args):
        size = DWORD()
        buf = None
        for _ in range(2):
            if not func(*args, buf, c.byref(size)):
                raise c.WinError(c.get_last_error())
            if buf is not None:
                return buf
            buf = c.create_string_buffer(size.value)

    info = query(crypt32.CryptExportPublicKeyInfo, key, 0xffffffff, 1)
    return query(crypt32.CryptEncodeObject, 1, c.c_void_p(8), info).raw


def sign(key, line):
    digest = hashlib.sha256(line).digest()
    padding = c.c_wchar_p("SHA256")  # BCRYPT_PKCS1_PADDING_INFO
    signature, size = c.create_string_buffer(384), DWORD()
    require(ncrypt.NCryptSignHash(key, c.byref(padding), digest, len(digest),
                                 signature, len(signature), c.byref(size), PKCS1))
    if size.value != 384:
        raise RuntimeError("Unexpected CNG signature size")
    return signature.raw


@contextmanager
def signing_key(initialize=False):
    provider, key = c.c_void_p(), c.c_void_p()
    require(ncrypt.NCryptOpenStorageProvider(c.byref(provider), PROVIDER, 0))
    try:
        settings = {"Length": 3072, "Export Policy": 0, "Key Usage": SIGNING_ONLY}
        if initialize:
            # No machine or overwrite flags. A second initialization must fail.
            require(ncrypt.NCryptCreatePersistedKey(provider, c.byref(key), "RSA", NAME, 0, 0))
            for prop, value in settings.items():
                require(ncrypt.NCryptSetProperty(key, prop, c.byref(DWORD(value)), 4, 0))
            require(ncrypt.NCryptFinalizeKey(key, 0))
        else:
            require(ncrypt.NCryptOpenKey(provider, c.byref(key), NAME, 0, 0))
        for prop, value in settings.items():
            actual, size = DWORD(), DWORD()
            require(ncrypt.NCryptGetProperty(key, prop, c.byref(actual), 4, c.byref(size), 0))
            if size.value != 4 or actual.value != value:
                raise RuntimeError(f"Unexpected CNG key property: {prop}")
        yield key
    finally:
        if key.value:
            ncrypt.NCryptFreeObject(key)
        ncrypt.NCryptFreeObject(provider)
