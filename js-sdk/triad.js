(function () {
  'use strict';

  const pending = new Map();
  const listeners = new Map();
  let nextId = 1;

  function invoke(method, payload) {
    const id = 'req_' + (nextId++);
    const envelope = {
      id,
      from: 'ui',
      to: 'runtime',
      kind: 'request',
      method,
      payload: payload === undefined ? {} : payload,
      error: null
    };

    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (pending.has(id)) {
          pending.delete(id);
          reject(new Error('Request timed out: ' + method));
        }
      }, 30000);

      pending.set(id, { resolve, reject, timer });

      if (typeof window.__triadNativeSend === 'function') {
        window.__triadNativeSend(JSON.stringify(envelope));
      } else {
        clearTimeout(timer);
        pending.delete(id);
        reject(new Error('Triad bridge is unavailable'));
      }
    });
  }

  function on(event, handler) {
    if (!listeners.has(event)) listeners.set(event, []);
    listeners.get(event).push(handler);
  }

  window.__triadOnMessage = function (msg) {
    if (!msg || typeof msg !== 'object') return;

    if (msg.kind === 'response' && pending.has(msg.id)) {
      const entry = pending.get(msg.id);
      pending.delete(msg.id);
      clearTimeout(entry.timer);
      if (msg.error) {
        entry.reject(new Error(msg.error.message || String(msg.error)));
      } else {
        entry.resolve(msg.payload);
      }
      return;
    }

    if (msg.kind === 'event' && listeners.has(msg.method)) {
      for (const fn of listeners.get(msg.method)) {
        try {
          fn(msg.payload);
        } catch (err) {
          console.error('[triad]', err);
        }
      }
    }
  };

  function setInto(selector, value) {
    if (!selector) return;
    const el = document.querySelector(selector);
    if (el) {
      // Never insert bridge results as HTML.
      if (value === null || value === undefined) {
        el.textContent = '';
      } else if (typeof value === 'object') {
        el.textContent = JSON.stringify(value, null, 2);
      } else {
        el.textContent = String(value);
      }
    }
  }

  document.addEventListener('click', function (ev) {
    const btn = ev.target && ev.target.closest ? ev.target.closest('[data-call]') : null;
    if (!btn || btn.tagName === 'FORM') return;
    ev.preventDefault();

    const method = btn.getAttribute('data-call');
    const into = btn.getAttribute('data-into');
    let args = {};
    const rawArgs = btn.getAttribute('data-args');
    if (rawArgs) {
      try {
        args = JSON.parse(rawArgs);
      } catch (e) {
        setInto(into, 'Invalid JSON in data-args');
        return;
      }
    }

    invoke(method, args)
      .then((res) => setInto(into, res))
      .catch((err) => setInto(into, 'Error: ' + err.message));
  });

  document.addEventListener('submit', function (ev) {
    const form = ev.target;
    if (!form || !form.hasAttribute || !form.hasAttribute('data-call')) return;
    ev.preventDefault();

    const method = form.getAttribute('data-call');
    const into = form.getAttribute('data-into');
    const args = {};
    const fd = new FormData(form);
    for (const [k, v] of fd.entries()) {
      args[k] = v;
    }

    invoke(method, args)
      .then((res) => setInto(into, res))
      .catch((err) => setInto(into, 'Error: ' + err.message));
  });

  window.triad = { invoke, on };
})();
