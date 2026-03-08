# MyFS - 简单加密Linux文件系统

一个支持加密功能的Linux内核文件系统模块实现。

功能特性

**VFS接口完整实现**: open/read/write/close/mmap/fsync等
**I节点管理**: 创建、删除、查询、位图分配
**双存储模式**: 支持内存和块设备两种存储方式
**数据加密**: 内置XOR加密，可选AES加密扩展
**完整目录操作**: mkdir/rmdir/rename/lookup

文件结构

```
file-system/
├── myfs.h           # 头文件：数据结构和宏定义
├── myfs_main.c      # 主模块：注册、超级块操作
├── myfs_inode.c     # I节点管理
├── myfs_file.c      # 文件操作VFS接口
├── myfs_dir.c       # 目录操作
├── myfs_crypto.c    # 加密解密模块
├── mkfs.myfs.c      # 格式化工具
├── Makefile         # 编译脚本
├── test_myfs.sh     # 功能测试脚本
├── benchmark.sh     # 性能测试脚本
└── README.md        # 本文档
```

物理结构布局

```
块0:    超级块 (Super Block)
块1:    I节点位图 (Inode Bitmap)
块2-63: I节点表 (Inode Table)
块64+:  数据区 (Data Blocks)
```

编译安装

环境要求
- Linux内核 5.1 或更高版本
- 内核头文件 (`linux-headers-$(uname -r)`)
- GCC编译器
- Make工具

编译步骤

```bash
# 安装依赖 (Ubuntu/Debian)
sudo apt-get install build-essential linux-headers-$(uname -r)

# 编译内核模块
make

# 编译格式化工具
gcc -o mkfs.myfs mkfs.myfs.c
```

使用方法

1. 加载模块

```bash
sudo insmod myfs.ko
```

2. 内存模式挂载

```bash
sudo mkdir -p /mnt/myfs
sudo mount -t myfs -o memory none /mnt/myfs
```

3. 块设备模式挂载

```bash
# 创建测试镜像文件
dd if=/dev/zero of=/tmp/myfs.img bs=1M count=16

# 格式化
sudo ./mkfs.myfs /tmp/myfs.img

# 关联loop设备
sudo losetup /dev/loop0 /tmp/myfs.img

# 挂载
sudo mount -t myfs /dev/loop0 /mnt/myfs
```

4. 基本文件操作

```bash
# 创建文件
echo "Hello MyFS" > /mnt/myfs/test.txt

# 读取文件
cat /mnt/myfs/test.txt

# 创建目录
mkdir /mnt/myfs/subdir

# 列出目录
ls -la /mnt/myfs/
```

5. 卸载

```bash
sudo umount /mnt/myfs
sudo rmmod myfs
```

挂载选项

| 选项 | 说明 |
|------|------|
| `memory` | 使用内存作为存储（默认16MB） |
| `encrypt` | 启用加密功能 |

示例：
```bash
sudo mount -t myfs -o memory,encrypt none /mnt/myfs
```

测试

功能测试

```bash
chmod +x test_myfs.sh
./test_myfs.sh
```

性能测试

```bash
chmod +x benchmark.sh
./benchmark.sh
```

性能指标

性能测试包含以下指标：

| 测试项 | 说明 |
|--------|------|
| 顺序写入 | 不同大小文件的写入速度 (MB/s) |
| 顺序读取 | 不同大小文件的读取速度 (MB/s) |
| I节点创建 | 批量创建文件的速率 (个/秒) |
| I节点查询 | stat操作的平均延迟 (微秒) |
| I节点删除 | 批量删除文件的速率 (个/秒) |
| 随机IO | IOPS和平均延迟 |
| 目录操作 | mkdir/rmdir/ls性能 |

加密说明

默认XOR加密
- 简单高效，适用于演示
- 密钥在`myfs.h`中定义 (`MYFS_ENCRYPT_KEY`)

AES加密（可选）
在编译时启用：
```bash
make EXTRA_CFLAGS="-DCONFIG_MYFS_USE_AES"
```

需要内核配置支持：
- `CONFIG_CRYPTO`
- `CONFIG_CRYPTO_AES`

API参考

VFS文件操作
- `myfs_file_read_iter()` - 文件读取
- `myfs_file_write_iter()` - 文件写入
- `myfs_file_mmap()` - 内存映射
- `myfs_file_fsync()` - 同步到存储

VFS目录操作
- `myfs_lookup()` - 查找文件
- `myfs_create()` - 创建文件
- `myfs_mkdir()` - 创建目录
- `myfs_unlink()` - 删除文件
- `myfs_rmdir()` - 删除目录
- `myfs_rename()` - 重命名

I节点操作
- `myfs_new_inode()` - 分配新i节点
- `myfs_iget()` - 获取i节点
- `myfs_write_inode()` - 写回i节点
- `myfs_evict_inode()` - 释放i节点

调试

查看内核日志：
```bash
dmesg | grep myfs
# 或
make log
```

限制

- 最大文件大小：16MB（可调整）
- 最大i节点数：1024（可调整）
- 文件名长度：255字节
- 仅支持直接块寻址（15个块）
