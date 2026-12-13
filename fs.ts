import { zx_fs_sync } from "./fs.c";
import type {
  Buffer,
  BufferEncoding,
  Data,
  Dirent,
  MakeOptions,
  ReadOptions,
  RemoveOptions,
  Stats,
  WriteOptions
} from "./fs-types";

export type { Dirent, Stats };

interface Sync {
  readFileSync: {
    (path: string): Buffer;
    (path: string, encoding: BufferEncoding): string;
    (path: string, options: ReadOptions): string;
  };
  writeFileSync(
    path: string,
    data: Data,
    options?: BufferEncoding | WriteOptions
  ): void;
  appendFileSync(
    path: string,
    data: Data,
    options?: BufferEncoding | WriteOptions
  ): void;
  renameSync(oldPath: string, newPath: string): void;
  unlinkSync(path: string): void;
  rmSync(path: string, options?: RemoveOptions): void;
  mkdirSync(path: string, options?: number | MakeOptions): string | undefined;
  statSync(path: string): Stats;
  lstatSync(path: string): Stats;
  readdirSync: {
    (path: string): string[];
    (path: string, options: { withFileTypes: true }): Dirent[];
  };
  chmodSync(path: string, mode: number): void;
  accessSync(path: string, mode?: number): void;
  existsSync(path: string): boolean;
}

const sync = zx_fs_sync() as Sync;

export const readFileSync = sync.readFileSync;
export const writeFileSync = sync.writeFileSync;
export const appendFileSync = sync.appendFileSync;
export const renameSync = sync.renameSync;
export const unlinkSync = sync.unlinkSync;
export const rmSync = sync.rmSync;
export const mkdirSync = sync.mkdirSync;
export const statSync = sync.statSync;
export const lstatSync = sync.lstatSync;
export const readdirSync = sync.readdirSync;
export const chmodSync = sync.chmodSync;
export const accessSync = sync.accessSync;
export const existsSync = sync.existsSync;
