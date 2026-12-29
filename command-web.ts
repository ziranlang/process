/** The embedding page owns these variables. URL arguments are separate. */
type CommandWindow = Window & { ziranCommandEnvironment?: Record<string, string> };

type CommandFiles = {
  FS: {
    mkdirTree(path: string): void;
    mount(type: unknown, options: object, path: string): void;
    unmount(path: string): void;
    cwd(): string;
    chdir(path: string): void;
    syncfs(populate: boolean, complete: (error?: unknown) => void): void;
  };
  IDBFS: unknown;
};

/* Each page has a working directory. Serialise load, command and commit so
   two tabs cannot claim the same card from stale directory snapshots. */
async function inDirectory(
  files: CommandFiles,
  key: string,
  start: () => Promise<void>
) {
  const { FS, IDBFS } = files;
  function sync(populate: boolean) {
    return new Promise<void>((resolve, reject) => {
      FS.syncfs(populate, (error) => (error ? reject(error) : resolve()));
    });
  }
  await navigator.locks.request(key, async () => {
    const previous = FS.cwd();
    FS.mkdirTree(key);
    FS.mount(IDBFS, {}, key);
    try {
      await sync(true);
      FS.chdir(key);
      await start();
      await sync(false);
    } finally {
      FS.chdir(previous);
      FS.unmount(key);
    }
  });
}

export function prepare() {
  const url = new URL(window.location.href);
  const words = [url.pathname, ...url.searchParams.getAll("arg")];
  const environment = new Map(
    Object.entries((window as CommandWindow).ziranCommandEnvironment ?? {})
  );
  let view: HTMLPreElement | undefined;
  let result: { status: number; output: string } | undefined;
  let exitCode: number | undefined;
  let disposed = false;
  let directory: string | undefined;
  return {
    async run(start: () => Promise<void>, files?: CommandFiles) {
      if (files) {
        await inDirectory(
          files,
          "/ziran-command/" + encodeURIComponent(url.pathname),
          async () => {
            directory = files.FS.cwd();
            try {
              await start();
            } finally {
              directory = undefined;
            }
          }
        );
      } else {
        await start();
      }
      if (!result && exitCode !== undefined) {
        result = { status: exitCode, output: "" };
      }
      if (result && !disposed) {
        view = document.createElement("pre");
        view.dataset.ziranExit = String(result.status);
        view.textContent = result.output;
        document.body.appendChild(view);
      }
    },
    callValue(request: unknown) {
      if (request === null) {
        return words.slice();
      }
      if (typeof request === "string") {
        return environment.get(request) ?? null;
      }
      if (typeof request === "object" && "fact" in request) {
        switch (request.fact) {
          case "cwd":
            return directory ?? null;
          case "hostname":
            return url.hostname;
          case "homedir":
            return environment.get("HOME") ?? null;
          case "environment":
            return Object.fromEntries(environment);
          default:
            return null;
        }
      }
      if (typeof request === "object" && "child" in request) {
        return [38]; // ENOSYS. Browsers have no OS child process service.
      }
      if (typeof request === "object" && "file" in request) {
        throw Error("File access requires a command-line host");
      }
      if (
        typeof request === "object" &&
        "exitCode" in request &&
        typeof request.exitCode === "number" &&
        Number.isInteger(request.exitCode) &&
        request.exitCode >= 0 &&
        request.exitCode <= 255
      ) {
        exitCode = request.exitCode;
        return undefined;
      }
      if (
        typeof request !== "object" ||
        !("status" in request) ||
        !("output" in request) ||
        typeof request.status !== "number" ||
        !Number.isInteger(request.status) ||
        request.status < 0 ||
        request.status > 255 ||
        typeof request.output !== "string"
      ) {
        throw Error("invalid command result");
      }
      result = { status: request.status, output: request.output };
      return undefined;
    },
    dispose() {
      disposed = true;
      view?.remove();
    }
  };
}
