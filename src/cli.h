/* Telescopium — línea de comandos, sin ventana.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_CLI_H
#define TS_CLI_H
int ts_cli_wants(int argc, char **argv);   /* 1 si hay una orden sin ventana (--sim, --list, --help…) */
int ts_cli_run(int argc, char **argv);
#endif
