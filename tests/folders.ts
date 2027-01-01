import { print } from "ziran";
import { copy, resolve, walk } from "../folders.c";
import { lstatSync, mkdirSync, readFileSync, writeFileSync } from "../fs";
import { argv } from "../command";

/* Run with an empty folder that has a link to ".." named "up". */
export function main() {
  const root = argv()[argv().length - 1];
  const equal = (actual: unknown, expected: unknown, what: string) => {
    const [a, b] = [JSON.stringify(actual), JSON.stringify(expected)];
    if (a !== b) {
      throw new Error(`${what}: ${a}, not ${b}`);
    }
  };
  const fails = (action: () => void, text: string) => {
    let message = "";
    try {
      action();
    } catch (error) {
      message = (error as Error).message ?? String(error);
    }
    if (!message.includes(text)) {
      throw new Error(`"${text}" expected, not "${message}"`);
    }
  };
  const names = (folder: string, options?: object) =>
    walk(folder, options).entries.map(
      ({ path, folder: inside }) => path.slice(folder.length + 1) + (inside ? "/" : "")
    );

  mkdirSync(`${root}/a/.hidden/deep`, { recursive: true });
  mkdirSync(`${root}/b`);
  writeFileSync(`${root}/a/é 😀`, "text");
  writeFileSync(`${root}/c`, "", { mode: 0o750 });
  const all = ["a/", "b/", "c", "a/.hidden/", "a/é 😀", "a/.hidden/deep/"];
  equal(names(root), all, "walk");
  equal(walk(root).truncated, false, "complete");
  equal(names(root, { depth: 0 }), all.slice(0, 3), "depth");
  equal(names(root, { skipHidden: true }), all.slice(0, 5), "hidden");
  equal(walk(root, { entries: 2 }).truncated, true, "entries");
  equal(
    walk(root, { folders: 1 }),
    { ...walk(root, { depth: 0 }), truncated: true },
    "folders"
  );
  equal(
    names(root, { depth: 0, followLinks: true }),
    ["a/", "b/", "c", "up/"],
    "links"
  );
  fails(() => walk(`${root}/none`), "No such file");
  fails(() => walk(root, { depth: -1 }), "depth is a whole number");

  copy(`${root}/c`, `${root}/d`);
  equal(
    lstatSync(`${root}/d`).mode & 0o777,
    lstatSync(`${root}/c`).mode & 0o777,
    "mode"
  );
  fails(() => copy(`${root}/d`, `${root}/b/../d`), "a file to itself");
  fails(() => copy(`${root}/a`, `${root}/e`), "needs recursive");
  fails(() => copy(`${root}/a`, `${root}/a/b/c`, { recursive: true }), "into itself");
  copy(`${root}/a`, `${root}/new/er`, { recursive: true });
  equal(names(`${root}/new/er`), names(`${root}/a`), "copied names");
  equal(readFileSync(`${root}/new/er/é 😀`, "utf8"), "text", "copied text");
  copy(`${root}/up`, `${root}/up2`);
  equal(lstatSync(`${root}/up2`).isSymbolicLink(), true, "link");

  equal(resolve(`${root}/b/../none/./x`), `${resolve(root)}/none/x`, "resolve");
  equal(resolve("none/x"), `${resolve(".")}/none/x`, "relative");
  fails(() => resolve(`${root}/none/../x`), "No such file");
  print("PASS folders");
}
