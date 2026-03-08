/*
 * myfs.h - 简单加密文件系统头文件
 */
#ifndef _MYFS_H
#define _MYFS_H

#include <linux/fs.h>
#include <linux/types.h>

#define MYFS_MAGIC          0x4D594653  /* "MYFS" */
#define MYFS_BLOCK_SIZE     4096
#define MYFS_MAX_FILESIZE   (1024 * 1024 * 16)  /* 16MB */
#define MYFS_NAME_LEN       255
#define MYFS_ROOT_INO       1
#define MYFS_MAX_INODES     1024
#define MYFS_ENCRYPT_KEY    0xAB  /* 简单XOR加密密钥 */

/* 磁盘上的超级块结构 */
struct myfs_super_block {
    __le32 magic;
    __le32 block_size;
    __le32 max_inodes;
    __le32 free_inodes;
    __le32 free_blocks;
    __le32 root_inode;
};

/* 磁盘上的i节点结构 */
struct myfs_inode {
    __le32 i_mode;
    __le32 i_uid;
    __le32 i_gid;
    __le32 i_size;
    __le32 i_atime;
    __le32 i_mtime;
    __le32 i_ctime;
    __le32 i_blocks;
    __le32 i_block[15];    /* 直接块指针 */
    __le32 i_encrypted;    /* 是否加密 */
};

/* 目录项结构 */
struct myfs_dir_entry {
    __le32 inode;
    __le16 rec_len;
    __u8   name_len;
    __u8   file_type;
    char   name[MYFS_NAME_LEN];
};

/* 内存中的文件系统信息 */
struct myfs_sb_info {
    struct myfs_super_block *s_ms;
    void *s_data;           /* 内存存储区域 */
    unsigned long s_data_size;
    int use_memory;         /* 1=内存存储, 0=块设备 */
};

/* 内存中的i节点信息 */
struct myfs_inode_info {
    struct myfs_inode raw_inode;
    struct inode vfs_inode;
};

/* 函数声明 */
extern const struct inode_operations myfs_file_inode_operations;
extern const struct inode_operations myfs_dir_inode_operations;
extern const struct file_operations myfs_file_operations;
extern const struct file_operations myfs_dir_operations;
extern const struct address_space_operations myfs_aops;

/* i节点操作 */
struct inode *myfs_iget(struct super_block *sb, unsigned long ino);
int myfs_write_inode(struct inode *inode, struct writeback_control *wbc);
void myfs_evict_inode(struct inode *inode);
struct inode *myfs_new_inode(struct inode *dir, umode_t mode);

/* 加密操作 */
void myfs_encrypt_block(void *data, size_t len);
void myfs_decrypt_block(void *data, size_t len);

/* 辅助宏 */
static inline struct myfs_sb_info *MYFS_SB(struct super_block *sb)
{
    return sb->s_fs_info;
}

static inline struct myfs_inode_info *MYFS_I(struct inode *inode)
{
    return container_of(inode, struct myfs_inode_info, vfs_inode);
}

#endif /* _MYFS_H */
