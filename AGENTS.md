# Notes for coding agents

Read [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/dev/DEVELOPING.md](docs/dev/DEVELOPING.md) first.

## Help pages

- The help pages are HTML in `website/help/<page>.html` (not Markdown). A page is the body only: it starts with its
  title `<h1 id="...">`, each `<h1>`/`<h2>`/`<h3>` has an id (the heading's text in lower case, "-" between the
  words), links between pages are `page.html#id`, and each page other than the index ends with a "Sources and
  credits" section. Each .dat field has a heading with its id on `<dat>-dat.html` (F1 opens it).
- Check: `python -I tools/help_build.py --check`. Preview: `python -I tools/help_build.py --site <new temp folder>`.
- Old Markdown pages (`docs/help/<page>.md`, from before the move): make each one HTML with
  `python -I tools/help_build.py --convert docs/help/<page>.md` (it writes `website/help/<page>.html` and removes the
  `.md`). After a pull that removed `docs/help/*.md`, do this for each `.md` page that you changed, then
  `git add website/help` and `git rm` the `.md`. DEVELOPING.md, "Help pages", has the details.
- `website/` is the site that https://stardraft.app serves (`website/README.md`); the help is at /help/.
