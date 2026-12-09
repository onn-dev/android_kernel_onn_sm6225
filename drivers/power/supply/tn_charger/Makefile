# SPDX-License-Identifier: GPL-2.0
subdir-ccflags-$(CONFIG_POWER_SUPPLY_DEBUG) := -DDEBUG

# TN factory set start
$(warning makefile__TARGET_BUILD_MINI_VERSION = ${TARGET_BUILD_MINI_VERSION})
ifeq ($(strip $(TARGET_BUILD_MINI_VERSION)),true)
ccflags-y += -DTARGET_BUILD_MINI_VERSION
endif

$(warning makefile__TINNO_BUILD_GCF = ${TINNO_BUILD_GCF})
ifeq ($(strip $(TINNO_BUILD_GCF)),true)
ccflags-y += -DTINNO_BUILD_GCF
endif

obj-$(CONFIG_TINNO_CHARGER) += tn_charger_framework.o charger_class.o adapter_class.o tn_charger_algorithm_class.o 
tn_charger_framework-objs := tn_charger.o tn_charger_intf.o tn_basic_charger.o
obj-$(CONFIG_TINNO_CW221X_FG) += cw221X_fuel_gauge.o
obj-$(CONFIG_CHARGER_SC8960X)	+= sc8960x_charger.o
obj-$(CONFIG_CHARGER_SGM41515D)	+= sgm41542.o
