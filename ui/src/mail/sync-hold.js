/* Hold a mailbox-tree or message-list refresh while any account is syncing.
   When every account in that update is idle, wait 200 ms and run once. */

export const MAIL_REFRESH_MS = 200;

export function createSyncHold(api) {
  const syncing = new Set();
  let timer = 0;
  let pending = null;
  let stopListen = () => {};

  function clearTimer() {
    if (timer) {
      clearTimeout(timer);
      timer = 0;
    }
  }

  function schedule() {
    if (syncing.size > 0 || pending === null || timer) {
      return;
    }
    timer = setTimeout(() => {
      timer = 0;
      if (syncing.size > 0) {
        return;
      }
      const run = pending;
      pending = null;
      if (typeof run === "function") {
        run();
      }
    }, MAIL_REFRESH_MS);
  }

  if (api && typeof api.on === "function") {
    stopListen = api.on("sync.state", (payload) => {
      const id = payload && typeof payload.accountId === "string" ? payload.accountId : "";
      if (!id) {
        return;
      }
      if (payload.state === "syncing") {
        syncing.add(id);
        clearTimer();
        return;
      }
      syncing.delete(id);
      schedule();
    });
  }

  return {
    request(fn) {
      if (typeof fn !== "function") {
        return;
      }
      if (syncing.size > 0 || timer) {
        pending = fn;
        if (syncing.size === 0) {
          schedule();
        }
        return;
      }
      fn();
    },
    stop() {
      clearTimer();
      pending = null;
      stopListen();
    },
  };
}
