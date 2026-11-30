#pragma once
#include "cards.hpp"

namespace shift {
inline Card settle(Card card, Reply reply) {
    if (card.key != reply.key || reply.edition > card.edition) {
        return card;
    }
    if (!card.pending && reply.edition == card.edition) return card;
    return {card.key, reply.lane, card.edition, false};
}
}
