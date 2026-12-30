// Installed only in the allowlisted Capacitor host. A fresh document gets a
// fresh session, so unacknowledged results survive a destroyed WebView.
(() => {
  if (location.origin !== 'https://localhost' || window !== window.top) return;
  const types = Object.freeze(/*NEX_ACTIONS*/{});
  const accepts = name => Object.hasOwn(types, name);
  const session = Array.from(crypto.getRandomValues(new Uint8Array(16)),
    v => v.toString(16).padStart(2, '0')).join('');
  const call = (method, args) => window.Capacitor.nativePromise('NexModules', method, args);
  let dispatch, timer, busy = false;
  async function receive() {
    if (busy || !dispatch || document.hidden) return;
    busy = true;
    try {
      const {events} = await call('receive', {session});
      for (const {action, request_id, delivery, status, value} of events) {
        if (accepts(action) && dispatch)
          dispatch('android:' + action, JSON.stringify({
            request_id, delivery: String(delivery), status,
            value: types[action] === 'i32' ? String(value) : value,
          }));
      }
    } catch (error) {
      console.warn('NEX Android inbox unavailable', error);
    } finally {
      busy = false;
    }
  }
  window.NexAndroid = Object.freeze({
    accepts,
    connect(deliver) {
      dispatch = deliver;
      timer = setInterval(receive, 500);
      document.addEventListener('visibilitychange', receive);
      queueMicrotask(receive);
      return () => {
        dispatch = undefined;
        clearInterval(timer);
        document.removeEventListener('visibilitychange', receive);
      };
    },
    async send(kind, id, action, delivery) {
      if (!accepts(action)) throw new Error('Undeclared Android action');
      try {
        if (kind === 'android_ack') await call('ack', {session, id, action, delivery: Number(delivery)});
        else {
          await call('invoke', {id, action});
          await receive();
        }
      } catch (error) {
        if (kind === 'android_ack') {
          console.warn('NEX Android acknowledgement not stored', error);
          return;
        }
        const value = types[action] === 'bool' ? false : types[action] === 'i32' ? '0' : '';
        dispatch?.('android:' + action,
          JSON.stringify({request_id: id, delivery: '0', status: 'unavailable', value}));
      }
    },
  });
})();
