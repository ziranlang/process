export declare function zx_command_argv(): string[];

export declare function zx_command_env(name: string): string | null;

export declare function zx_command_finish(result: {
  status: number;
  output: string;
}): void;
