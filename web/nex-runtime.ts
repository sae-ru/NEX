// NEX value semantics shared by generated TypeScript and browser applications.
import {ByteBuffer, ByteError} from './nex-bytes.ts';
export {ByteBuffer};
export const TYPE: unique symbol = Symbol('NEX.type');
export const CASE: unique symbol = Symbol('NEX.case');
export type Callable = (...arguments_: never[]) => Value | void;
export type Value = bigint | number | boolean | string | ByteBuffer | ReadonlyArray<Value> | RecordValue | Callable;
export interface RecordValue {
  readonly [TYPE]: string;
  readonly [CASE]?: string;
  readonly [key: string]: Value;
}
type ErrorValue = RecordValue & { readonly [TYPE]: 'nex.error'; readonly code: string; readonly message: string };
type Success<T extends Value> = RecordValue & { readonly [TYPE]: 'nex.result.ok'; readonly ok: T };
type Failure = RecordValue & { readonly [TYPE]: 'nex.result.error'; readonly error: ErrorValue };
export type Result<T extends Value> = Success<T> | Failure;
export function ok<T extends Value>(value: T): Result<T> { return record<Success<T>>('nex.result.ok', [['ok', value]]); }
export function err<T extends Value>(code: string, message: string): Result<T> {
  return record<Failure>('nex.result.error', [['error', record<ErrorValue>('nex.error', [['code', code], ['message', message]])]]);
}
export function isOk<T extends Value>(value: Result<T>): boolean { return value[TYPE] === 'nex.result.ok'; }
export function unwrap<T extends Value>(value: Result<T>, site?: Site): T {
  if (value[TYPE] === 'nex.result.error') fail('E_RESULT', value.error.code + ': ' + value.error.message, site);
  return value.ok;
}
export function errorCode<T extends Value>(value: Result<T>): string { return value[TYPE] === 'nex.result.error' ? value.error.code : ''; }
export function errorMessage<T extends Value>(value: Result<T>): string { return value[TYPE] === 'nex.result.error' ? value.error.message : ''; }
// Private non-value sentinel: only an emitted function boundary handles it.
class ResultPropagation {
  readonly failure: Failure;
  constructor(failure: Failure) { this.failure = failure; }
}
export function propagate<T extends Value>(value: Result<T>): T {
  if (value[TYPE] === 'nex.result.error') throw new ResultPropagation(value);
  return value.ok;
}
export function resultScope<T extends Value>(body: () => Result<T>): Result<T> {
  try { return body(); }
  catch (error) { if (error instanceof ResultPropagation) return error.failure; throw error; }
}
// Generated resumable functions use the same source return boundary.
export function propagatedFailure(error: unknown): Failure | undefined {
  return error instanceof ResultPropagation ? error.failure : undefined;
}
export type Site = readonly [file: string, line: number, column: number, operationSite?: string];
export class NexError extends Error {
  readonly code: string;
  readonly site?: Site;
  constructor(code: string, message: string, site?: Site) {
    super(message); this.name = 'NexError'; this.code = code; this.site = site;
  }
}
function fail(code: string, message: string, site?: Site): never { throw new NexError(code, message, site); }
// The synchronous TypeScript backend evaluates ordered CPU maps serially. It
// provides the same pure value/error contract, not browser worker parallelism.
const callableCaptures = new WeakMap<Callable, ReadonlyArray<Value>>();
const privateTaskValues = new WeakMap<object, 'task_scope' | 'task' | 'channel'>();
// These annotations classify values for ordinary equality/printing/map guards;
// they never grant authority in the private task scheduler's separate owner map.
export function annotateTaskValue(value: RecordValue, kind: 'task_scope' | 'task' | 'channel'): void { privateTaskValues.set(value, kind); }
export function captureValues(callback: Callable): ReadonlyArray<Value> | undefined { return callableCaptures.get(callback); }
export function captured<F extends Callable>(values: ReadonlyArray<Value>, callback: F): F {
  callableCaptures.set(callback, Object.freeze([...values])); return callback;
}
type ParallelControl = { steps: number; depth: number; deadline: number };
let parallelControl: ParallelControl | undefined;
export function parallelPoll(site?: Site): void {
  if (!parallelControl) return;
  if (++parallelControl.steps > 1000000) fail('E_LIMIT', 'parallel execution budget exceeded', site);
  if (performance.now() >= parallelControl.deadline) fail('E_TIMEOUT', 'parallel execution deadline exceeded', site);
}
export function parallelEnter(site?: Site): void {
  if (!parallelControl) return;
  if (parallelControl.depth >= 256) fail('E_LIMIT', 'parallel callback call depth exceeds 256', site);
  parallelPoll(site); ++parallelControl.depth;
}
export function parallelLeave(): void { if (parallelControl) --parallelControl.depth; }
function parallelValue(value: Value, site?: Site): void {
  const pending: Value[] = [value], seen = new Set<object>(); let members = 1;
  while (pending.length) {
    const next = pending.pop()!;
    if (next === null || next === undefined) fail('E_PARALLEL_VALUE', 'parallel value is not a NEX value', site);
    if (typeof next !== 'object' && typeof next !== 'function') continue;
    if (privateTaskValues.has(next)) fail('E_PARALLEL_VALUE', 'parallel value cannot contain task authority', site);
    if (seen.has(next)) continue; seen.add(next);
    if (seen.size > 262144) fail('E_LIMIT', 'parallel value graph exceeds its object limit', site);
    if (seen.size % 64 === 0) parallelPoll(site);
    let children: ReadonlyArray<Value>;
    if (typeof next === 'function') {
      const captures = callableCaptures.get(next);
      if (!captures) fail('E_PARALLEL_VALUE', 'parallel callback has no checked capture metadata', site);
      children = captures;
    } else if (next instanceof ByteBuffer) children = [];
    else children = Array.isArray(next) ? next : Object.values(next);
    if (children.length > 262144 - members) fail('E_LIMIT', 'parallel value graph exceeds its member limit', site);
    members += children.length; for (const child of children) pending.push(child);
  }
}
export function validateParallelValue(value: Value, site?: Site): void { parallelValue(value, site); }
export function parallelMap<T extends Value, U extends Value>(items: ReadonlyArray<T>, callback: (item: T) => U, workers: bigint, site?: Site): ReadonlyArray<U> {
  if (workers < 1n || workers > 16n) fail('E_RANGE', 'parallel worker count must be in 1..16', site);
  if (items.length > 65536) fail('E_LIMIT', 'parallel input exceeds 65536 items', site);
  const previous = parallelControl;
  if (!parallelControl) parallelControl = {steps: 0, depth: 0, deadline: performance.now() + 5000};
  try {
    parallelPoll(site); parallelValue(items, site); parallelValue(callback, site);
    const output: U[] = []; let failure: NexError | undefined;
    for (const item of items) {
      try { parallelPoll(site); const value = callback(item); parallelValue(value, site); output.push(value); }
      catch (error) {
        if (!(error instanceof NexError) || ['E_LIMIT', 'E_TIMEOUT', 'E_CANCELLED', 'E_MEMORY'].includes(error.code)) throw error;
        if (!failure) failure = error;
      }
    }
    parallelPoll(site); if (failure) throw failure; return list(output);
  } finally { parallelControl = previous; }
}
const MIN = -9223372036854775808n, MAX = 9223372036854775807n;
export function utcMilliseconds(): bigint { return BigInt(Date.now()); }
export function monotonicNanoseconds(): bigint { return BigInt(Math.trunc(performance.now() * 1000000)); }

