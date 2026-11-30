import json
from dataclasses import asdict
import board
from cards import Reply, start

rows = start()

def move_card(key):
    global rows
    rows = board.move(rows, key)

def receive(key, lane, edition):
    global rows
    rows = board.apply(rows, Reply(key, lane, int(edition)))

def snapshot():
    return json.dumps([dict(asdict(card), edition=str(card.edition)) for card in rows])
