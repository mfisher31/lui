# Sphinx configuration for the lui documentation.
# Build: pip install -r docs/requirements.txt && sphinx-build -b html docs docs/_build/html

project = "lui"
author = "Michael Fisher"
copyright = "2026, Michael Fisher"

extensions = ["myst_parser"]
source_suffix = {".md": "markdown"}
exclude_patterns = ["_build", ".venv"]

# Pages are Markdown. Headings down to ### get anchors, so pages can link to
# each other's sections: [truthiness](types.md#truthiness)
myst_heading_anchors = 3
myst_enable_extensions = ["colon_fence"]

# lui's syntax is close to Lua's: highlight unlabeled code blocks as Lua until
# lui has its own Pygments lexer
highlight_language = "lua"

html_theme = "furo"
html_title = "lui"

# The Lua lexer doesn't know lui-only syntax, such as conditional expressions
# (`if c then a else b`). Sphinx still highlights those blocks; don't warn.
suppress_warnings = ["misc.highlighting_failure"]
