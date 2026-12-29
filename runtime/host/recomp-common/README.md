# recomp-common (menu only)

The in-game menu shared by the recomp ports, copied unchanged from cps2recomp 2.4.0's `recomp-common/`
(recomp-common commit 4c08ee3671718a9657a04269756bb75e494e9d12): `menu.cpp`, `menu.h`, `menu_look.h`, `text.h`,
`i18n.h`, `i18n_es.h`, `i18n_pt_br.h`. Do not edit them here; take a newer copy from upstream instead.

`../rh_menu.cpp` is the runner's side: the Display, Graphics, Audio, States, Cheats and Controls (Hotkeys) pages, and the port's own (DIP switches, board options) from its `*_runner.c`,
built from the runner's settings (`rh_config.h`).

License: GPL-3.0-only (Copyright (C) 2026 Tommy McLeroy), https://github.com/tmcleroy/recomp-common

**Local change (2026-12-20, shared by the recomp runners):** `menu.h` adds `MenuColors` (with `barHeight`, 2026-12-22) and `Menu::SetColors`, and
`menu.cpp`'s non-tabbed `Menu::Draw` draws in those colours and in the `SetFont` font where one is set (marked "local
change"). The defaults are upstream's, and `rh_menu.cpp` keeps them. Carry the change over when taking a newer copy.

**Local change (2026-12-29, shared by the recomp runners):** `MenuPage` has `after`: the page's row comes right under that feature of its
parent's page (Shader settings under Shader) instead of before all of the features.
