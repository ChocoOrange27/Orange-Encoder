// SPDX-License-Identifier: GPL-3.0-only
// Local test builds only. The UPK always uses the Linux descriptor paths.
package main

import "os"

const nonblock = 0

func canWrite(p string) bool      { return true }
func dirWritable(f *os.File) bool { return canWrite(f.Name()) }
