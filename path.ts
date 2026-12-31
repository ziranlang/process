import {
  zx_path_basename,
  zx_path_dirname,
  zx_path_extname,
  zx_path_joiner,
  zx_path_lexical,
  zx_path_relative,
  zx_path_resolver
} from "./path.c";

export const basename = zx_path_basename as (path: string) => string;
export const dirname = zx_path_dirname as (path: string) => string;
export const extname = zx_path_extname as (path: string) => string;
export const join = zx_path_joiner() as (...paths: string[]) => string;
export const relative = zx_path_relative as (from: string, to: string) => string;
export const relativeLexical = zx_path_lexical as (from: string, to: string) => string;
export const resolve = zx_path_resolver() as (...paths: string[]) => string;
