"""A dedicated, single-operation CLI for Python-Markdown. Trust input HTML separately."""
import json
import sys
import markdown

if markdown.__version__ != "3.10.2":
    raise RuntimeError("expected Markdown 3.10.2")
text = json.loads(sys.argv[1])
if not isinstance(text, str):
    raise TypeError("expected Markdown text")
print(json.dumps(markdown.markdown(text)))
