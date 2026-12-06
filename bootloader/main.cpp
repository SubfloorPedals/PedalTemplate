/*
 *  main.cpp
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

#include <circle/startup.h>

#include "kernel.h"

int main() {
    CKernel kernel;
    if (!kernel.Initialize()) {
        return EXIT_HALT;
    }
    // With a chainboot image registered, EXIT_REBOOT makes Circle's sysinit
    // shut down the interrupt and memory systems and jump to the image
    // instead of rebooting. EXIT_HALT parks the core without touching a GPIO.
    return kernel.Run() == ShutdownChainBoot ? EXIT_REBOOT : EXIT_HALT;
}
