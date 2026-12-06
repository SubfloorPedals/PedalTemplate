/*
 *  ffconf.h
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

// FatFs configuration of the app (design D9). FatFs is configured with macros
// only, so this file is the one place in the framework that defines them
// (exception to the no-macros rule). The FatFs sources are copied from
// Circle's addon into the build directory; Circle's own FatFs library, with
// its own volume mapping and no write policy, is not linked.
//
// Volumes, one per MBR partition (storage/fatfs/diskio.cpp maps them to
// Circle's partition devices, so FatFs sees each partition as a whole volume):
//   "boot:"      partition 1  never mounted for writing; FAT writes are rejected
//   "slota:"     partition 2  mounted during an update or to read versions
//   "slotb:"     partition 3  likewise
//   "settings:"  partition 4  settings and logs
// Every sector write goes through CSdCard and its WritePolicy.
//
// Long file names are on: settings.0.json does not fit 8.3. The LFN working
// buffer is static (FF_USE_LFN 1), which is fine because only core 0 uses
// FatFs (FF_FS_REENTRANT 0).

#define FFCONF_DEF 80386 /* must match the copied ff.c */

#define FF_FS_READONLY 0
#define FF_FS_MINIMIZE 0
#define FF_USE_FIND 0
#define FF_USE_MKFS 0
#define FF_USE_FASTSEEK 0
#define FF_USE_EXPAND 0
#define FF_USE_CHMOD 0
#define FF_USE_LABEL 0
#define FF_USE_FORWARD 0
#define FF_USE_STRFUNC 0
#define FF_PRINT_LLI 0
#define FF_PRINT_FLOAT 0
#define FF_STRF_ENCODE 0

#define FF_CODE_PAGE 437
#define FF_USE_LFN 1
#define FF_MAX_LFN 255
#define FF_LFN_UNICODE 0
#define FF_LFN_BUF 255
#define FF_SFN_BUF 12
#define FF_FS_RPATH 0
#define FF_PATH_DEPTH 10

#define FF_VOLUMES 4
#define FF_STR_VOLUME_ID 1
#define FF_VOLUME_STRS "boot", "slota", "slotb", "settings"
#define FF_MULTI_PARTITION 0

#define FF_MIN_SS 512
#define FF_MAX_SS 512
#define FF_LBA64 0
#define FF_MIN_GPT 0x10000000
#define FF_USE_TRIM 0

#define FF_FS_TINY 0
#define FF_FS_EXFAT 0
#define FF_FS_NORTC 1 /* no clock: every file gets the date below */
#define FF_NORTC_MON 1
#define FF_NORTC_MDAY 1
#define FF_NORTC_YEAR 2026
#define FF_FS_CRTIME 0
#define FF_FS_NOFSINFO 0
#define FF_FS_LOCK 0
#define FF_FS_REENTRANT 0
#define FF_FS_TIMEOUT 1000
