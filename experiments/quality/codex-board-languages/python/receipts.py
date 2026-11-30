from cards import Card, Reply

def settle(card: Card, reply: Reply) -> Card:
    if card.key != reply.key or reply.edition > card.edition:
        return card
    if not card.pending and reply.edition == card.edition:
        return card
    return Card(card.key, reply.lane, card.edition, False)
