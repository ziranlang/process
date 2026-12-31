export declare function zx_path_basename(path: string): string;

export declare function zx_path_dirname(path: string): string;

export declare function zx_path_extname(path: string): string;

export declare function zx_path_joiner(): (...paths: string[]) => string;

export declare function zx_path_lexical(from: string, to: string): string;

export declare function zx_path_relative(from: string, to: string): string;

export declare function zx_path_resolver(): (...paths: string[]) => string;
