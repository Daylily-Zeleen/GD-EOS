本文件是 GD-EOS 项目规范的总入口，说明本项目由哪几层组成、每层规范文档在哪里，供 AI 助手与新成员按图索骥。

# GD-EOS Development Guidelines

> Project-wide spec index. Read the layer that matches the code you are about to touch.

---

## What This Project Is

GD-EOS is a **Godot 4 GDExtension** that exposes the **Epic Online Services (EOS) C SDK** to GDScript.

It is *not* a web application. There is no HTTP layer, no ORM, no database, no
frontend framework. The architecture is:

```
EOS C SDK headers (thirdparty/eos-sdk)
        │
        ▼
Python binding generator (tools/binding_generator)
        │  emits ~25k lines of C++
        ▼
Generated C++ (gd_eos/gen, gd_eos_editor/gen)   ← never edited by hand
        │
        ▼
Hand-written C++ glue (gd_eos/src, gd_eos_editor/src)
        │  compiled into two shared libraries
        ▼
GDExtension libraries → loaded by the Godot editor / an exported game
        │
        ▼
GDScript API surface (demo/ is the reference consumer)
```

Two separate GDExtensions are produced from this one repository:

| GDExtension | Entry symbol | Source | Loaded by |
|---|---|---|---|
| Runtime | `gdeos_library_init` | `gd_eos/` | Exported games |
| Editor | `gdeos_editor_library_init` | `gd_eos_editor/` | Godot editor only |

Keeping them separate matters: editor-only code (export plugins, editor UI)
must never leak into the runtime library that ships to players.

---

## Layers

| Layer | Directory | Use it when you are |
|---|---|---|
| [C++ runtime](./cpp/index.md) | `gd_eos/`, `gd_eos_editor/` | Writing or changing hand-written C++ |
| [Binding generator](./generator/index.md) | `tools/binding_generator/` | Changing how bindings are generated |
| [Editor extension](./editor/index.md) | `gd_eos_editor/` | Working on editor plugins / Android export automation |
| [Build & tooling](./build/index.md) | `SConstruct`, `tools/gd_eos.py`, CI | Changing the build, packaging, or SDK wiring |

Cross-cutting thinking guides live in [`./guides/index.md`](./guides/index.md).

---

## The One Rule That Overrides Everything

**`gd_eos/gen/` and `gd_eos_editor/gen/` are generated output.**

Never edit them by hand. They are listed in `.gitignore` and are wiped and
regenerated on every build. Any change made there is lost on the next
`rm -rf gd_eos/gen && scons ...`.

If generated code is wrong, the bug is in `tools/binding_generator/`. Fix the
generator, then rebuild. See [Binding generator](./generator/index.md).

---

## Non-Negotiable Project Invariants

These hold across every layer. Violating them is a bug even if the code compiles.

1. **No hand edits in `gen/`.** Fix the generator.
2. **Editor code never enters the runtime library.** `gd_eos_editor/` links into
   `libgdeos_editor.*`; the runtime library must not depend on editor symbols.
3. **EOS SDK version differences are handled with availability macros, not
   `#if EOS_VERSION == ...`.** See [Build & tooling](./build/index.md).
4. **Every optional EOS module compiles out cleanly.** Generated files are
   wrapped in `#ifndef EOS_<MODULE>_DISABLED`. Hand-written code that touches a
   module must use the same guard.
5. **EOS handles are not exposed to GDScript as raw pointers.** Normally they are
   wrapped in `Ref<>`-managed classes deriving from `EOSHandle`. The single
   exception is `EOS_AntiCheatCommon_ClientHandle`, a "pure handle" exposed as a
   plain integer. See [C++ runtime](./cpp/index.md).

---

## Quality Bar

The project has **no automated test suite**. Correctness is established by:

- building successfully for the target platform, and
- exercising the feature from the `demo/` project in a real Godot editor.

`pre-commit` runs `clang-format` only. There is no linter, no type checker for
GDScript, and no CI job that runs tests.

Practical consequence: **a change is not verified until it compiles.** A green
build on one platform does not prove portability — the generator has produced
platform-dependent output before. See
[C++ runtime § Portability](./cpp/index.md).

---

## How To Use This Spec

1. Read the layer index for the area you will touch.
2. Follow the links to the specific guideline file.
3. Every guideline cites **real file paths** from this repository. Open them
   before writing code — the spec describes what the code *does*, including its
   rough edges, not an idealized version.
