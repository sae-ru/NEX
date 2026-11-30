from dataclasses import dataclass, replace

@dataclass(frozen=True)
class Card:
    key: str
    lane: str
    edition: int
    pending: bool

@dataclass(frozen=True)
class Reply:
    key: str
    lane: str
    edition: int

def start():
    return [Card(key, "Queue", 0, False) for key in ("cut", "pack")]

def edited(card):
    lane = "Doing" if card.lane == "Queue" else "Queue"
    return replace(card, lane=lane, edition=card.edition + 1, pending=True)
