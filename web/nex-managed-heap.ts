// Managed-reference foundation for matching checked source lowering.
// Lowering must register every live binding/operand/packet;
// JavaScript reachability and nondeterministic host GC are not language roots.
import {NexError} from './nex-runtime.ts';

export type NodeKind = 'string' | 'bytes' | 'list' | 'record' | 'success' | 'failure' | 'enum' | 'closure' | 'task_scope' | 'task' | 'channel';
export type HeapValue = bigint | number | boolean | HeapNode | Cell;
export type HeapLimits = Readonly<{maximumCells: number; maximumNodes: number; maximumEdges: number}>;
export type HeapStats = Readonly<{cells: number; nodes: number; edges: number; collections: number}>;
export type Collection = Readonly<{beforeCells: number; afterCells: number; reclaimedCells: number; reclaimedNodes: number}>;
export const defaultLimits: HeapLimits = Object.freeze({maximumCells: 1048576, maximumNodes: 4194304, maximumEdges: 16777216});

function fail(code: string, message: string): never { throw new NexError(code, message); }
const kinds = new Set<NodeKind>(['string', 'bytes', 'list', 'record', 'success', 'failure', 'enum', 'closure', 'task_scope', 'task', 'channel']);
const ordinaryNodes = new WeakSet<HeapNode>();
const ownedVector: unique symbol = Symbol('NEX.private.owned-vector');
type Owner = {closed: boolean};
type CollectionState = {table: boolean; head: number; count: number; keys: bigint[]; index: Map<bigint, number>};
type CellState = {owner: Owner; identity: bigint; values: HeapValue[]; collection?: CollectionState};
const cells = new WeakMap<Cell, CellState>();
// Another heap's registry is an external owner, as in the C++ kernel. Ordinary
// immutable nodes can be shared; cells still belong to exactly one heap.
const registryOwners = new WeakMap<object, number>();
type Node = HeapNode | Cell;
function isNode(value: HeapValue): value is Node { return typeof value === 'object' && value !== null; }
function validValue(value: HeapValue): void {
  if (typeof value === 'boolean') return;
  if (typeof value === 'bigint' && value >= -9223372036854775808n && value <= 9223372036854775807n) return;
  if (typeof value === 'number' && Number.isFinite(value)) return;
  if (isNode(value) && (ordinaryNodes.has(value as HeapNode) || cells.has(value as Cell))) return;
  fail('E_CELL_VALUE', 'managed payload is not a supported value');
}
function children(value: Node): ReadonlyArray<HeapValue> {
  const cell = cells.get(value as Cell);
  return cell === undefined ? (value as HeapNode).values : cell.values;
}

// Explicit node identity is necessary even for strings: two equal JS primitive
// strings cannot tell a shared source allocation from two different allocations.
// Text/bytes/nominal/callable metadata belongs to the future checked facade;
// only actual Data::values slots enter this graph (including scalar slots).
export class HeapNode {
  readonly kind: NodeKind;
  readonly values: ReadonlyArray<HeapValue>;
  constructor(kind: NodeKind, values: ReadonlyArray<HeapValue> = [], ownership?: typeof ownedVector) {
    if (!kinds.has(kind)) fail('E_CELL_VALUE', 'unsupported managed payload node kind');
    for (const value of values) validValue(value);
    this.kind = kind; this.values = ownership === ownedVector ? Object.freeze(values) : Object.freeze([...values]);
    ordinaryNodes.add(this); Object.freeze(this);
  }
  // The compiler owns the unpublished builder vector and gives it up here.
  // Freeze that vector in place rather than copy the completed list.
  static publish(kind: NodeKind, values: HeapValue[]): HeapNode { return new HeapNode(kind, values, ownedVector); }
}
export class Cell {
  declare private readonly cellBrand: void;
  private constructor() { fail('E_CELL_TYPE', 'cells are created by their owning heap'); }
}
type FrameState = {active: boolean; roots: Array<() => HeapValue | undefined>; vectors: Array<() => ReadonlyArray<HeapValue>>; temporaries: HeapValue[]};
export interface RootFrame {
  track(read: () => HeapValue | undefined): void;
  trackValues(read: () => ReadonlyArray<HeapValue>): void;
  keep<T extends HeapValue>(value: T): T;
  clearTemporaries(): void;
  close(): void;
}

