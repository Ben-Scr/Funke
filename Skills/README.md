# Skills

Agent skills for this repository. This folder is the source of truth.

| Folder | Content |
|---|---|
| `funke/` | everything about the Funke engine: scripting, native code, shaders, CLI, packages, Bolt, game making, project files, engine development |
| `game-development/` | engine-neutral game craft: design, art, animation, UI, audio, architecture, testing, shipping |

Each skill is a folder containing a `SKILL.md` (frontmatter `name` and `description`, then the instructions), optionally with `references/` and `scripts/`. Skill names are unique across the whole tree.

Install after every change:

```powershell
scripts\dev\SyncSkills.ps1
```

It copies every skill flat into `.claude/skills/` and `.agents/skills/` and removes installed skills that are no longer here. `-Check` only reports differences.
