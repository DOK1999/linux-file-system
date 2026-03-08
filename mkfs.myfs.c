/*
 * mkfs.myfs.c - MyFS文件系统格式化工具
 * 用于在块设备上创建MyFS文件系统
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include <stdint.h>
#include <time.h>

#define MYFS_MAGIC          0x4D594653
#define MYFS_BLOCK_SIZE     4096
#define MYFS_MAX_INODES     1024
#define MYFS_NAME_LEN       255

/* 超级块结构 */
struct myfs_super_block {
    uint32_t magic;
    uint32_t block_size;
    uint32_t max_inodes;
    uint32_t free_inodes;
    uint32_t free_blocks;
    uint32_t root_inode;
    uint8_t  reserved[4072];  /* 填充到4096字节 */
};

/* i节点结构 */
struct myfs_inode {
    uint32_t i_mode;
    uint32_t i_uid;
    uint32_t i_gid;
    uint32_t i_size;
    uint32_t i_atime;
    uint32_t i_mtime;
    uint32_t i_ctime;
    uint32_t i_blocks;
    uint32_t i_block[15];
    uint32_t i_encrypted;
};

void usage(const char *prog)
{
    fprintf(stderr, "用法: %s <设备>\n", prog);
    fprintf(stderr, "示例: %s /dev/sdb1\n", prog);
    fprintf(stderr, "\n选项:\n");
    fprintf(stderr, "  -L <标签>  设置卷标\n");
    fprintf(stderr, "  -i <数量>  设置最大i节点数(默认1024)\n");
    exit(1);
}

int main(int argc, char *argv[])
{
    const char *device = NULL;
    const char *label = "myfs";
    int max_inodes = MYFS_MAX_INODES;
    int fd;
    int opt;
    struct stat st;
    off_t device_size;
    struct myfs_super_block sb;
    struct myfs_inode root_inode;
    char *block_buf;
    
    /* 解析参数 */
    while ((opt = getopt(argc, argv, "L:i:h")) != -1) {
        switch (opt) {
        case 'L':
            label = optarg;
            break;
        case 'i':
            max_inodes = atoi(optarg);
            if (max_inodes < 16 || max_inodes > 65536) {
                fprintf(stderr, "错误: i节点数必须在16-65536之间\n");
                exit(1);
            }
            break;
        case 'h':
        default:
            usage(argv[0]);
        }
    }
    
    if (optind >= argc)
        usage(argv[0]);
    
    device = argv[optind];
    
    /* 打开设备 */
    fd = open(device, O_RDWR);
    if (fd < 0) {
        perror("无法打开设备");
        exit(1);
    }
    
    /* 获取设备大小 */
    if (fstat(fd, &st) < 0) {
        perror("无法获取设备信息");
        close(fd);
        exit(1);
    }
    
    if (S_ISBLK(st.st_mode)) {
        /* 块设备 */
        if (ioctl(fd, BLKGETSIZE64, &device_size) < 0) {
            perror("无法获取设备大小");
            close(fd);
            exit(1);
        }
    } else if (S_ISREG(st.st_mode)) {
        /* 普通文件 */
        device_size = st.st_size;
    } else {
        fprintf(stderr, "错误: %s 不是有效的块设备或文件\n", device);
        close(fd);
        exit(1);
    }
    
    printf("设备: %s\n", device);
    printf("大小: %lld 字节 (%.2f MB)\n", 
           (long long)device_size, device_size / 1024.0 / 1024.0);
    printf("块大小: %d 字节\n", MYFS_BLOCK_SIZE);
    printf("最大i节点: %d\n", max_inodes);
    
    /* 确认 */
    printf("\n警告: 这将清除 %s 上的所有数据!\n", device);
    printf("继续? (y/N) ");
    fflush(stdout);
    
    char confirm;
    if (scanf(" %c", &confirm) != 1 || (confirm != 'y' && confirm != 'Y')) {
        printf("已取消\n");
        close(fd);
        exit(0);
    }
    
    /* 分配块缓冲区 */
    block_buf = calloc(1, MYFS_BLOCK_SIZE);
    if (!block_buf) {
        perror("内存分配失败");
        close(fd);
        exit(1);
    }
    
    /* 初始化超级块 (块0) */
    memset(&sb, 0, sizeof(sb));
    sb.magic = MYFS_MAGIC;
    sb.block_size = MYFS_BLOCK_SIZE;
    sb.max_inodes = max_inodes;
    sb.free_inodes = max_inodes - 1;  /* 根目录占用一个 */
    sb.free_blocks = (device_size / MYFS_BLOCK_SIZE) - 64 - max_inodes * 2;
    sb.root_inode = 1;
    
    memcpy(block_buf, &sb, sizeof(sb));
    if (write(fd, block_buf, MYFS_BLOCK_SIZE) != MYFS_BLOCK_SIZE) {
        perror("写入超级块失败");
        free(block_buf);
        close(fd);
        exit(1);
    }
    printf("写入超级块...\n");
    
    /* 初始化i节点位图 (块1) */
    memset(block_buf, 0, MYFS_BLOCK_SIZE);
    block_buf[0] = 0x03;  /* 标记i节点0和1已使用 */
    if (write(fd, block_buf, MYFS_BLOCK_SIZE) != MYFS_BLOCK_SIZE) {
        perror("写入i节点位图失败");
        free(block_buf);
        close(fd);
        exit(1);
    }
    printf("写入i节点位图...\n");
    
    /* 初始化根目录i节点 (块2开始) */
    memset(block_buf, 0, MYFS_BLOCK_SIZE);
    memset(&root_inode, 0, sizeof(root_inode));
    root_inode.i_mode = 0040755;  /* 目录 + rwxr-xr-x */
    root_inode.i_uid = getuid();
    root_inode.i_gid = getgid();
    root_inode.i_size = MYFS_BLOCK_SIZE;
    root_inode.i_atime = root_inode.i_mtime = root_inode.i_ctime = time(NULL);
    root_inode.i_blocks = 1;
    root_inode.i_block[0] = MYFS_BLOCK_SIZE * (64 + 16);  /* 根目录数据块 */
    
    /* 跳过i节点0，写入i节点1（根目录） */
    lseek(fd, MYFS_BLOCK_SIZE * 2 + sizeof(struct myfs_inode), SEEK_SET);
    memcpy(block_buf, &root_inode, sizeof(root_inode));
    if (write(fd, block_buf, sizeof(root_inode)) != sizeof(root_inode)) {
        perror("写入根i节点失败");
        free(block_buf);
        close(fd);
        exit(1);
    }
    printf("写入根目录i节点...\n");
    
    /* 同步 */
    fsync(fd);
    
    printf("\n格式化完成!\n");
    printf("可以使用以下命令挂载:\n");
    printf("  mount -t myfs %s /mnt/myfs\n", device);
    
    free(block_buf);
    close(fd);
    return 0;
}
