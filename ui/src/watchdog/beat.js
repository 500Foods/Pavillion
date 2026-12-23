let timer = 0;
let lastOp = "";

export function noteWatchdogOp(name) {
  lastOp = typeof name === "string" ? name.slice(0, 64) : "";
}

export function lastWatchdogOp() {
  return lastOp;
}

export function startWatchdogBeat(api) {
  stopWatchdogBeat();
  const send = () => {
    const args = lastOp ? { op: lastOp } : {};
    api.watchdog.beat(args).catch(() => {});
  };
  send();
  timer = window.setInterval(send, 1000);
}

export function stopWatchdogBeat() {
  if (timer) {
    window.clearInterval(timer);
    timer = 0;
  }
}
