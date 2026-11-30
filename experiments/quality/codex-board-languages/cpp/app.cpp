#include "board.hpp"

static shift::Board board;
extern "C" {
void initial() { board = shift::start(); }
void move_card(int key) { board = shift::move(board, static_cast<shift::Key>(key)); }
void receive(int key, int lane, long long edition) {
    board = shift::apply(board, {static_cast<shift::Key>(key), static_cast<shift::Lane>(lane), edition});
}
int lane_at(int index) { return static_cast<int>(board.rows[index].lane); }
long long edition_at(int index) { return board.rows[index].edition; }
int pending_at(int index) { return board.rows[index].pending; }
}
