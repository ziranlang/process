import { zx_os_homedir, zx_os_hostname } from "./os.c";

export const homedir = zx_os_homedir as () => string;
export const hostname = zx_os_hostname as () => string;
