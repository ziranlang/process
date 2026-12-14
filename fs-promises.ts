import { zx_fs_promises } from "./fs.c";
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

export interface FileHandle {
  readonly fd: number;
  stat(): Promise<Stats>;
  read<T extends Uint8Array>(
    buffer: T,
    offset?: number,
    length?: number,
    position?: number | null
  ): Promise<{ bytesRead: number; buffer: T }>;
  close(): Promise<void>;
}

interface Promises {
  open(path: string, flags?: string | number, mode?: number): Promise<FileHandle>;
  readFile: {
    (path: string): Promise<Buffer>;
    (path: string, encoding: BufferEncoding): Promise<string>;
    (path: string, options: ReadOptions): Promise<string>;
  };
  writeFile(
    path: string,
    data: Data,
    options?: BufferEncoding | WriteOptions
  ): Promise<void>;
  appendFile(
    path: string,
    data: Data,
    options?: BufferEncoding | WriteOptions
  ): Promise<void>;
  rename(oldPath: string, newPath: string): Promise<void>;
  unlink(path: string): Promise<void>;
  rm(path: string, options?: RemoveOptions): Promise<void>;
  mkdir(path: string, options?: number | MakeOptions): Promise<string | undefined>;
  stat(path: string): Promise<Stats>;
  lstat(path: string): Promise<Stats>;
  readdir: {
    (path: string): Promise<string[]>;
    (path: string, options: { withFileTypes: true }): Promise<Dirent[]>;
  };
  chmod(path: string, mode: number): Promise<void>;
  access(path: string, mode?: number): Promise<void>;
}

const promises = zx_fs_promises() as Promises;

export const open = promises.open;
export const readFile = promises.readFile;
export const writeFile = promises.writeFile;
export const appendFile = promises.appendFile;
export const rename = promises.rename;
export const unlink = promises.unlink;
export const rm = promises.rm;
export const mkdir = promises.mkdir;
export const stat = promises.stat;
export const lstat = promises.lstat;
export const readdir = promises.readdir;
export const chmod = promises.chmod;
export const access = promises.access;
