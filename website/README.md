# The StarDraft 2 website

The website, https://stardraft.app, is made here: `build.py` makes the home page (`index.html`) and the privacy policy
(`privacy.html`); the help pages (https://stardraft.app/help/) are the HTML pages in `help/`, which
`tools/help_build.py` checks and makes into the web pages (with the list of pages and the search) and the program's
pages.

## Help pages (help/)

Each `help/<page>.html` is the body of a page: its title `<h1 id="...">` first, an id on each heading, links
`page.html#id`, and a "Sources and credits" section at the end (not on the index). Each .dat field has a heading with
its id on `<dat>-dat.html` (F1 opens it). `help/index.html` links to each page. Check with
`python -I tools/help_build.py --check`. Old Markdown pages (`docs/help/<page>.md`): make them HTML with
`python -I tools/help_build.py --convert docs/help/<page>.md`. The details: `docs/dev/DEVELOPING.md`, "Help pages".

- `build.py` makes `index.html`. The roadmap part comes from `docs/project/ROADMAP.md`; everything else (texts,
  Korean, screenshots, layout) is in `build.py`.
- `build.py` also makes `privacy.html`, the privacy policy (`PRIVACY` in `build.py`, English only). Its facts come from
  the program: what feedback, crash reports, the update check and the euddraft download send. When the program changes
  that, change the page and `PRIVACY_DATE`.
- `assets/shots/` are screenshots of the program; `build.py` says how they are made. `assets/icons/` are copies of the
  program's UI icons. `assets/social.jpg` is the link preview (Discord and other sites).
- The output is not committed: `index.html` and `privacy.html` are made in the build.

## Build it

    python -I website/build.py --out <dir>                  the site in <dir>: index.html, privacy.html, assets/
    python -I website/build.py --out <dir> --roadmap <file>  ... with another ROADMAP.md
    python -I tools/help_build.py --site <dir>/help          the help pages in <dir>/help (stops on a broken link)

`build.py` copies each folder in `website/` (`assets/` and any other, not `help/`) to `<dir>`. It needs no network.

## How the site gets published

The Website workflow (`.github/workflows/website.yml`) runs after a push to master that changes `website/`,
`docs/help/`, `docs/project/ROADMAP.md`, `tools/help_build.py`, `src/data/dat_schema.inc` or the workflow, and by hand
(`gh workflow run Website`). It builds the site into `_site/` and the help into `_site/help/`, adds `CNAME`
(stardraft.app) and `.nojekyll`, and publishes it on this repository's GitHub Pages (Source: "GitHub Actions").

## How the roadmap gets to the page

ROADMAP.md is the source. The page shows its `## Now`, `## Next` and `## Later` sections (those it has): for each item
(`- [ ] **R<n> Title.** *Tag:* area.`), the title, the tag and the first indented paragraph. The rest of an item is
only in ROADMAP.md. Done items (`- [x]`) are not shown. The text above the first item of a section is that section's
intro on the page.

## Changing the page

- **A roadmap item (add, change, move, finish):** change ROADMAP.md. Its push rebuilds the page.
- **Korean:** each roadmap item needs a Korean title and paragraph in `KO_ROADMAP` in `build.py` (by its id, `R<n>`).
  Without one, the item shows in English in Korean, and the build names it ("No Korean text for R52"). Section intros
  are in `KO_INTROS`, tags in `KO_TAGS`. Add them in the same commit as the roadmap change.
- **Any other text** (hero, personas, buttons, footer): `EN` and `KO` in `build.py`, both languages together.
- **Layout and style:** `TEMPLATE` in `build.py`.

## Rules

- Do not write `index.html` or `privacy.html` by hand: change `build.py`.
- Every text is in English and Korean: change both together.
- Commit messages say what changed on the page, in plain words.
- This repository is public: no local paths, machine names or secrets in files or commit messages.
- Links to other sites open in a new tab (`new_tab` in `build.py` adds it); the download button does not. The download
  button gets the newest release's `win64.zip` from GitHub's API in the browser, and the release page without it.
