---
paths:
  - "{include,src,tests}/**/*.{h,cpp}"
---

# C++ rules

> This file extends [coding-style.md](coding-style.md) with C++ specific content.  
For all C++ in this repository. `AGENTS.md` has the rules for the project, for agents and for API design.

## Names

* Enum types start with `E`: `EMessage`, not `Message`.
* Functions that answer yes or no start with `is_`, `has_` or a similar verb: `is_empty()`, not `empty()`. STL names stay only on STL types.
* Spell names out instead of using abbreviations or jargon: `message`, not `msg`. When a domain term is unavoidable, say what it means in a comment.
* A few abbreviations are allowed. Each is then the only form of its word in a name: never the long word next to it. Any other abbreviation is added to this list first.

  | Short | For | Example |
  |---|---|---|
  | `fs` | the namespace `std::filesystem` | `fs::path` |
  | `id` | identifier | `request_id` |

  A file that uses `fs::` declares the alias itself: a header inside its own namespace, a `.cpp` after its includes.

  ```cpp
  // copies.h
  namespace arcstone::mcp::proxy {

  namespace fs = std::filesystem;

  // copies.cpp
  #include <vector>

  namespace fs = std::filesystem;
  ```
* Names that hold an ID end in `_id` (`_ids` for a list) and say what the ID is of: `request_id`, `pending_request_ids`, not `request` or `id`. The only plain `id` is an object's own, inside its type: `Message::id`.

## Modern C++ (C++20)

- Prefer **modern C++ features** over C-style constructs
- Use `auto` when the type is obvious from context
- Use `constexpr` for compile-time constants
- Use structured bindings: `auto [key, value] = map_entry;`

## Immutability / const-correctness

- Always use `const` for variables that should not be modified after initialization
- Use `const` member functions for methods that do not modify the object
- Pass by `const&` for large objects to avoid unnecessary copying

## No default capture for lambdas

No bare [&] or [=] - explicit ref captures are fine, this capture as well  
Example:
```cpp
// Don't
auto lambda = [&](A* a){};
auto lambda = [=](A* a){};

// Do
auto lambda = [&local, captured](A* a){};
```

## Types

* Durations use `std::chrono` types (for example `std::chrono::microseconds`), never raw integers. Convert to a number only where a C API or a sample count needs one.
* Every field of a struct has a default member initializer, `{}` when nothing else fits: `std::string name{};`. Then any struct can be built with designated initializers that leave fields out, such as `{.folder = folder}`, on both compilers. MSVC accepts leaving out a field that has none, but Clang reports it ([`-Wmissing-designated-field-initializers`](https://clang.llvm.org/docs/DiagnosticsReference.html#wmissing-designated-field-initializers), part of `-Wmissing-field-initializers`), and our warnings make that an error. Existing structs get them when they are next changed.
* Use strong types for core types to pass around: 
  * enforce intent first: a `RequestId` instead of a plain `std::string`
  * provide a check layer: a `Text` type cannot directly convert from and to `std::string` (`static_assert(!std::convertible_to<std::string, Text> && !std::convertible_to<Text, std::string>);`)
  * implement custom rules: a `BasicId` is a `std::string` with a maximum length

## Compile time

* Make everything `constexpr` that can be: functions, constructors, variables. Test it at compile time with `static_assert` when the inputs are known at compile time; keep Catch2 tests for what only runs at run time.
* A type that must not mix with another says so in its own header, with `static_assert`: what it is not made from, and what it does not convert to. The finer cases go in the tests.

  ```cpp
  static_assert(!std::constructible_from<Text, Note> && !std::constructible_from<Note, Text>);
  ```

## Layout

* The layout comes from [`.clang-format`](../../.clang-format), at the root: the indentation, the width of a line, where a line wraps, and every `case` on its own line, with each of its statements on a line too. Never lay code out by hand in another way.

  ```cpp
  case EType::String:
      return "string";
  // not: case EType::String: return "string";
  ```

* Every C++ file you write or change is formatted with clang-format. In Claude Code a hook does it after each edit: [`settings.json`](../settings.json) runs [`format_cpp.ps1`](../hooks/format_cpp.ps1). The hook does not see a file that a script or a command changed, and other tools have no hook: there, run `clang-format -i <files>` yourself. In every case `clang-format --dry-run --Werror <files>` must print nothing. Use the clang-format that Visual Studio 2026 installs (in its `VC/Tools/Llvm/x64/bin` folder; 22.1.3 in December 2026), since another version may wrap a few lines in another way.

* No 1-liners for if/for blocks. clang-format breaks the line but does not add the braces: write them.

  ```cpp
  // Don't
  if (!ptr) return;
  if (!ptr) { return; }
  for (const auto& element : elements) { /* ... */ }
  
  // DO
  if (!my_pointer) {
      return;
  }
  for (const auto& element : elements) {
      /* ... */
  }
  ```
