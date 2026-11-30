#pragma once

namespace shift {
enum class Key { cut, pack, unlisted };
enum class Lane { Queue, Doing };
struct Card {
    Key key;
    Lane lane;
    long long edition;
    bool pending;
    bool operator==(const Card&) const = default;
};
struct Reply { Key key; Lane lane; long long edition; };
struct Board { Card rows[2]; };

inline Board start() {
    return {{{Key::cut, Lane::Queue, 0, false}, {Key::pack, Lane::Queue, 0, false}}};
}

inline Card edited(Card card) {
    card.lane = card.lane == Lane::Queue ? Lane::Doing : Lane::Queue;
    ++card.edition;
    card.pending = true;
    return card;
}
}
