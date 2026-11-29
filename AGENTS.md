<!-- TRELLIS:START -->
# Trellis Instructions

These instructions are for AI assistants working in this project.

This project is managed by Trellis. The working knowledge you need lives under `.trellis/`:

- `.trellis/workflow.md` — development phases, when to create tasks, skill routing
- `.trellis/spec/` — package- and layer-scoped coding guidelines (read before writing code in a given layer)
- `.trellis/workspace/` — per-developer journals and session traces
- `.trellis/tasks/` — active and archived tasks (PRDs, research, jsonl context)

If a Trellis command is available on your platform (e.g. `/trellis:finish-work`, `/trellis:continue`), prefer it over manual steps. Not every platform exposes every command.

If you're using Codex or another agent-capable tool, additional project-scoped helpers may live in:
- `.agents/skills/` — reusable Trellis skills
- `.codex/agents/` — optional custom subagents

Managed by Trellis. Edits outside this block are preserved; edits inside may be overwritten by a future `trellis update`.

<!-- TRELLIS:END -->

## Project Rules

### 1. Communication language

Always communicate with the user in **Chinese**, regardless of the language used in code, comments, documentation, commit messages, or filenames. This applies to every message: progress updates, questions, explanations, and summaries.

### 2. Temporary files

Keep all intermediate process files inside `./.agent_tmp/` at the repository root. This includes, but is not limited to:

- throwaway test scripts
- scratch or debug programs
- log captures
- generated inspection dumps
- any other artifact that is not part of the delivered change

Create the directory when it does not exist. Never scatter temporary files across the repository, the workspace root, or a system temp directory. Clean up `./.agent_tmp/` when the task is done.

`.agent_tmp/` must stay untracked; ensure it is covered by `.gitignore` before writing files into it.

### 3. Changes stay inside the workspace

All file changes must happen inside the project workspace. Do not modify anything outside it — system configuration, global tool state, environment variables, shell profiles, package manager caches, other repositories, or installed dependencies.

If work genuinely cannot proceed without an external change — a missing environment dependency, a missing environment variable, an unavailable tool, and similar blockers — **stop and ask the user for confirmation first**. The request must state:

- **what** would be changed (the exact file, variable, package, or setting)
- **why** it is required (the blocker it unblocks)
- **the scope** of the change (which paths or systems are affected, and how to revert it)

Do not perform the external change until the user explicitly approves it.
