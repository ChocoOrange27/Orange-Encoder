// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"os"
	"syscall"
)

const nonblock = syscall.O_NONBLOCK

// Creating a file requires both write and search permission on the directory.
const createAccess = 2 | 1 // W_OK | X_OK

func canWrite(p string) bool { return syscall.Access(p, createAccess) == nil }

func dirWritable(f *os.File) bool {
	// Test the directory we opened inside the grant, even if it was renamed.
	return syscall.Faccessat(int(f.Fd()), ".", createAccess, 0) == nil
}
