#
# Makefile for the Novatek NT36xxx touchscreen driver.
#
# R327: single self-contained module. The downstream lct_* helpers used to be
# separate modules in touchscreen/; they are compiled into this one so that the
# ramdisk only has to insmod a single file and modpost has no cross-module
# symbol to resolve.
#

obj-$(CONFIG_TOUCHSCREEN_NT36xxx) += nvt_nt36xxx.o

nvt_nt36xxx-y := nt36xxx.o nt36xxx_fw_update.o nt36xxx_ext_proc.o nt36xxx_mp_ctrlram.o
nvt_nt36xxx-y += lct_tp_info.o lct_tp_work.o lct_tp_gesture.o lct_tp_grip_area.o
# lct_ctp_selftest.c still owns module_init/module_exit, so it stays a separate
# module and must be insmod'ed before this one.

