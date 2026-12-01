RK3399_DEVICES :=
RK3588_DEVICES :=
RK3568_DEVICES :=
RK3528_DEVICES :=
RK3518_DEVICES :=
RK3539_DEVICES :=

RK3399_DEVICES += pinebook
DTB_pinebook := build/src/devices/pinebook.dtb
STARTUP_pinebook := src/devices/pinebook.c

RK3588_DEVICES += genbook
DTB_genbook := build/src/devices/genbook.dtb
STARTUP_genbook := src/devices/genbook.c

#RK3588_DEVICES += opi5
#DTB_opi5 := build/src/devices/opi5-generated.dtb
#STARTUP_genbook := src/devices/oip5-generated.c
