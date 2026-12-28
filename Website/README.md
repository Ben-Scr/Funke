# Funke website

The homepage, the guides, the C# reference, the examples and the manual, built into plain HTML files. The generator is Python without extra packages.

```powershell
scripts\dev\Build.ps1 ScriptCore          # once, and after changes to the C# API
python Website\build.py --serve           # build, then open http://localhost:8080
python Website\check.py                   # every type is described and every C# example compiles
```

The result is in `Website/dist`. All links are relative, so the folder works on any web host and in any subfolder. The build fails when a link, an anchor or a picture is missing, when a page's tags don't match up, or when a type has no category.

## Publish

`.github/workflows/website.yml` builds, checks and publishes the site on GitHub Pages after every push to `master`. If a check fails, the site stays as it was. Turn it on once under **Settings > Pages > Source: GitHub Actions**. The address is then `https://ben-scr.github.io/Funke/`. A manual run on another branch builds and checks without publishing.

The workflow only sees committed files. A manual page listed in `lib/guides.py` that isn't committed yet stops it.

## Where things are

| Path | Content |
|---|---|
| `content/home.html` | the homepage. `<code-block lang="csharp" title="…">` is highlighted and compiled |
| `content/learn/*.md` | the guides under Learn |
| `content/examples/*.md` | the short scripts under Examples |
| `content/api/*.md` | explanations and examples for the C# reference |
| `content/pages`, `packages`, `news`, `community` | the remaining pages |
| `static/` | style, scripts, font, pictures and videos |
| `lib/categories.py` | which types belong together in the reference |
| `lib/guides.py` | `MANUAL`: which files of `Github-Docs/Documentation` appear in the manual |

The manual is read from `Github-Docs/Documentation`. Change it there.

## Describe a type

Signatures and comments come from `Funke-ScriptCore.api.json`, which the ScriptCore build writes. A new type needs a line in `lib/categories.py`, or the build stops. Add an explanation in the fitting file under `content/api`:

    # Funke.Rigidbody2D
    > One sentence that says what it is for.

    A paragraph with what you need to know before using it. [[Collider2D]] links to a type or a member.

    ```csharp Push a crate
    using Funke;
    ...
    ```

    ## Members
    - `Mass`: Replaces the comment from the source.

`>+` instead of `>` keeps the comment from the source on the page as a note.

## Write a guide

A guide starts with `title`, `group`, `order` and `summary` between two `---` lines. A code block's language can be followed by a title: ` ```csharp Door.cs `. C# examples have to be complete files, because `check.py` compiles them. Start the title with `fragment` for one that isn't. Links to other `.md` files work as they do on GitHub, and `repo:Examples` links to a path in the repository.

## Look

Colours are the Dark and Light themes of the editor (`packages/Funke.UI/src/KitCore.cpp`). The font is the editor's IBM Plex Sans Condensed, in its Regular weight. Its licence is in `static/fonts`.
