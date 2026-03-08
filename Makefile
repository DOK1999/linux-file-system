# MyFS 内核模块 Makefile

obj-m := myfs.o
myfs-objs := myfs_main.o myfs_inode.o myfs_file.o myfs_dir.o myfs_crypto.o

# 内核源码路径（根据实际情况修改）
KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

# 默认目标
all: modules

# 编译内核模块
modules:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

# 清理
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f *.o *.ko *.mod.c *.mod *.order *.symvers

# 安装模块
install:
	sudo insmod myfs.ko

# 卸载模块
uninstall:
	sudo rmmod myfs

# 创建挂载点并挂载（内存模式）
mount-mem:
	sudo mkdir -p /mnt/myfs
	sudo mount -t myfs -o memory none /mnt/myfs

# 创建挂载点并挂载（块设备模式）
mount-dev:
	@if [ -z "$(DEV)" ]; then \
		echo "Usage: make mount-dev DEV=/dev/sdX"; \
		exit 1; \
	fi
	sudo mkdir -p /mnt/myfs
	sudo mount -t myfs $(DEV) /mnt/myfs

# 卸载文件系统
umount:
	sudo umount /mnt/myfs

# 格式化块设备
mkfs:
	@if [ -z "$(DEV)" ]; then \
		echo "Usage: make mkfs DEV=/dev/sdX"; \
		exit 1; \
	fi
	sudo ./mkfs.myfs $(DEV)

# 查看内核日志
log:
	dmesg | tail -20

# 运行测试
test:
	./test_myfs.sh

# 性能测试
bench:
	./benchmark.sh

.PHONY: all modules clean install uninstall mount-mem mount-dev umount mkfs log test bench
