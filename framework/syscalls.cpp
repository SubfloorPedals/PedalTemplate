/*
 *  syscalls.cpp
 *  PedalTemplate
 *
 *  Created by Thomas Bonk on 2026-12-06
 *  Copyright 2026 Thomas Bonk <thomas@meandmymac.de>
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */

// newlib system calls of the app. The app uses no newlib files: settings and
// logs go through its own FatFs (storage/fatfs). Defining these here keeps
// circle-stdlib's file glue out of the link; that glue would bring Circle's
// FatFs library, whose ff.c clashes with the app's and whose disk I/O
// bypasses the write policy. Memory allocation still comes from
// circle-stdlib (libcirclenewlib's allocator), which needs none of this.
// Same as bootloader/syscalls.cpp.

#include <circle/startup.h>

#include <sys/stat.h>
#include <sys/types.h>
#include <cerrno>

extern "C" {

namespace {

int Unsupported() {
    errno = ENOSYS;
    return -1;
}

}  // namespace

int _write(int /*file*/, const char* /*buffer*/, int /*count*/) {
    return Unsupported();
}

int _read(int /*file*/, char* /*buffer*/, int /*count*/) {
    return Unsupported();
}

off_t _lseek(int /*file*/, off_t /*offset*/, int /*whence*/) {
    return Unsupported();
}

int _close(int /*file*/) {
    return Unsupported();
}

int _fstat(int /*file*/, struct stat* /*status*/) {
    return Unsupported();
}

int _isatty(int /*file*/) {
    errno = ENOTTY;
    return 0;
}

int _kill(int /*pid*/, int /*signal*/) {
    return Unsupported();
}

int _getpid() {
    return 1;
}

// abort() and exit() end here: park the core, touching no GPIO.
void _exit(int /*status*/) {
    halt();
    for (;;) {
    }
}

}  // extern "C"