export function checked(value: bigint, site?: Site): bigint {
  if (value < MIN || value > MAX) fail('E_OVERFLOW', 'i64 arithmetic overflow', site);
  return value;
}
export function add(a: bigint, b: bigint, site?: Site): bigint { return checked(a + b, site); }
export function sub(a: bigint, b: bigint, site?: Site): bigint { return checked(a - b, site); }
export function mul(a: bigint, b: bigint, site?: Site): bigint { return checked(a * b, site); }
export function neg(a: bigint, site?: Site): bigint { return checked(-a, site); }
export function div(a: bigint, b: bigint, site?: Site): bigint {
  if (b === 0n) fail('E_DIV_ZERO', 'division by zero', site);
  return checked(a / b, site);
}
export function rem(a: bigint, b: bigint, site?: Site): bigint {
  if (b === 0n) fail('E_DIV_ZERO', 'division by zero', site);
  return a % b;
}
// Finite binary64 helpers for the upcoming source-language milestone. Keep
// per-operation rounding visible; never combine expressions under fast-math.
export function finiteFloat(value: number, site?: Site): number {
  if (!Number.isFinite(value)) fail('E_FLOAT', 'non-finite f64 result', site);
  return value === 0 ? 0 : value;
}
export function scalarWidth<T extends bigint|number>(kind: string,x:T,site?:Site):T {
  if(typeof x==='number'){
    const y=Math.fround(x);
    if(!Number.isFinite(y))fail('E_FLOAT_RANGE','non-finite f32 result',site);
    return (y===0?0:y) as T;
  }
  if(kind==='u8'?x<0n||x>255n:x< -2147483648n||x>2147483647n)
    fail('E_OVERFLOW',kind+' arithmetic overflow',site);
  return x;
}
export function floatAdd(a: number, b: number, site?: Site): number { return finiteFloat(finiteFloat(a, site) + finiteFloat(b, site), site); }
export function floatSub(a: number, b: number, site?: Site): number { return finiteFloat(finiteFloat(a, site) - finiteFloat(b, site), site); }
export function floatMul(a: number, b: number, site?: Site): number { return finiteFloat(finiteFloat(a, site) * finiteFloat(b, site), site); }
export function floatDiv(a: number, b: number, site?: Site): number {
  a = finiteFloat(a, site); b = finiteFloat(b, site);
  if (b === 0) fail('E_DIV_ZERO', 'division by zero', site);
  return finiteFloat(a / b, site);
}
export function floatRem(a: number, b: number, site?: Site): number {
  a = finiteFloat(a, site); b = finiteFloat(b, site);
  if (b === 0) fail('E_DIV_ZERO', 'division by zero', site);
  return finiteFloat(a % b, site);
}
// Portable counterpart to the SDK's little-endian bulk numeric operations.
// Only the checked std/dense module can request these signatures.
class DenseError extends Error {
  readonly code: string;
  constructor(code: string, message: string) { super(message); this.code=code; }
}
function denseValue(op: string, args: Value[]): Value {
  const reject = (code: string, reason: string): never => { throw new DenseError(code, reason); };
  const shape = (ok: boolean) => { if (!ok) reject("E_SHAPE", "dense array dimensions do not match"); };
  function narrow(x: number): number {
    const value=Math.fround(x);
    if (!Number.isFinite(value)) reject("E_FLOAT_RANGE","non-finite binary32");
    return value===0 ? 0 : value;
  }
  function data(i: number): DataView {
    const bytes=(args[i] as ByteBuffer).toUint8Array();
    return new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
  }
  function finish(view: DataView): ByteBuffer { return ByteBuffer.copy(new Uint8Array(view.buffer)); }
  const numberAt = (v: DataView, i: number) => narrow(v.getFloat32(i*4,true));
  if(op.startsWith('x_')){
    const kind=op.slice(2), view=data(0), size=view.byteLength;
    const input=new Uint8Array(view.buffer,view.byteOffset,size);
    const x=args[1] as bigint, y=args[2] as bigint, z=args[3] as bigint;
    const num=args[1] as number;
    const signed=(v: bigint)=>BigInt.asIntN(64,v);
    const unsigned=(v: bigint)=>BigInt.asUintN(64,v);
    const finite=(v: number)=>{
      if(!Number.isFinite(v))reject('E_FLOAT_RANGE','operation has no finite result');
      return v===0?0:v;
    };
    const width=(w: bigint)=>{
      if(![1n,2n,4n,8n].includes(w))reject('E_RANGE','expected 1, 2, 4 or 8 bytes');
      return Number(w);
    };
    const encoded=(s: string)=>ByteBuffer.copy(new TextEncoder().encode(s));
    const ascii=()=>{
      if(!size||size>4096)reject('E_FORMAT','invalid number length');
      return String.fromCharCode(...input);
    };
    const pad=(s: string)=>encoded(s.padStart(Number(z),' '));
    const integerBase=(b: bigint)=>{
      if(b<2n||b>36n)reject('E_RANGE','invalid base');
    };
    if(kind==='atan2')return finite(Math.atan2(num,args[2] as number));
    if(kind==='hypot')return finite(Math.hypot(num,args[2] as number));
    if(kind==='log1p')return finite(Math.log1p(num));
    if(kind==='expm1')return finite(Math.expm1(num));
    if(kind==='log2')return finite(Math.log2(num));
    if(kind==='floor')return finite(Math.floor(num));
    if(kind==='ceil')return finite(Math.ceil(num));
    if(kind==='trunc')return finite(Math.trunc(num));
    if(kind==='round_even'){
      const lo=Math.floor(num);
      return finite(num-lo===0.5 && lo%2===0 ? lo : Math.round(num));
    }
    if(kind==='format_i64'||kind==='format_f64'){
      if(z<0n||z>256n)reject('E_RANGE','invalid field width');
      if(kind==='format_i64'){
        integerBase(y);
        return pad(x.toString(Number(y)));
      }
      if(y<0n||y>17n)reject('E_RANGE','invalid precision');
      // Round the exact binary64 fraction once, including decimal ties and magnitudes >= 1e21.
      const binary=new DataView(new ArrayBuffer(8));
      binary.setFloat64(0,Math.abs(num));
      const bits=binary.getBigUint64(0), exp=bits>>52n;
      const mantissa=(bits&((1n<<52n)-1n))+(exp===0n?0n:1n<<52n);
      const shift=(exp||1n)-1075n;
      const scaled=(mantissa*10n**y)<<(shift>0n?shift:0n);
      const unit=1n<<(shift<0n?-shift:0n);
      const q=scaled/unit, rem=(scaled%unit)*2n;
      const rounded=q+(rem>unit||(rem===unit&&(q&1n)!==0n)?1n:0n);
      const digits=rounded.toString().padStart(Number(y)+1,'0');
      const split=digits.length-Number(y);
      return pad((num<0?'-':'')+digits.slice(0,split)+(y?'.'+digits.slice(split):''));
    }
    if(kind==='parse_i64'){
      integerBase(x);
      const s=ascii().toLowerCase(), start=s[0]==='-'||s[0]==='+'?1:0;
      if(start===s.length)reject('E_FORMAT','invalid sign');
      let v=0n;
      for(let i=start;i<s.length;i++){
        const digit=BigInt('0123456789abcdefghijklmnopqrstuvwxyz'.indexOf(s[i]));
        if(digit<0n||digit>=x)reject('E_FORMAT','invalid integer');
        if(v<=1n<<63n)v=v*x+digit;
      }
      if(s[0]==='-')v=-v;
      if(signed(v)!==v)reject('E_RANGE','integer overflow');
      return v;
    }
    if(kind==='parse_f64'){
      const s=ascii();
      if(!/^[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?$/.test(s))reject('E_FORMAT','invalid decimal');
      const v=Number(s);
      if(v===0&&/[1-9]/.test(s.split(/[eE]/)[0]))reject('E_FLOAT_RANGE','operation has no finite result');
      return finite(v);
    }
    if(kind==='read_word'||kind==='write_word'){
      const n=width(y);
      if(z!==0n&&z!==1n)reject('E_RANGE','invalid byte order');
      if(kind==='read_word'){
        if(x<0n||x+y>BigInt(size))reject('E_BOUNDS','truncated integer field');
        let v=0n;
        for(let i=0;i<n;++i)v|=BigInt(input[Number(x)+(z?n-1-i:i)])<<BigInt(i*8);
        return signed(v);
      }
      if(n<8&&(x<0n||x>=1n<<(8n*y)))reject('E_RANGE','integer does not fit');
      const out=new Uint8Array(n);
      for(let i=0;i<n;++i)out[z?n-1-i:i]=Number((x>>BigInt(i*8))&255n);
      return ByteBuffer.copy(out);
    }
    if(kind==='byteswap'){
      let v=0n;
      for(let i=0n;i<64n;i+=8n)v=(v<<8n)|((x>>i)&255n);
      return signed(v);
    }
    if(kind==='rotl'){
      const shift=y&63n, value=unsigned(x);
      return signed((value<<shift)|(value>>(64n-shift)));
    }
    if(kind==='popcount'||kind==='countl_zero'||kind==='countr_zero'){
      const bits=unsigned(x).toString(2).padStart(64,'0');
      return BigInt(kind==='popcount'?bits.replace(/0/g,'').length:
        kind==='countl_zero'?bits.length-bits.replace(/^0+/,'').length:63-bits.lastIndexOf('1'));
    }
    if(kind==='count_bits'){
      let count=0;
      for(let v of input)while(v!==0){v&=v-1;count++;}
      return BigInt(count);
    }
    if(kind==='swap_words'){
      const n=width(x);
      if(size%n)reject('E_SHAPE','partial word');
      const out=new Uint8Array(size);
      for(let i=0;i<size;i++)out[i]=input[i+n-1-2*(i%n)];
      return ByteBuffer.copy(out);
    }
    if(kind==='parse_lines_i32'){
      if(!size)return ByteBuffer.copy(input);
      const lines=new TextDecoder('utf-8',{ignoreBOM:true}).decode(input).split('\n');
      if(lines[lines.length-1]==='')lines.pop();
      const out=new DataView(new ArrayBuffer(lines.length*4));
      lines.forEach((s,i)=>{
        const n=Number(s);
        if(!/^-?\d+$/.test(s)||n< -2147483648||n>2147483647)reject('E_FORMAT','invalid i32 record');
        out.setInt32(4*i,n,true);
      });
      return finish(out);
    }
    const n=size/4, at=(i: number)=>view.getInt32(4*i,true);
    if(size%4)reject('E_SHAPE','incomplete 32-bit column');
    if(kind==='format_lines_i32'){
      let text='';
      for(let i=0;i<n;i++)text+=String(at(i))+'\n';
      return encoded(text);
    }
    if(kind==='log1p_sum_f32'){
      let total=0;
      for(let i=0;i<n;i++)total+=Math.log1p(numberAt(view,i));
      return finite(total);
    }
    if(kind==='rows_sum_i32'){
      if(x<0n||y<0n||z<y||y>BigInt(n)||(x>0n&&y>0n&&(x-1n)*z+y>BigInt(n)))
        reject('E_SHAPE','invalid row extent or pitch');
      let total=0n;
      if(y>0n)for(let i=0;i<Number(x);i++)
        for(let j=0;j<Number(y);j++)total+=BigInt(at(i*Number(z)+j));
      return total;
    }
    if(kind==='sum_above_i32'){
      if(y<0n)reject('E_RANGE','negative limit');
      let total=0n,left=y;
      for(let i=0;i<n && left;i++){
        const v=BigInt(at(i));
        if(v>x){total+=v;--left;}
      }
      return total;
    }
    if(kind==='top_k_i32'||kind==='nth_i32'){
      if(x<0n||x>BigInt(n)||(kind==='nth_i32'&&Number(x)===n))reject('E_RANGE','invalid rank or count');
      const ids=Array.from({length:n},(_,i)=>i).sort((i,j)=>at(j)-at(i)||i-j);
      return kind==='nth_i32'?BigInt(ids[Number(x)]):list(ids.slice(0,Number(x)).map(BigInt));
    }
    if(kind==='lower_bounds_i32'){
      const keys=data(1), out=new DataView(new ArrayBuffer(keys.byteLength));
      if(keys.byteLength%4)reject('E_SHAPE','incomplete 32-bit column');
      for(let i=0;i<keys.byteLength;i+=4){
        const key=keys.getInt32(i,true);
        let lo=0,hi=n;
        while(lo<hi){
          const mid=Math.floor((lo+hi)/2);
          if(at(mid)<key)lo=mid+1;else hi=mid;
        }
        out.setInt32(i,lo,true);
      }
      return finish(out);
    }
    return reject('E_INTERNAL','unknown column operation');
  }
  if (op.startsWith('pack_')) {
    const values=args[0] as ReadonlyArray<bigint|number>;
    const width=(op==='pack_u8'||op==='pack_i8') ? 1 : 4;
    const output=new DataView(new ArrayBuffer(width*values.length));
    values.forEach((v,i)=>{
      if (op==='pack_f32') output.setFloat32(4*i,narrow(v as number),true);
      else {
        if ((op==='pack_i32' && (v< -2147483648n || v>2147483647n)) ||
            (op==='pack_i8' && (v< -128n || v>127n)) ||
            (op==='pack_u8' && (v<0n || v>255n))) reject('E_RANGE','integer outside element range');
        if (width===1) output.setUint8(i,Number(v));
        else output.setInt32(i*4,Number(v),true);
      }
    });
    return finish(output);
  }
  if(op.startsWith('order_')||op.startsWith('nth_')||op.startsWith('partial_order_')){
    const keys=args[0] as ReadonlyArray<bigint|number|string>;
    const count=keys.length,nth=op.startsWith('nth_');
    const k=args.length>1?Number(args[1]):count;
    if(k<0||k>count||(nth&&k===count))reject('E_RANGE','invalid rank or count');
    const ids=Array.from({length:count},(_,i)=>i);
    // JavaScript string comparison orders UTF-16 units. NEX orders scalars.
    const scalarKeys=op.endsWith('_str')?keys.map(key=>Array.from(key as string,c=>c.codePointAt(0)!)):undefined;
    ids.sort((i,j)=>{
      if(scalarKeys){
        const l=scalarKeys[i],r=scalarKeys[j];
        for(let p=0;p<Math.min(l.length,r.length);++p)if(l[p]!==r[p])return l[p]-r[p];
        return l.length-r.length||i-j;
      }
      return keys[i]===keys[j]?i-j:keys[i]<keys[j]?-1:1;
    });
    return nth?BigInt(ids[k]):list(ids.slice(0,k).map(i=>BigInt(i)));
  }
  if (op.endsWith('_i64')) {
    const items=args[0] as ReadonlyArray<bigint>;
    const out: bigint[]=[];
    if (op==='sorted_i64') return list([...items].sort((a,b)=>a<b?-1:a>b?1:0));
    if (op==='window_max_i64') {
      const width=Number(args[1]);
      if (width<=0) reject('E_RANGE','window must be positive');
      const queue:number[]=[];
      let start=0;
      for(let i=0;i<items.length;i++){
        while(start<queue.length && queue[start]<=i-width) start++;
        while(start<queue.length && items[queue[queue.length-1]]<=items[i]) queue.pop();
        queue.push(i);
        if(i+1>=width) out.push(items[queue[start]]);
      }
      return list(out);
    }
    if (op==='sum_i64' || op==='prefix_i64') {
      let sum=0n;
      for(const value of items){
        sum+=value;
        if(sum< -9223372036854775808n || sum>9223372036854775807n)
          reject('E_OVERFLOW','dense signed sum overflow');
        if(op==='prefix_i64') out.push(sum);
      }
      return op==='sum_i64'?sum:list(out);
    }
    const counts=new Map<bigint,bigint>();
    for(const value of items) counts.set(value,(counts.get(value)??0n)+1n);
    for(const [key,value] of counts){out.push(key);if(op==='histogram_i64')out.push(value);}
    return list(out);
  }
  const a=data(0);
  if(op==='find_bytes'){
    const needle=data(1),start=Number(args[2]);
    if(start<0||start>a.byteLength)reject('E_BOUNDS','invalid byte offset');
    outer: for(let i=start;i<=a.byteLength-needle.byteLength;++i){
      for(let j=0;j<needle.byteLength;++j)if(a.getUint8(i+j)!==needle.getUint8(j))continue outer;
      return BigInt(i);
    }
    return -1n;
  }
  if (op==='matmul_i8' || op==='matmul_f32') {
    const b=data(1), f32=op==='matmul_f32';
    const m=args[2] as bigint,k=args[3] as bigint,n=args[4] as bigint;
    shape(m>0n && k>0n && n>0n);
    if (m*k*n>67108864n) reject('E_LIMIT','dense matrix work limit exceeded');
    const width=f32?4:1;
    shape(a.byteLength===Number(m*k)*width && b.byteLength===Number(k*n)*width);
    const output=new DataView(new ArrayBuffer(4*Number(m*n)));
    const read=(v:DataView,i:number)=>f32?numberAt(v,i):v.getInt8(i);
    const rows=Number(m), columns=Number(n), inner=Number(k);
    for(let i=0;i<rows;i++) for(let j=0;j<columns;j++){
      let sum=0;
      for(let q=0;q<inner;q++) sum+=read(a,i*inner+q)*read(b,q*columns+j);
      if(f32) output.setFloat32((i*columns+j)*4,narrow(sum),true);
      else {
        if(sum< -2147483648 || sum>2147483647) reject("E_COMPUTE_OVERFLOW","matrix result outside i32");
        output.setInt32((i*columns+j)*4,sum,true);
      }
    }
    return finish(output);
  }
  const width=(op==='i8_at'||op==='u8_at') ? 1 : 4;
  shape(a.byteLength%width===0);
  const size=a.byteLength/width;
  if(op.endsWith('_at')){
    const i=Number(args[1]);
    if(i<0||i>=size) reject('E_BOUNDS','invalid dense index');
    if(op==='f32_at')return numberAt(a,i);
    return BigInt(op==='i32_at'?a.getInt32(i*4,true):op==='i8_at'?a.getInt8(i):a.getUint8(i));
  }
  if(op==='dot_f32'){
    const b=data(1);
    shape(a.byteLength===b.byteLength);
    let sum=0;
    for(let i=0;i<size;i++)sum+=numberAt(a,i)*numberAt(b,i);
    return sum===0 ? 0 : sum;
  }
  if(op==='affine_sum_f32'){
    const scale=narrow(args[1] as number),bias=narrow(args[2] as number);
    let sum=0;
    for(let i=0;i<size;++i)sum+=narrow(narrow(numberAt(a,i)*scale)+bias);
    return sum===0?0:sum;
  }
  if(op==='affine_f32'){
    const scale=narrow(args[1] as number), bias=narrow(args[2] as number);
    const output=new DataView(new ArrayBuffer(size*4));
    for(let i=0;i<size;i++)
      output.setFloat32(i*4,narrow(narrow(numberAt(a,i)*scale)+bias),true);
    return finish(output);
  }
  const top=op==='top_k_f32';
  const count=top?size:size/5, limit=Number(args[1]);
  if(top && (limit<0 || limit>count)) reject('E_RANGE','invalid k');
  shape(Number.isInteger(count));
  if(!top && count>16384) reject('E_LIMIT','dense NMS row limit exceeded');
  const order=Array.from({length:count},(_,i)=>({i,score:numberAt(a,top?i:i*5+4)}));
  order.sort((x,y)=>y.score-x.score||x.i-y.i);
  if(top)return list(order.slice(0,limit).map(x=>BigInt(x.i)));
  const kept: number[][]=[], ids: bigint[]=[];
  for(const {i} of order){
    const x=numberAt(a,i*5),y=numberAt(a,i*5+1),u=numberAt(a,i*5+2),v=numberAt(a,i*5+3);
    const area=Math.max(0,narrow(u-x))*Math.max(0,narrow(v-y));
    const skip=kept.some(([l,t,r,b,previous])=>{
      const intersection=Math.max(0,Math.min(u,r)-Math.max(x,l))*Math.max(0,Math.min(v,b)-Math.max(y,t));
      const union=area+previous-intersection;
      return (union>0 ? intersection/union : 0)>=limit;
    });
    if(!skip){kept.push([x,y,u,v,area]);ids.push(BigInt(i));}
  }
  return list(ids);
}
export function dense<T extends Value>(op: string, ...args: Value[]): Result<T> {
  try { return ok(denseValue(op,args) as T); }
  catch(error){
    if(error instanceof DenseError)return err(error.code,error.message);
    throw error;
  }
}
export function floatMath(operation: number, value: number): Result<number> {
  const operations = [Math.fround, Math.sqrt, Math.log, Math.sin, Math.cos, Math.exp];
  const result = operations[operation](value);
  return Number.isFinite(result) ? ok(result === 0 ? 0 : result) : err('E_FLOAT_RANGE', 'operation has no finite result');
}

export function floatNeg(value: number, site?: Site): number { return finiteFloat(-finiteFloat(value, site), site); }
export function asFloat(value: bigint): number { return finiteFloat(Number(checked(value))); }
export function asInteger(value: number): Result<bigint> {
  value = finiteFloat(value);
  if (value < -9223372036854775808 || value >= 9223372036854775808) return err('E_RANGE', 'f64 value is outside i64 range');
  return ok(BigInt(Math.trunc(value)));
}
export function formatFloat(value: number): string { return finiteFloat(value).toExponential().replace('e+', 'e'); }
export function assert(value: boolean, site?: Site): void { if (!value) fail('E_ASSERT', 'assertion failed', site); }
export function string(value: string, site?: Site): string {
  for (let i = 0; i < value.length; ++i) {
    const c = value.charCodeAt(i);
    if (c >= 0xd800 && c <= 0xdbff) {
      const low = value.charCodeAt(++i);
      if (!(low >= 0xdc00 && low <= 0xdfff)) fail('E_UTF8', 'unpaired UTF-16 surrogate at browser boundary', site);
    } else if (c >= 0xdc00 && c <= 0xdfff) fail('E_UTF8', 'unpaired UTF-16 surrogate at browser boundary', site);
  }
  return value;
}
function byteOperation<T>(operation: () => T, site?: Site): T {
  try { return operation(); }
  catch (error) { if (error instanceof ByteError) fail(error.code, error.message, site); throw error; }
}
// Compiler-only construction primitive. Invalid octets trap E_RANGE; the
// published buffer is ordinary immutable NEX bytes.
export function bytesBuilderFinish(values: ReadonlyArray<bigint>, site?: Site): ByteBuffer {
  return byteOperation(() => ByteBuffer.fromIntegers(values), site);
}
export function bytesFromIntegers(values: ReadonlyArray<bigint>): Result<ByteBuffer> {
  try { return ok(ByteBuffer.fromIntegers(values)); }
  catch (error) { if (error instanceof ByteError && error.code === 'E_RANGE') return err(error.code, error.message); throw error; }
}
export function utf8Bytes(text: string, site?: Site): ByteBuffer { return ByteBuffer.copy(new TextEncoder().encode(string(text, site))); }
export function decodeUTF8(value: ByteBuffer): Result<string> {
  const data = value.toUint8Array();
  try { return ok(new TextDecoder('utf-8', {fatal: true, ignoreBOM: true}).decode(data)); }
  catch (error) { if (!(error instanceof TypeError)) throw error; }
  // Keep the host decoder's fast path for valid input; classify a rejection
  // because it collapses malformed sequences and invalid Unicode scalars.
  for (let i = 0; i < data.length;) {
    const first = data[i];
    const count = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2 : first >= 0xe0 && first <= 0xef ? 3 : first >= 0xf0 && first <= 0xf4 ? 4 : 0;
    if (!count || count > data.length - i) return err('E_UTF8', 'invalid UTF-8 string');
    let code = first & (count === 1 ? 0x7f : count === 2 ? 0x1f : count === 3 ? 0x0f : 0x07);
    for (let j = 1; j < count; ++j) {
      const next = data[i + j];
      if ((next & 0xc0) !== 0x80) return err('E_UTF8', 'invalid UTF-8 string');
      code = (code << 6) | (next & 0x3f);
    }
    if ((count === 2 && code < 0x80) || (count === 3 && code < 0x800) || (count === 4 && code < 0x10000) || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return err('E_UTF8', 'invalid Unicode scalar');
    i += count;
  }
  return err('E_UTF8', 'invalid UTF-8 string');
}
export function encodeBase64(value: ByteBuffer): string { return value.base64(); }
export function decodeBase64(text: string): Result<ByteBuffer> {
  try { return ok(ByteBuffer.fromBase64(text)); }
  catch (error) { if (error instanceof ByteError && error.code === 'E_BASE64') return err(error.code, error.message); throw error; }
}
export function bytesIndex(value: ByteBuffer, at: bigint, site?: Site): bigint { return byteOperation(() => value.at(at), site); }
export function bytesPush(value: ByteBuffer, item: bigint, site?: Site): ByteBuffer { return byteOperation(() => value.append(item), site); }
export function bytesSet(value: ByteBuffer, at: bigint, item: bigint, site?: Site): ByteBuffer { return byteOperation(() => value.set(at, item), site); }
export function bytesSlice(value: ByteBuffer, start: bigint, count: bigint, site?: Site): ByteBuffer { return byteOperation(() => value.slice(start, count), site); }
export function bytesConcat(left: ByteBuffer, right: ByteBuffer, site?: Site): ByteBuffer { return byteOperation(() => left.concat(right), site); }
export function list<T extends Value>(items: ReadonlyArray<T>): ReadonlyArray<T> { return Object.freeze([...items]); }
// Compiler-only construction primitives. Source callbacks never receive the
// unpublished buffer. Publication freezes that same array without a full copy.
export function listBuilderStart<T extends Value>(): ReadonlyArray<T> { return []; }
export function listBuilderAppend<T extends Value>(items: ReadonlyArray<T>, value: T): void {
  if (Object.isFrozen(items)) fail('E_RUNTIME', 'cannot append to a published list');
  (items as T[]).push(value);
}
export function listBuilderFinish<T extends Value>(items: ReadonlyArray<T>): ReadonlyArray<T> { return Object.freeze(items); }
// One linear pass; the published string is ordinary immutable NEX text.
export function textBuilderJoin(items: ReadonlyArray<string>): string { return items.join(''); }
export function record<T extends RecordValue>(name: string, fields: ReadonlyArray<readonly [string, Value]>): T {
  const result = Object.create(null) as Record<string | symbol, Value>;
  Object.defineProperty(result, TYPE, { value: name });
  for (const [key, value] of fields) Object.defineProperty(result, key, { value, enumerable: true });
  // The NEX checker established the nominal type and field layout before emission.
  return Object.freeze(result) as unknown as T;
}
export function enumeration<T extends RecordValue>(name: string, tag: string, fields: ReadonlyArray<readonly [string, Value]>): T {
  const result = Object.create(null) as Record<string | symbol, Value>;
  Object.defineProperty(result, TYPE, { value: name }); Object.defineProperty(result, CASE, { value: tag });
  for (const [key, value] of fields) Object.defineProperty(result, key, { value, enumerable: true });
  return Object.freeze(result) as unknown as T;
}
export function invalidEnum(site?: Site): never { return fail('E_ENUM', 'invalid enum discriminant', site); }
export function concat<T extends Value>(a: ReadonlyArray<T>, b: ReadonlyArray<T>): ReadonlyArray<T> { return list([...a, ...b]); }
export function push<T extends Value>(items: ReadonlyArray<T>, value: T): ReadonlyArray<T> { return list([...items, value]); }
function bounds(index: bigint, size: number, site?: Site): number {
  if (index < 0n || index >= BigInt(size)) fail('E_BOUNDS', 'index is outside collection bounds', site);
  return Number(index);
}
export function index<T extends Value>(items: ReadonlyArray<T>, at: bigint, site?: Site): T { return items[bounds(at, items.length, site)]; }
export function set<T extends Value>(items: ReadonlyArray<T>, at: bigint, value: T, site?: Site): ReadonlyArray<T> {
  const i = bounds(at, items.length, site), copy = [...items]; copy[i] = value; return list(copy);
}
export function character(text: string, at: bigint, site?: Site): string { const chars = Array.from(text); return chars[bounds(at, chars.length, site)]; }
export function length(value: string | ByteBuffer | ReadonlyArray<Value>): bigint { return BigInt(typeof value === 'string' ? Array.from(value).length : value.length); }
export function slice(text: string, start: bigint, count: bigint, site?: Site): string {
  const chars = Array.from(text), size = BigInt(chars.length);
  if (start < 0n || count < 0n || start > size || count > size - start) fail('E_BOUNDS', 'slice is outside string bounds', site);
  return chars.slice(Number(start), Number(start + count)).join('');
}
export function contains(text: string, part: string): boolean { return text.includes(part); }
function isList(value: Value): value is ReadonlyArray<Value> { return Array.isArray(value); }
export function equal(a: Value, b: Value): boolean {
  if (a === b) return true;
  if (typeof a !== 'object' || typeof b !== 'object') return false;
  if (privateTaskValues.has(a) || privateTaskValues.has(b)) return false;
  if (a instanceof ByteBuffer || b instanceof ByteBuffer) return a instanceof ByteBuffer && b instanceof ByteBuffer && a.equals(b);
  if (isList(a)) return isList(b) && a.length === b.length && a.every((item, i) => equal(item, b[i]));
  if (isList(b) || a[TYPE] !== b[TYPE] || a[CASE] !== b[CASE]) return false;
  const names = Object.keys(a), other = Object.keys(b);
  return names.length === other.length && names.every((name, i) => name === other[i] && equal(a[name], b[name]));
}
function quoted(value: string): string {
  return '"' + value.replace(/["\\\u0000-\u001f]/g, c => c === '"' || c === '\\' ? '\\' + c : '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0')) + '"';
}
export function representation(value: Value): string {
  if (typeof value === 'number') return formatFloat(value);
  if (typeof value === 'function') return quoted('<function>');
  if (typeof value === 'string') return quoted(value);
  if (typeof value !== 'object') return String(value);
  const taskKind = privateTaskValues.get(value);
  if (taskKind !== undefined) return quoted('<' + taskKind + '>');
  if (value instanceof ByteBuffer) return quoted(value.base64());
  if (isList(value)) return '[' + value.map(representation).join(',') + ']';
  const fields = '{' + Object.keys(value).map(key => quoted(key) + ':' + representation(value[key])).join(',') + '}';
  return value[CASE] === undefined ? fields : '{"case":' + quoted(value[CASE]) + ',"fields":' + fields + '}';
}
export function str(value: Value): string { return typeof value === 'string' ? value : typeof value === 'function' ? '<function>' : representation(value); }
export function print(value: Value): void { console.log(str(value)); }

type Descriptor = 'i64' | 'f64' | 'bool' | 'str' | 'bytes' | { list: Descriptor } | { result: Descriptor } | { record: string } | { enum: string };
export type Schema = { schema: 'nex.wire/1' | 'nex.wire/2'; root: Descriptor; records: Record<string, ReadonlyArray<{ name: string; type: Descriptor }>>; enums?: Record<string, ReadonlyArray<{ name: string; fields: ReadonlyArray<{name: string; type: Descriptor}> }>> };
const JSON_BYTES = 1024 * 1024, JSON_DEPTH = 64, JSON_ITEMS = 10000, JSON_NODES = 100000;
function invalidJSON(message: string): never { throw new NexError('E_JSON', message); }
function utf8Size(text: string): number { return new TextEncoder().encode(text).length; }
export function encodeJSON(value: Value, site?: Site): string {
  let nodes = 0;
  function encode(value: Value, depth: number): string {
    if (typeof value === 'function') invalidJSON('function values cannot cross the JSON boundary');
    if (depth > JSON_DEPTH || ++nodes > JSON_NODES) invalidJSON('JSON value exceeds depth/node limit');
    if (typeof value === 'bigint') return quoted(String(value));
    if (typeof value === 'boolean') return String(value);
    if (typeof value === 'number') return formatFloat(value);
    if (typeof value === 'string') return quoted(value);
    if (value instanceof ByteBuffer) {
      if (value.length > BigInt(Math.floor((JSON_BYTES - 2) / 4) * 3)) invalidJSON('JSON value exceeds byte limit');
      return quoted(value.base64());
    }
    if (!isList(value)) {
      if (value[TYPE] === 'nex.result.ok') return '{"ok":' + encode(value.ok, depth + 1) + '}';
      if (value[TYPE] === 'nex.result.error') {
        const error = value.error as ErrorValue;
        return '{"error":{"code":' + quoted(error.code) + ',"message":' + quoted(error.message) + '}}';
      }
    }
    if (!isList(value) && value[CASE] !== undefined) {
      if (depth + 1 > JSON_DEPTH) invalidJSON('JSON enum wrapper exceeds depth limit');
      const names = Object.keys(value); if (names.length > JSON_ITEMS) invalidJSON('JSON enum exceeds item limit');
      const fields = '{' + names.map(name => quoted(name) + ':' + encode(value[name], depth + 2)).join(',') + '}';
      return '{"case":' + quoted(value[CASE]) + ',"fields":' + fields + '}';
    }
    const names = Object.keys(value);
    if (names.length > JSON_ITEMS) invalidJSON('JSON collection exceeds item limit');
    const result = isList(value) ? '[' + value.map(item => encode(item, depth + 1)).join(',') + ']'
      : '{' + names.map(name => quoted(name) + ':' + encode(value[name], depth + 1)).join(',') + '}';
    if (utf8Size(result) > JSON_BYTES) invalidJSON('JSON value exceeds byte limit');
    return result;
  }
  try {
    const text = encode(value, 0); if (utf8Size(text) > JSON_BYTES) invalidJSON('JSON value exceeds byte limit'); return text;
  } catch (error) { if (error instanceof NexError && !error.site && site) throw new NexError(error.code, error.message, site); throw error; }
}
export function parseJSON(text: string): unknown {
  string(text); if (utf8Size(text) > JSON_BYTES) invalidJSON('JSON input exceeds byte limit');
  // Match the native wire parser's optional leading UTF-8 byte-order mark.
  // Count it against the byte limit, and preserve BOMs inside string values.
  if (text.startsWith('\ufeff')) text = text.slice(1);
  try {
  // JSON.parse validates syntax; this bounded lexical pass also rejects duplicate keys.
  const stack: Array<{ object: boolean; key: boolean; names: Set<string> }> = [];
  let events = 0;
  for (let i = 0; i < text.length; ++i) {
    const c = text[i];
    if (c === '{' || c === '[') {
      stack.push({ object: c === '{', key: c === '{', names: new Set() });
      if (stack.length - 1 > JSON_DEPTH || ++events > JSON_NODES * 3) invalidJSON('JSON input exceeds depth/node limit');
    } else if (c === '}' || c === ']') stack.pop();
    else if (c === ',' && stack.length && stack[stack.length - 1].object) stack[stack.length - 1].key = true;
    else if (c === '"') {
      const start = i++;
      while (i < text.length && text[i] !== '"') { if (text[i] === '\\') ++i; ++i; }
      if (i >= text.length) invalidJSON('unterminated JSON string');
      if (++events > JSON_NODES * 3) invalidJSON('JSON input exceeds depth/node limit');
      const decoded = string(JSON.parse(text.slice(start, i + 1)) as string);
      const frame = stack[stack.length - 1];
      if (frame?.object && frame.key) {
        const key = decoded;
        if (frame.names.has(key)) invalidJSON('duplicate JSON object key'); frame.names.add(key); frame.key = false;
      }
    }
  }
  return JSON.parse(text);
  } catch { return invalidJSON('invalid JSON text or wire schema'); }
}
function object(value: unknown): value is Record<string, unknown> { return value !== null && typeof value === 'object' && !Array.isArray(value); }
const has = (value: object, key: string) => Object.prototype.hasOwnProperty.call(value, key);
export function decodeJSON<T extends Value>(text: string, schema: Schema): Result<T> {
  let nodes = 0;
  function decode(value: unknown, type: Descriptor, depth: number): Value {
    if (depth > JSON_DEPTH || ++nodes > JSON_NODES) invalidJSON('JSON value exceeds depth/node limit');
    if (type === 'i64') {
      if (typeof value !== 'string' || !/^(0|-?[1-9][0-9]*)(?![\s\S])/.test(value)) invalidJSON('i64 requires a canonical decimal JSON string');
      if (value.length > 20) invalidJSON('JSON integer is outside i64 range');
      const number = BigInt(value); if (number < MIN || number > MAX) invalidJSON('JSON integer is outside i64 range'); return number;
    }
    if (type === 'bool') { if (typeof value !== 'boolean') invalidJSON('expected JSON boolean'); return value; }
    if (type === 'f64') { if (typeof value !== 'number' || !Number.isFinite(value)) invalidJSON('f64 requires a finite JSON number'); return finiteFloat(value); }
    if (type === 'str') { if (typeof value !== 'string') invalidJSON('expected JSON string'); return string(value); }
    if (type === 'bytes') {
      if (typeof value !== 'string') invalidJSON('bytes require a canonical base64 JSON string');
      try { return ByteBuffer.fromBase64(value); }
      catch (error) { if (error instanceof ByteError) invalidJSON('bytes require a canonical base64 JSON string'); throw error; }
    }
    if (typeof type === 'string') return invalidJSON('unsupported wire type');
    if ('list' in type) {
      if (!Array.isArray(value) || value.length > JSON_ITEMS) invalidJSON('expected JSON array within item limit');
      return list(value.map(item => decode(item, type.list, depth + 1)));
    }
    if ('result' in type) {
      if (!object(value) || Object.keys(value).length !== 1) invalidJSON('expected tagged JSON result');
      if (has(value, 'ok')) return ok(decode(value.ok, type.result, depth + 1));
      if (!has(value, 'error')) invalidJSON('expected ok or error result');
      const error = value.error;
      if (!object(error) || Object.keys(error).length !== 2 || !has(error, 'code') || !has(error, 'message') || typeof error.code !== 'string' || typeof error.message !== 'string') invalidJSON('invalid JSON error');
      return err(string(error.code), string(error.message));
    }
    if ('enum' in type) {
      if (schema.schema !== 'nex.wire/2' || !object(value) || Object.keys(value).length !== 2 || !has(value, 'case') || !has(value, 'fields') || typeof value.case !== 'string' || !object(value.fields)) invalidJSON('expected tagged JSON enum');
      const variant = schema.enums?.[type.enum]?.find(variant => variant.name === value.case);
      if (!variant) invalidJSON('unknown JSON enum variant'); const payload = value.fields;
      if (Object.keys(payload).length !== variant.fields.length || Object.keys(payload).length > JSON_ITEMS) invalidJSON('JSON enum has missing or unknown fields');
      return enumeration(type.enum, value.case, variant.fields.map(field => { if (!has(payload, field.name)) invalidJSON('JSON enum has missing or unknown fields'); return [field.name, decode(payload[field.name], field.type, depth + 2)] as const; }));
    }
    const fields = schema.records[type.record];
    if (!object(value) || Object.keys(value).length !== fields.length) invalidJSON('JSON record has missing or unknown fields');
    return record(type.record, fields.map(field => {
      if (!has(value, field.name)) invalidJSON('JSON record has missing or unknown fields');
      return [field.name, decode(value[field.name], field.type, depth + 1)] as const;
    }));
  }
  try {
    if (schema.schema !== 'nex.wire/1' && schema.schema !== 'nex.wire/2') invalidJSON('unsupported wire schema');
    return ok(decode(parseJSON(text), schema.root, 0) as T);
  } catch (error) {
    return err('E_JSON', error instanceof NexError && error.code === 'E_JSON' ? error.message : 'invalid JSON text or wire schema');
  }
}
