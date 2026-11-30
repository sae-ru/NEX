from cards import edited
from receipts import settle

def apply(rows, reply):
    return [settle(card, reply) for card in rows]

def move(rows, key):
    return [edited(card) if card.key == key else card for card in rows]
