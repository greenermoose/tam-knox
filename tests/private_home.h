/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A private HOME and XDG tree for window tests so settings and user key
 * files do not leak in or out. */
#ifndef KNOX_PRIVATE_HOME_H
#define KNOX_PRIVATE_HOME_H

#include <stdio.h>
#include <stdlib.h>
#include <tam.h>

static char private_home_dir[] = "/tmp/tam-knox-home-XXXXXX";

static void private_home_remove(void)
{
    const char *const argv[] = { "rm", "-rf", "--", private_home_dir, NULL };
    tam_exec_result_t res = tam_exec(argv, 5000);
    tam_exec_result_free(&res);
}

static void private_home(void)
{
    static const char *const unset[] = {
        "TAMLINUX_ACTIONS_FILE", "TAM_KNOX_KEYMAP", "TAM_UI",
        "WAYLAND_DISPLAY", "DISPLAY"
    };
    if (mkdtemp(private_home_dir) == NULL) {
        perror("mkdtemp");
        exit(2);
    }
    setenv("HOME", private_home_dir, 1);
    setenv("XDG_CONFIG_HOME", private_home_dir, 1);
    setenv("XDG_STATE_HOME", private_home_dir, 1);
    for (size_t i = 0; i < sizeof(unset) / sizeof(unset[0]); i++)
        unsetenv(unset[i]);
    atexit(private_home_remove);
}

#endif /* KNOX_PRIVATE_HOME_H */
