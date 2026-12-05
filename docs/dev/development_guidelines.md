# Development Guidelines

## File Headers

C and C++ source files (`.c`, `.cpp`, `.h`, `.hpp`) shall have the following file header. Scripts and build files (shell, Makefile, CMake) carry a `SPDX-License-Identifier: Apache-2.0` comment instead.

```c
/*
 *  <filename>
 *  <package name>
 *
 *  Created by <author> on <yyyy-mm-dd>
 *  Copyright <yyyy> Thomas Bonk <thomas@meandmymac.de>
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
```

## Memory & Resource Management

* **Use RAII (Resource Acquisition Is Initialization):** Tie the lifetime of every resource (memory, file handles, locks) to the lifetime of an object so cleanup happens automatically in the destructor.
* **Avoid raw `new` and `delete`:** Use smart pointers (`std::unique_ptr` for exclusive ownership, `std::shared_ptr` only when shared ownership is genuinely needed) and standard containers (`std::vector`, `std::string`).
* **Follow the Rule of Zero:** Design classes so they do not need custom destructors, copy constructors, or move operations. If you must define or delete one of those five special member functions, define or delete all five (**Rule of Five**).

## Type Safety & Modern Constructs

* **Prefer compile-time checks over run-time checks:** Use `constexpr`, `constinit`, `static_assert`, and strong types (e.g., a dedicated `Seconds` or `Meters` type instead of a plain `double`) to catch bugs before the program runs.
* **Be `const`-correct:** Mark variables, pointers, references, and member functions `const` by default unless they explicitly need to mutate state.
* **Avoid C-style casts and macros:** Use `static_cast` or `std::bit_cast` instead of `(Type)x` so the compiler can verify the conversion. Replace preprocessor macros with `constexpr` constants, `inline` functions, or templates.
* **Use `std::span` and range-based `for` loops:** Pass array views with `std::span<T>` rather than raw `(T*, int)` pairs to prevent out-of-bounds errors.

## Classes, Functions & Scoping

* **Keep scopes tight:** Declare local variables right before first use and initialize them immediately. Never put `using namespace std;` in header files.
* **Mark single-argument constructors `explicit`:** This prevents accidental, silent type conversions by the compiler.
* **Return values instead of using output parameters:** Modern C++ compilers optimize return values (RVO/move semantics), making `Result compute()` cleaner and faster than `void compute(Result& out)`.
* **Keep headers self-contained:** Every `.h` file should compile on its own, use `#pragma once` or unique `#define` include guards, and include only what it directly uses.

## Embedded Exceptions (Firmware Code)

The rules above apply as written to the host tests (`tests/`) and host-only tools. Code that runs on the pedal (`bootloader/`, `framework/`, `effects/` and `core/`) has hard real-time and power-loss constraints, so it follows these JSF-style restrictions wherever they conflict with the rules above:

* **No exceptions, no RTTI:** Firmware code is built with `-fno-exceptions -fno-rtti`. circle-stdlib enables both by default, so the bootloader and app builds switch them off explicitly. `core/` is compiled the same way on the host, so code that throws fails there too. Report errors through return values (`std::expected`, `std::optional` or an error `enum class`), never `throw`, `dynamic_cast` or `typeid`. Use Glaze's non-throwing API, which returns error codes.
* **Heap allocation only outside real-time code:** Smart pointers and standard containers may allocate during startup, before the audio loop runs, and in non-real-time code on core 0 (USB link, storage, JSON). Real-time code (audio processing on core 1, interrupt handlers) must not allocate, free or block on a lock that non-real-time code holds. Use `std::array`, buffers reserved during startup and lock-free queues there. RAII and the Rule of Zero still apply.
* **Freestanding code for the bootloader:** The `core/` parts the bootloader uses (CRC32, boot-state codec) use only fixed-width integer types and freestanding headers, and never allocate.
* **No recursion in real-time code or the bootloader:** Their stack use must be bounded. Recursive parsing (Glaze) runs only on core 0 and only on input with a capped size.
* **Macros only where Circle or the compiler define them:** Configuration that Circle passes as macros (`KERNEL_MAX_SIZE`, `RASPPI`, `AARCH`) may be tested with `#ifdef` and checked against `constexpr` values with `static_assert`. Don't define new macros.

## Major Style Guides Comparison

Different organizations tailor these rules to their specific performance or safety constraints:

| Guideline | Primary Focus | Key Differences / Strictness |
| :--- | :--- | :--- |
| **C++ Core Guidelines** | General modern C++ (C++11–C++23+) | Relies on RAII, exceptions, and the Guidelines Support Library (GSL). |
| **Google C++ Style Guide** | Large-scale codebases & legacy compatibility | Forbids C++ exceptions and RTTI (`dynamic_cast`), restricts rvalue references, and enforces strict naming/formatting rules. |
| **JSF Air Vehicle C++ Standards** | Safety-critical & embedded systems | Bans dynamic memory allocation after initialization, exceptions, and recursion to guarantee deterministic execution. |

## Automated Enforcement

Guidelines only work if enforced automatically by tooling:

* **Compiler Warnings:** Compile with `-Wall -Wextra -Wpedantic -Werror` (GCC/Clang) or `/W4 /WX` (MSVC).
* **Static Analysis:** Run `clang-tidy` with the `cppcoreguidelines-*` and `modernize-*` checks enabled.
* **Formatting:** Use `.clang-format` to eliminate manual code-style debates.
* **Sanitizers:** Run tests with AddressSanitizer (`-fsanitize=address`) and UndefinedBehaviorSanitizer (`-fsanitize=undefined`).

In this repository:

| Rule | Enforced by |
|---|---|
| Warnings as errors | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` in [tests/CMakeLists.txt](../../tests/CMakeLists.txt) |
| Sanitizers | `make test` builds with ASan and UBSan |
| Formatting | [.clang-format](../../.clang-format); `make format` applies it, `make lint` checks it |
| Static analysis | [.clang-tidy](../../.clang-tidy) (`cppcoreguidelines-*`, `modernize-*`, warnings as errors); `make lint` |
| No exceptions or RTTI in `core/` | `-fno-exceptions -fno-rtti` on `core/` in the host build |
| Line coverage of `core/` ≥ 80 % | `make coverage` |

Run `make lint test` before every commit.
