// Injected by the mobile host generator only when a manifest is supplied.
(() => {
  'use strict';
  const actions = new Set(/*NEX_ALLOWED*/[]);
  const harmony = /*NEX_HARMONY*/false;
  if (window !== window.top) return;
  if (!harmony && location.origin !== 'https://localhost' &&
      !(location.protocol === 'capacitor:' && location.host === 'localhost')) return;
  const pending = new Map();
  let deliver;
  function fail(code) { throw Object.assign(new Error(code), {code: 'E_MOBILE_' + code}); }
  function respond(req, code, value) {
    let data = code ? '' : JSON.stringify(value);
    if (data === undefined || data.length > 750000) { code = 'E_MOBILE_FORMAT'; data = ''; }
    const event = JSON.stringify({id: req.id, code, data});
    queueMicrotask(() => {
      if (deliver === req.target) req.target?.('mobile:' + req.action, event);
    });
  }
  function stop(req, code) {
    clearTimeout(req.timer);
    clearTimeout(req.deadline);
    pending.delete(req.id);
    req.abort?.();
    if (code) respond(req, code);
  }
  async function invoke(req) {
    if (pending.get(req.id) !== req) return;
    const {action,id,data} = req;
    req.timer = undefined;
    if (action === 'location.track' && document.hidden) {
      req.timer = setTimeout(() => invoke(req), 1000);
      return;
    }
    try {
      if (action === 'location.track' && (!/^[0-9]+$/.test(data) || +data < 1000 || +data > 3600000)) fail('RANGE');
      let expectedLength;
      if (action === 'gpu.matmul') {
        const {rows,inner,cols,left,right} = JSON.parse(data);
        if (![rows,inner,cols].every(x => typeof x === 'string' && /^[1-9][0-9]{0,2}$/.test(x) && +x <= 96)
            || !Array.isArray(left) || !Array.isArray(right) || left.length !== rows*inner || right.length !== inner*cols
            || ![...left,...right].every(x => typeof x === 'number' && Number.isFinite(Math.fround(x)))) fail('RANGE');
        expectedLength = rows*cols;
      }
      if (action === 'gpu.affine') {
        const {values, scale, bias} = JSON.parse(data);
        expectedLength = values?.length;
        if (!Array.isArray(values) || !values.length || values.length > 16384 ||
            ![scale,bias,...values].every(x => typeof x === 'number' && Number.isFinite(Math.fround(x)))) fail('RANGE');
      }
      req.deadline = setTimeout(() => {
        if (pending.get(id) === req) stop(req, 'E_MOBILE_TIMEOUT');
      }, 125000);
      const result = harmony ? await harmonyCall(req) :
        await window.Capacitor.nativePromise('NexDevice', 'perform', {action, id, data});
      clearTimeout(req.deadline);
      if (pending.get(id) !== req) return;
      if (result?.code) throw result;
      if (expectedLength && (!result?.value?.values?.every(Number.isFinite) ||
          result.value.values.length !== expectedLength)) fail('RANGE');
      respond(req, '', result?.value);
      if (action === 'location.track') req.timer = setTimeout(() => invoke(req), +data);
      else pending.delete(id);
    } catch (e) {
      if (pending.get(id) !== req) return;
      const code = /^E_MOBILE_[A-Z_]+$/.test(e?.code) ? e.code : 'E_MOBILE_UNAVAILABLE';
      stop(req, code);
    }
  }
  function cancel(req, report) {
    if (req.deadline && !harmony && !req.timer)
      window.Capacitor.nativePromise('NexDevice', 'cancel', {id:req.id}).catch(() => {});
    stop(req, report ? 'E_MOBILE_CANCELLED' : '');
  }
  window.NexDevice = Object.freeze({
    accepts(action) { return actions.has(action); },
    connect(handler) {
      deliver = handler;
      queueMicrotask(() => { if (deliver === handler) handler('mobile:ready', ''); });
      return () => {
        if (deliver !== handler) return;
        deliver = undefined;
        for (const req of pending.values()) cancel(req, false);
      };
    },
    send(kind, id, action, data) {
      if (kind === 'mobile_cancel') {
        if (pending.has(id)) cancel(pending.get(id), true);
        return;
      }
      if (kind !== 'mobile' || !actions.has(action)) fail('DENIED');
      const req = {id, action, data, target:deliver};
      if (pending.has(id) || pending.size >= 16) { respond(req, 'E_MOBILE_BUSY'); return; }
      pending.set(id, req);
      invoke(req);
    },
  });
  // NEX_HARMONY_PROVIDER
})();
