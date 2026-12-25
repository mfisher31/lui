# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# Sphinx configuration for the Lui documentation.
# Build: pip install -r docs/requirements.txt && sphinx-build -b html docs docs/_build/html

from pygments import token
from pygments.lexer import RegexLexer

project = "Lui"
author = "Michael Fisher"
copyright = "2026, Michael Fisher"

extensions = ["myst_parser", "sphinxcontrib.mermaid"]
source_suffix = {".md": "markdown"}
exclude_patterns = ["_build", ".venv"]

# Pages are Markdown. Headings down to ### get anchors, so pages can link to
# each other's sections: [equality](types.md#equality)
myst_heading_anchors = 3
myst_enable_extensions = ["colon_fence"]

# Fenced ```mermaid blocks are drawn as diagrams.
myst_fence_as_directive = ["mermaid"]
mermaid_version = "12.4.1"

# Highlights unlabeled code blocks, which are Lui code. Unknown characters in
# the illustrative snippets come out as plain text.
class LuiLexer(RegexLexer):
    name = "lui"
    aliases = ["lui"]
    tokens = {
        "root": [
            (r"\s+", token.Whitespace),
            (r"#.*", token.Comment.Single),
            (r'"(\\.|[^"\\\n])*"', token.String.Double),
            (r"0[xX][0-9a-fA-F]+", token.Number.Hex),
            (r"\d+\.(?!\.)\d*|\.\d+", token.Number.Float),
            (r"\d+", token.Number.Integer),
            (r"(var|function|type|export|extern|struct|class|override|interface)\b", token.Keyword.Declaration),
            (r"(self|super)\b", token.Name.Builtin.Pseudo),
            (r"(import|from|as)\b", token.Keyword.Namespace),
            (r"(if|then|elseif|else|end|while|do|for|break|continue|return)\b", token.Keyword),
            (r"(and|or|not)\b", token.Operator.Word),
            (r"(true|false|nil)\b", token.Keyword.Constant),
            (r"(int8|uint8|int16|uint16|int32|uint32|int|double|bool|string|float|pointer)\b", token.Keyword.Type),
            (r"(print|len|substr|find|byte|char|next_char|prev_char|gc)\b", token.Name.Builtin),
            (r"[A-Za-z_]\w*", token.Name),
            (r"->|\.\.=?|\+\+|--|<<=?|>>=?|[-+*/%=!<>&|^]=?|~|\?", token.Operator),
            (r"[()\[\]{},;.:]", token.Punctuation),
            (r".", token.Text),
        ]
    }


def setup(app):
    app.add_lexer("lui", LuiLexer)


highlight_language = "lui"

html_theme = "furo"
html_title = "Lui"
