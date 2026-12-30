/* SPDX-License-Identifier: GPL-3.0-only */
#include "s5_plugin_abi.h"
#include <stddef.h>
#include <stdio.h>
_Static_assert(offsetof(S5NetShmHdr,ap_state)==276,"ARM fixture AP state offset");
int main(void){puts("PASS SDK v2 AP state offset");return 0;}
