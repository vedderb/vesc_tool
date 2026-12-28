lispBM/ has the parts of https://github.com/vedderb/lispBM that the Virtual VESC builds, commit 131c890 (2026-12-27).
express/lbm_color_extensions.c from https://github.com/vedderb/vesc_express, commit c3b6096 (2026-12-19).

Run update.sh to update them, and then dashsim/guest/build.sh for the simulated displays. vl_node.c is the Virtual VESC runtime, compiled once per simulated device.
