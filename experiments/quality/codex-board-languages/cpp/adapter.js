export async function openBoard() {
  const binary = await (await fetch('/board.wasm')).arrayBuffer();
  const {instance} = await WebAssembly.instantiate(binary);
  const api = instance.exports;
  const keys = ['cut', 'pack'];
  const lanes = ['Queue', 'Doing'];
  api.initial();
  return {
    move(key) { api.move_card(keys.indexOf(key)); },
    receive(reply) { api.receive(keys.indexOf(reply.key), lanes.indexOf(reply.lane), BigInt(reply.edition)); },
    rows() {
      return keys.map((key, i) => ({key, lane: lanes[api.lane_at(i)], edition: String(api.edition_at(i)), pending: !!api.pending_at(i)}));
    }
  };
}
