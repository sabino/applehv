# Build the engineering book

The Markdown files are the editable source of the engineering book. A separate optional renderer produces a linked HTML edition and paginated PDF with bookmarks and a contents page:

```sh
# Optional dependency installation; may require network access.
python3 -m pip install -r requirements-docs.txt
python3 scripts/build_docs.py --out-dir dist
```

These rendering packages are not required by `make test` or the runtime tooling. The release PDF was rendered and checked separately from hardware and guest validation.

The cover and footer now use the maintained physical checkpoint and update
date in `specs/host/pinephone-a64.json`; numbered chapters are discovered
automatically, including the latest touch, battery, Photos, brightness,
screenshot and spinlock records. The 30 September documentation review
checked source text, links and cover classification. It did not regenerate
or visually inspect a PDF: the optional renderer packages were unavailable
in that environment. An earlier exported edition does not reflect these
source updates until rebuilt and visually checked.
