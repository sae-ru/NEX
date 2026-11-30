"""One set of public and held-out traces compiled into checks in each language."""

# Every row check is (card index, lane, edition, pending).
# Only lane is observed at the public regression, just as in the original board.
VISIBLE = [[
    ("move", "cut"), ("move", "cut"),
    ("reply", "cut", "Queue", 2), ("reply", "cut", "Doing", 1),
    ("lane", 0, "Queue"),
]]
HIDDEN = [
    [
        ("move", "cut"), ("move", "pack"), ("move", "cut"),
        ("reply", "cut", "Doing", 1), ("card", 0, "Queue", 2, True), ("card", 1, "Doing", 1, True),
        ("reply", "unlisted", "Doing", 2), ("card", 0, "Queue", 2, True), ("card", 1, "Doing", 1, True),
        ("reply", "cut", "Doing", 3), ("card", 0, "Queue", 2, True),
        ("reply", "pack", "Queue", 1), ("card", 1, "Queue", 1, False), ("card", 0, "Queue", 2, True),
        ("reply", "cut", "Doing", 2), ("card", 0, "Doing", 2, False), ("card", 1, "Queue", 1, False),
        ("reply", "cut", "Queue", 2), ("card", 0, "Doing", 2, False),
        ("reply", "cut", "Queue", 1), ("card", 0, "Doing", 2, False),
    ],
    [("reply", "cut", "Doing", 0), ("card", 0, "Queue", 0, False), ("card", 1, "Queue", 0, False)],
    [
        ("move", "pack"), ("move", "pack"), ("move", "pack"), ("move", "cut"),
        ("reply", "pack", "Queue", 2), ("reply", "cut", "Doing", 1),
        ("card", 1, "Doing", 3, True), ("card", 0, "Doing", 1, False),
        ("reply", "pack", "Queue", 3), ("reply", "pack", "Doing", 1), ("card", 1, "Queue", 3, False),
    ],
]

def statements(language, traces):
    cpp = language == "cpp"
    nex = language == "nex"
    def key(name):
        return "Key::" + name if cpp else '"' + name + '"'
    def lane(name):
        return "Lane::" + name if cpp else '"' + name + '"'
    lines = []
    for number, trace in enumerate(traces):
        lines.append({"cpp":"{ auto rows = start();", "nex":f"test fn trace_{number}() -> unit {{\n  var rows: list<cards::Card> = cards::start();",
                      "python":"rows = start()"}[language])
        for op, *args in trace:
            if op == "move":
                expr = f'rows = move(rows, {key(args[0])})'
                if nex: expr = expr.replace("move(", "board::move(")
            elif op == "reply":
                k,l,n = args
                reply = f"Reply({key(k)}, {lane(l)}, {n})"
                if nex: reply = "cards::" + reply
                if cpp: reply = reply.replace("(", "{").replace(")", "}")
                expr = ("rows = board::apply" if nex else "rows = apply") + f"(rows, {reply})"
            else:
                idx,l,*rest = args
                row = f"rows.rows[{idx}]" if cpp else f"rows[{idx}]"
                if op == "lane":
                    check = f"{row}.lane == {lane(l)}"
                else:
                    n,pending=rest
                    state = str(pending) if language == "python" else str(pending).lower()
                    ctor = f'Card({key(("cut","pack")[idx])}, {lane(l)}, {n}, {state})'
                    if nex: ctor="cards::"+ctor
                    if cpp: ctor=ctor.replace("(", "{").replace(")", "}")
                    check = f"{row} == {ctor}"
                expr = "assert " + check if language == "python" else (
                    "if (!(" + check + ")) return 1" if cpp else "assert(" + check + ")")
            lines.append("  " + expr + (";" if language != "python" else ""))
        if language != "python": lines.append("}")
    return lines

def source(language, traces):
    body=statements(language,traces)
    if language=="cpp":
        return '\n'.join(['#include "board.hpp"', 'using namespace shift;', 'int main() {', *body, 'return 0;','}', ''])
    if language=="python":
        return '\n'.join(['from board import apply, move', 'from cards import Card, Reply, start', '',
                          *(s.lstrip() for s in body), ''])
    return '\n'.join(['module shift::verification;', 'import "./board.nex" as board;',
                      'import "./cards.nex" as cards;', *body, ''])
