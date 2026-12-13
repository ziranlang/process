import type { Buffer, BufferEncoding } from "../bytes/buffer";

export interface Stats {
  dev: number;
  ino: number;
  mode: number;
  nlink: number;
  uid: number;
  gid: number;
  size: number;
  blksize: number;
  blocks: number;
  atimeMs: number;
  mtimeMs: number;
  ctimeMs: number;
  isFile(): boolean;
  isDirectory(): boolean;
  isSymbolicLink(): boolean;
}

export interface Dirent {
  name: string;
  isFile(): boolean;
  isDirectory(): boolean;
  isSymbolicLink(): boolean;
}

export interface ReadOptions {
  encoding: BufferEncoding;
  flag?: string;
}

export interface WriteOptions {
  encoding?: BufferEncoding;
  mode?: number;
  flag?: string;
}

export interface MakeOptions {
  recursive?: boolean;
  mode?: number;
}

export interface RemoveOptions {
  force?: boolean;
  recursive?: boolean;
}

export type Data = string | Uint8Array;

export type { Buffer, BufferEncoding };