export class CellHeap {
  readonly #limits: HeapLimits;
  readonly #owner: Owner = {closed: false};
  readonly #nodes = new Set<Node>();
  readonly #frames = new Set<FrameState>();
  readonly #operands: ReadonlyArray<HeapValue>[] = [];
  readonly #buffers = new Map<Cell, Uint8Array>();
  #bufferBytes = 0;
  readonly #storage = new Map<Cell, {
    kind: number; width: number; size: number; capacity: number; head: number;
    bytes: Uint8Array; index?: Map<bigint,bigint>; epoch: bigint;
  }>();
  storageOperation(op: string, cell: Cell, args: (bigint|number)[]): boolean|bigint|number|Uint8Array {
    this.#available();
    this.#cell(cell);
    const [a,b]=args as bigint[];
    const limit=(): never=>fail('E_BUFFER_LIMIT','storage capacity exceeds owner budget');
    const type=(): never=>fail('E_STORAGE_TYPE','wrong storage kind');
    const charge=(delta: number)=>{
      if(this.#bufferBytes+delta>67108864)this.collect();
      if(this.#bufferBytes+delta>67108864)limit();
    };
    if(op==='open'){
      if(this.#storage.has(cell)||this.#buffers.has(cell)||a<0n||a>7n)type();
      const kind=Number(a), width=[4,4,1,1,16,1,64,8][kind];
      if(b<0n||b*BigInt(width)>16777216n)limit();
      const capacity=Number(b);
      charge(capacity*width);
      this.#storage.set(cell,{epoch:0n,kind,width,size:0,capacity,head:0,
        bytes:new Uint8Array(kind===6?0:capacity*width),index:kind===6?new Map():undefined});
      this.#bufferBytes+=capacity*width;
      return true;
    }
    const s=this.#storage.get(cell);
    if(!s)fail('E_BUFFER_CLOSED','storage is closed');
    const {kind,width}=s;
    const requireKind=(k: number)=>{if(kind!==k)type();};
    const reserve=(n: number, exact=false)=>{
      if(n<0||n>Math.floor(16777216/width))limit();
      if(n<=s.capacity)return;
      let target=exact?n:Math.max(n,Math.min(Math.floor(16777216/width),Math.max(8,s.capacity*2)));
      if(this.#bufferBytes+(target-s.capacity)*width>67108864)this.collect();
      if(this.#bufferBytes+(target-s.capacity)*width>67108864)target=n;
      charge((target-s.capacity)*width);
      if(kind!==6){
        const next=new Uint8Array(target*width);
        if(kind===7){
          for(let i=0;i<s.size;i++){
            const old=((s.head+i)%s.capacity)*8;
            next.set(s.bytes.subarray(old,old+8),i*8);
          }
          s.head=0;
        }else next.set(s.bytes.subarray(0,s.size*width));
        s.bytes=next;
      }
      this.#bufferBytes+=(target-s.capacity)*width;
      s.capacity=target;
    };
    const check=(i: bigint)=>{
      if(i<0n||i>=BigInt(s.size))fail('E_BOUNDS','invalid storage index');
      return Number(i);
    };
    const f32=(x: number|bigint)=>{
      const value=Math.fround(Number(x));
      if(!Number.isFinite(value))fail('E_FLOAT_RANGE','non-finite binary32');
      return value===0?0:value;
    };
    if(op==='length')return BigInt(s.size);
    if(op==='capacity')return BigInt(s.capacity);
    if(op==='reserve'){reserve(Number(a),true);return true;}
    if(op==='reset'){if(kind===5)s.epoch++;s.index?.clear();s.head=s.size=0;return true;}
    if(op==='close'){this.#retireBuffer(cell);return true;}
    if(op==='freeze'){
      if(a<0n||a>5n)type();
      requireKind(Number(a));
      this.#retireBuffer(cell);
      return s.bytes.subarray(0,s.size*width);
    }
    if(op==='push4'){
      requireKind(4);
      const row=args.map(f32);
      reserve(s.size+1);
      const out=new DataView(s.bytes.buffer);
      row.forEach((v,i)=>out.setFloat32(s.size*16+i*4,v,true));
      return BigInt(s.size++);
    }
    if(op==='get4'){
      requireKind(4);
      const i=check(a);
      if(b<0n||b>=4n)fail('E_BOUNDS','invalid row column');
      return new DataView(s.bytes.buffer).getFloat32(i*16+Number(b)*4,true);
    }
    if(op==='arena_epoch'){requireKind(5);return s.epoch;}
    if(['arena_i32','arena_f32','arena_fill_i32','arena_fill_f32','arena_sum_i32'].includes(op)){
      requireKind(5);
      if(a!==s.epoch)fail('E_STALE','arena view expired');
      const count=(op==='arena_i32'||op==='arena_f32')?1n:args[2] as bigint;
      if(b<0n||b%4n!==0n||count<0n||b+4n*count>BigInt(s.size))fail('E_BOUNDS','invalid arena view');
      const v=new DataView(s.bytes.buffer), pos=Number(b);
      if(op==='arena_i32')return BigInt(v.getInt32(pos,true));
      if(op==='arena_f32')return f32(v.getFloat32(pos,true));
      if(op==='arena_sum_i32'){
        let total=0n;
        for(let i=0;i<Number(count);++i)total+=BigInt(v.getInt32(pos+4*i,true));
        return total;
      }
      const val=args[3];
      if(op==='arena_fill_i32'&&(val< -2147483648n||val>2147483647n))fail('E_RANGE','integer outside element range');
      const n=op==='arena_fill_f32'?f32(val):Number(val);
      for(let i=0;i<Number(count);++i){
        if(op==='arena_fill_f32')v.setFloat32(pos+4*i,n,true);
        else v.setInt32(pos+4*i,n,true);
      }
      return true;
    }
    if(op==='arena_alloc'){
      requireKind(5);
      if(a<0n||b<1n||b>4096n||(b&(b-1n))!==0n)fail('E_RANGE','invalid arena size or alignment');
      const start=(BigInt(s.size)+b-1n)& -b;
      reserve(Number(start+a));
      s.bytes.fill(0,s.size,Number(start+a));
      s.size=Number(start+a);
      return start;
    }
    if(op.startsWith('map_')){
      requireKind(6);
      const map=s.index!;
      if(op==='map_has')return map.has(a);
      if(op==='map_erase'){const removed=map.delete(a);s.size=map.size;return removed;}
      if(op==='map_get'){
        if(!map.has(a))fail('E_NOT_FOUND','missing integer key');
        return map.get(a)!;
      }
      const insert=!map.has(a);
      if(insert)reserve(s.size+1);
      map.set(a,b);s.size=map.size;
      return insert;
    }
    if(op.endsWith('front')||op.endsWith('back')){
      requireKind(7);
      const front=op.endsWith('front');
      if(op.startsWith('push_')){
        reserve(s.size+1);
        if(front)s.head=(s.head+s.capacity-1)%s.capacity;
        const pos=front?s.head:(s.head+s.size)%s.capacity;
        new DataView(s.bytes.buffer).setBigInt64(8*pos,a,true);
        ++s.size;
        return true;
      }
      if(!s.size)fail('E_EMPTY','empty deque');
      const pos=front?s.head:(s.head+s.size-1)%s.capacity;
      const value=new DataView(s.bytes.buffer).getBigInt64(8*pos,true);
      if(op==='pop_front')s.head=(s.head+1)%s.capacity;
      if(op.startsWith('pop_'))--s.size;
      return value;
    }
    const arena=op.startsWith('arena_');
    requireKind(arena?5:['f32','i32','u8','i8'].indexOf(op.split('_')[1]));
    const append=op.startsWith('push_');
    const i=append?s.size:check(a);
    if(op.startsWith('get_')||op==='arena_get'){
      const view=new DataView(s.bytes.buffer);
      if(kind===0)return view.getFloat32(i*4,true);
      return BigInt(kind===1?view.getInt32(i*4,true):kind===3?view.getInt8(i):view.getUint8(i));
    }
    const value=append?a:b;
    if((kind===1&&(value< -2147483648n||value>2147483647n))||
       (kind===3&&(value< -128n||value>127n))||
       ((kind===2||kind===5)&&(value<0n||value>255n)))fail('E_RANGE','integer outside element range');
    const number=kind===0?f32(value):Number(value);
    if(append)reserve(s.size+1);
    const view=new DataView(s.bytes.buffer);
    if(kind===0)view.setFloat32(4*i,number,true);
    else if(kind===1)view.setInt32(4*i,number,true);
    else view.setUint8(i,number);
    return append?BigInt(s.size++):true;
  }

  #retireBuffer(cell: Cell): void {
    const store=this.#storage.get(cell);
    if(store){
      this.#bufferBytes-=store.capacity*store.width;
      this.#storage.delete(cell);
    }
    const data = this.#buffers.get(cell);
    if (data !== undefined) {
      this.#bufferBytes -= data.length;
      this.#buffers.delete(cell);
    }
  }
  byteStorage(operation: number, cell: Cell, argument: bigint, byte: bigint): boolean | bigint | Uint8Array {
    this.#available();
    this.#cell(cell);
    const data = this.#buffers.get(cell);
    if (operation === 0) {
      if (argument < 0n || argument > 16777216n) fail('E_BUFFER_LIMIT', 'buffer length exceeds 16 MiB');
      const length = Number(argument);
      if (this.#bufferBytes + length > 67108864) this.collect();
      if (this.#bufferBytes + length > 67108864) fail('E_BUFFER_LIMIT', 'execution context has 64 MiB of live mutable buffers');
      if (data !== undefined || this.#storage.has(cell)) fail('E_INTERNAL', 'buffer cell is already initialized');
      this.#buffers.set(cell, new Uint8Array(length));
      this.#bufferBytes += length;
      return true;
    }
    if (data === undefined) fail('E_BUFFER_CLOSED', 'mutable buffer is closed');
    if (operation === 3 || operation === 4) {
      this.#retireBuffer(cell);
      return operation === 3 ? data : true;
    }
    if (argument < 0n || argument >= BigInt(data.length)) fail('E_BOUNDS', 'buffer index is outside its bounds');
    const index = Number(argument);
    if (operation === 1) return BigInt(data[index]);
    if (byte < 0n || byte > 255n) fail('E_RANGE', 'byte value must be between 0 and 255');
    data[index] = Number(byte);
    return true;
  }
  #cells = 0; #edges = 0; #collections = 0; #nextIdentity = 1n;
  #nextCollection: number;
  #collecting = false;
  constructor(limits: HeapLimits = defaultLimits) {
    for (const value of [limits.maximumCells, limits.maximumNodes, limits.maximumEdges])
      if (!Number.isSafeInteger(value) || value <= 0) fail('E_CELL_LIMIT', 'managed heap limits must be positive safe integers');
    this.#limits = Object.freeze({...limits});
    this.#nextCollection = Math.min(256, limits.maximumNodes);
  }
  #available(): void {
    if (this.#owner.closed) fail('E_CELL_CLOSED', 'managed heap is closed');
    if (this.#collecting) fail('E_CELL_CONTEXT', 'managed root traversal cannot reenter its heap');
  }
  #cell(value: HeapValue): CellState {
    const state = isNode(value) ? cells.get(value as Cell) : undefined;
    if (state === undefined) fail('E_CELL_TYPE', 'expected a managed cell');
    if (state.owner !== this.#owner) fail('E_CELL_HEAP', 'cell belongs to another heap');
    if (!this.#nodes.has(value as Cell) || !state.values.length || (!state.collection && state.values.length !== 1)) fail('E_CELL_CLOSED', 'managed cell is no longer live');
    return state;
  }
  #payloadNode(value: Node, taskRoot = false): void {
    if (cells.has(value as Cell)) { this.#cell(value); return; }
    if (!ordinaryNodes.has(value as HeapNode)) fail('E_CELL_VALUE', 'unsupported managed payload node');
    if (!taskRoot && ['task_scope', 'task', 'channel'].includes((value as HeapNode).kind))
      fail('E_CELL_VALUE', 'task capabilities cannot enter a cell payload');
  }
  #operation<T>(operands: ReadonlyArray<HeapValue>, body: () => T): T {
    this.#available(); this.#operands.push(operands);
    try { return body(); } finally { this.#operands.pop(); }
  }
  frame(): RootFrame {
    this.#available();
    const state: FrameState = {active: true, roots: [], vectors: [], temporaries: []};
    this.#frames.add(state);
    const available = (): void => {
      this.#available();
      if (!state.active) fail('E_CELL_CLOSED', 'managed root frame is closed');
    };
    return Object.freeze({
      track: (read: () => HeapValue | undefined): void => { available(); state.roots.push(read); },
      trackValues: (read: () => ReadonlyArray<HeapValue>): void => { available(); state.vectors.push(read); },
      keep: <T extends HeapValue>(value: T): T => { available(); validValue(value); state.temporaries.push(value); return value; },
      clearTemporaries: (): void => { available(); state.temporaries.length = 0; },
      close: (): void => {
        if (!state.active) return;
        this.#available(); state.active = false; state.roots.length = 0; state.vectors.length = 0; state.temporaries.length = 0;
        this.#frames.delete(state);
      }
    });
  }
  #pending(root: HeapValue): Node[] {
    validValue(root);
    if (!isNode(root)) return [];
    const result: Node[] = [], visited = new Map<Node, boolean>();
    const stack: Array<{value: Node; next: number}> = [];
    let edges = 0;
    const enter = (value: Node): void => {
      this.#payloadNode(value);
      if (this.#nodes.has(value)) return;
      const seen = visited.get(value);
      if (seen !== undefined) {
        if (!seen) fail('E_CELL_GRAPH', 'immutable payload has a cycle outside managed cells');
        return;
      }
      visited.set(value, false);
      if (visited.size > this.#limits.maximumNodes) fail('E_CELL_LIMIT', 'managed payload node limit exceeded');
      stack.push({value, next: 0});
    };
    enter(root);
    while (stack.length) {
      const frame = stack[stack.length - 1], values = children(frame.value);
      if (frame.next < values.length) {
        if (edges++ >= this.#limits.maximumEdges) fail('E_CELL_LIMIT', 'managed payload edge limit exceeded');
        const value = values[frame.next++]; if (isNode(value)) enter(value);
      } else {
        visited.set(frame.value, true); result.push(frame.value); stack.pop();
      }
    }
    return result;
  }
  #append(value: Node): void {
    if (this.#nodes.has(value)) fail('E_CELL_GRAPH', 'managed node registered twice');
    this.#nodes.add(value); registryOwners.set(value, (registryOwners.get(value) ?? 0) + 1);
    this.#edges += children(value).length;
  }
  #remove(value: Node): void {
    this.#edges -= children(value).length; this.#nodes.delete(value);
    const owners = registryOwners.get(value)!;
    if (owners === 1) registryOwners.delete(value); else registryOwners.set(value, owners - 1);
  }
  #prepare(value: HeapValue, extra: number, extraNodes = 0): Node[] {
    if (this.#nodes.size >= this.#nextCollection) this.collect();
    let additions = this.#pending(value);
    const fits = (): boolean => {
      if (extraNodes > this.#limits.maximumNodes || additions.length > this.#limits.maximumNodes - extraNodes ||
          this.#nodes.size > this.#limits.maximumNodes - extraNodes - additions.length) return false;
      if (extra > this.#limits.maximumEdges || this.#edges > this.#limits.maximumEdges - extra) return false;
      let remaining = this.#limits.maximumEdges - extra - this.#edges;
      for (const node of additions) {
        if (children(node).length > remaining) return false;
        remaining -= children(node).length;
      }
      return true;
    };
    if (!fits()) {
      this.collect(); additions = this.#pending(value);
      if (!fits()) fail('E_CELL_LIMIT', 'managed heap node or edge limit exceeded');
    }
    return additions;
  }
  create(initial: HeapValue): Cell {
    return this.#operation([initial], () => {
      if (this.#cells >= this.#limits.maximumCells) this.collect();
      if (this.#cells >= this.#limits.maximumCells) fail('E_CELL_LIMIT', 'managed cell limit exceeded');
      if (this.#nextIdentity > 9223372036854775807n) fail('E_CELL_LIMIT', 'managed cell identities exhausted');
      const additions = this.#prepare(initial, 1, 1);
      const created = Object.freeze(Object.create(Cell.prototype)) as Cell;
      cells.set(created, {owner: this.#owner, identity: this.#nextIdentity, values: [initial]});
      for (const node of additions) this.#append(node);
      this.#append(created); ++this.#cells; ++this.#nextIdentity; return created;
    });
  }
  collectionOperation(op: number, cell: Cell, key: bigint, input: HeapValue): HeapValue {
    return this.#operation([cell, input], () => {
      const target = this.#cell(cell), slots = target.values, table = op >= 9;
      const state: CollectionState = target.collection ??= {table, head: 0, count: 0, keys: [], index: new Map<bigint, number>()};
      if (state.table !== table) fail('E_STORAGE_TYPE', 'wrong collection kind');
      const slot = (i: number): number => 1 + (state.head + i) % (slots.length - 1);
      const n = state.count, found = state.index.get(key);
      const insert = op === 1 || op === 2 || (op === 10 && found === undefined);
      if (op === 0) return BigInt(n);
      if ((op === 5 || op === 6) && (key < 0n || key >= BigInt(n))) fail('E_BOUNDS', 'sequence index is outside its bounds');
      if (op === 5) return slots[slot(Number(key))];
      if (op === 3 || op === 4) {
        if (!n) fail('E_EMPTY', 'sequence is empty');
        const pos = slot(op === 3 ? 0 : n - 1), item = slots[pos];
        slots[pos] = 0n;
        if (op === 3) state.head = (state.head + 1) % (slots.length - 1);
        --state.count;
        return item;
      }
      if (op === 7 || op === 12) return HeapNode.publish('list', Array.from({length: n}, (_, i) => slots[slot(i)]));
      if (op === 8) {
        this.#edges -= slots.length - 1;
        slots.length = 1;
        state.head = state.count = 0;
        return true;
      }
      if (op === 9) {
        if (found === undefined) fail('E_NOT_FOUND', 'missing hash bucket');
        return slots[slot(found)];
      }
      if (op === 11) {
        if (found === undefined) return false;
        if (found !== n - 1) {
          slots[slot(found)] = slots[slot(n - 1)];
          state.keys[found] = state.keys[n - 1];
          state.index.set(state.keys[found], found);
        }
        slots[slot(n - 1)] = 0n;
        state.keys.pop();
        state.index.delete(key);
        --state.count;
        return true;
      }
      if (!insert && op !== 6 && op !== 10) fail('E_INTERNAL', 'unknown collection operation');
      const capacity = slots.length - 1, extra = insert && n === capacity ? Math.max(1, capacity) : 0;
      const additions = this.#prepare(input, extra);
      for (const node of additions) this.#append(node);
      if (extra) {
        if (state.head) {
          const saved = Array.from({length: n}, (_, i) => slots[slot(i)]);
          for (let i = 0; i < n; ++i) slots[1 + i] = saved[i];
          state.head = 0;
        }
        for (let i = 0; i < extra; ++i) slots.push(0n);
        this.#edges += extra;
      }
      if (!insert) slots[slot(op === 6 ? Number(key) : found!)] = input;
      else {
        if (table) {
          state.keys.push(key);
          state.index.set(key, n);
        }
        if (op === 2) state.head = (state.head + slots.length - 2) % (slots.length - 1);
        slots[slot(op === 2 ? 0 : n)] = input;
        ++state.count;
      }
      return true;
    });
  }
  read(value: HeapValue): HeapValue { this.#available(); return this.#cell(value).values[0]; }
  write(value: HeapValue, next: HeapValue): void {
    this.#operation([value, next], () => {
      const target = this.#cell(value), additions = this.#prepare(next, 0);
      for (const node of additions) this.#append(node);
      target.values[0] = next;
    });
  }
  collect(): Collection {
    this.#available(); this.#collecting = true;
    try {
      const beforeCells = this.#cells, marked = new Set<Node>(), work: HeapValue[] = [];
      for (const frame of this.#frames) {
        for (const read of frame.roots) { const value = read(); if (value !== undefined) { validValue(value); work.push(value); } }
        for (const read of frame.vectors) for (const value of read()) { validValue(value); work.push(value); }
        for (const value of frame.temporaries) work.push(value);
      }
      for (const operands of this.#operands) for (const value of operands) { validValue(value); work.push(value); }
      for (const node of this.#nodes) if (registryOwners.get(node)! > 1) work.push(node);
      // Traverse unregistered immutable root containers too: their children may
      // be registered cells even though the container never entered a payload.
      while (work.length) {
        const value = work.pop()!;
        if (!isNode(value) || marked.has(value)) continue;
        this.#payloadNode(value, true); marked.add(value);
        for (const child of children(value)) work.push(child);
      }
      let reclaimedCells = 0, reclaimedNodes = 0;
      for (const node of this.#nodes) if (!marked.has(node)) {
        const cell = cells.get(node as Cell);
        if (cell !== undefined) { this.#retireBuffer(node as Cell); delete cell.collection; this.#edges -= cell.values.length; cell.values.length = 0; --this.#cells; ++reclaimedCells; }
        this.#remove(node); ++reclaimedNodes;
      }
      ++this.#collections;
      this.#nextCollection = Math.min(this.#limits.maximumNodes, Math.max(256,
        this.#nodes.size > this.#limits.maximumNodes / 2 ? this.#limits.maximumNodes : this.#nodes.size * 2));
      return {beforeCells, afterCells: this.#cells, reclaimedCells, reclaimedNodes};
    } finally { this.#collecting = false; }
  }
  stats(): HeapStats { return {cells: this.#cells, nodes: this.#nodes.size, edges: this.#edges, collections: this.#collections}; }
  close(): void {
    if (this.#owner.closed) return;
    this.#available(); this.#owner.closed = true;
    for (const frame of this.#frames) { frame.active = false; frame.roots.length = 0; frame.vectors.length = 0; frame.temporaries.length = 0; }
    this.#frames.clear();
    this.#buffers.clear(); this.#storage.clear(); this.#bufferBytes = 0;
    for (const node of this.#nodes) { const cell = cells.get(node as Cell); if (cell !== undefined) cell.values.length = 0; }
    for (const node of this.#nodes) {
      const owners = registryOwners.get(node)!;
      if (owners === 1) registryOwners.delete(node); else registryOwners.set(node, owners - 1);
    }
    this.#nodes.clear(); this.#cells = 0; this.#edges = 0;
  }
}
