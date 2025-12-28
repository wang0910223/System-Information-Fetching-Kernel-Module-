
STUDENT_ID := 314551092

# source file name 
SRC_NAME := kfetch_mod_$(STUDENT_ID)

# target module name: kfetch_mod_<student id>
MODULE_NAME := kfetch_mod_$(STUDENT_ID)

# kernel code directory
KDIR ?= $(PWD)/linux-v6.8-devkit

# cross compmile and architecture
ARCH ?= riscv
CROSS_COMPILE ?= riscv64-linux-gnu-

# obj-m: we wnt to compile a module
obj-m := $(MODULE_NAME).o

# 語法：<target_module>-objs := <source_file>.o
#$(MODULE_NAME)-objs := $(SRC_NAME).o



all:
	$(MAKE) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) clean
