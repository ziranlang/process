import { schedule } from "../schedule.c";

export function main() {
  const cancel = schedule(() => { throw new Error("cancelled"); }, 60000);
  cancel();
  cancel();
  let called = false;
  const stop = schedule(() => {
    called = true;
    stop();
    console.log("first");
  }, 0);
  schedule(() => {
    if (!called) throw new Error("wrong order");
    console.log("second");
  }, 1);
  if (called) throw new Error("synchronous");
}
