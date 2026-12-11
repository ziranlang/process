import { zx_command_argv, zx_command_env, zx_command_finish } from "./command.c";

/** All argument words, including the executable or page path. */
export const argv = zx_command_argv as () => string[];

/** Read one environment variable. Empty and absent values return null. */
export const env = zx_command_env as (name: string) => string | null;

/** Publish the final result as the last operation of a command entry. */
export const finish = zx_command_finish as (result: {
  status: number;
  output: string;
}) => void;
