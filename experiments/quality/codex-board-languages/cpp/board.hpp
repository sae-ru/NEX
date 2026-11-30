#pragma once
#include "receipts.hpp"

namespace shift {
inline Board apply(Board board, Reply reply) {
    for (auto& card : board.rows) card = settle(card, reply);
    return board;
}
inline Board move(Board board, Key key) {
    for (auto& card : board.rows) {
        if (card.key == key) card = edited(card);
    }
    return board;
}
}
