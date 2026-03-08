/*
 * myfs_inode.c - I节点管理
 */
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/buffer_head.h>
#include <linux/time.h>
#include <linux/highuid.h>
#include "myfs.h"

/* I节点位图操作 */
static unsigned long *myfs_get_inode_bitmap(struct super_block *sb)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    /* i节点位图位于第1个块 */
    return (unsigned long *)(sbi->s_data + MYFS_BLOCK_SIZE);
}

/* 分配i节点号 */
static int myfs_alloc_inode_no(struct super_block *sb)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    unsigned long *bitmap = myfs_get_inode_bitmap(sb);
    int ino;

    for (ino = 1; ino < MYFS_MAX_INODES; ino++) {
        if (!test_and_set_bit(ino, bitmap)) {
            sbi->s_ms->free_inodes--;
            return ino;
        }
    }
    return -ENOSPC;
}

/* 释放i节点号 */
static void myfs_free_inode_no(struct super_block *sb, int ino)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    unsigned long *bitmap = myfs_get_inode_bitmap(sb);

    if (ino > 0 && ino < MYFS_MAX_INODES) {
        clear_bit(ino, bitmap);
        sbi->s_ms->free_inodes++;
    }
}

/* 获取磁盘i节点 */
static struct myfs_inode *myfs_get_raw_inode(struct super_block *sb, 
                                              unsigned long ino)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    unsigned long offset;

    if (ino >= MYFS_MAX_INODES)
        return NULL;

    /* i节点表从第2个块开始 */
    offset = MYFS_BLOCK_SIZE * 2 + ino * sizeof(struct myfs_inode);
    return (struct myfs_inode *)(sbi->s_data + offset);
}

/* 从磁盘读取i节点 */
struct inode *myfs_iget(struct super_block *sb, unsigned long ino)
{
    struct inode *inode;
    struct myfs_inode_info *mi;
    struct myfs_inode *raw_inode;

    inode = iget_locked(sb, ino);
    if (!inode)
        return ERR_PTR(-ENOMEM);

    if (!(inode->i_state & I_NEW))
        return inode;

    mi = MYFS_I(inode);
    raw_inode = myfs_get_raw_inode(sb, ino);

    /* 根目录特殊初始化：当raw_inode不存在或i_mode为0时 */
    if (ino == MYFS_ROOT_INO && (!raw_inode || le32_to_cpu(raw_inode->i_mode) == 0)) {
        inode->i_mode = S_IFDIR | 0755;
        inode->i_uid = current_fsuid();
        inode->i_gid = current_fsgid();
        inode->i_size = 0;  /* 空目录，大小为0 */
        inode->i_atime = inode->i_mtime = inode->i_ctime = current_time(inode);
        inode->i_op = &myfs_dir_inode_operations;
        inode->i_fop = &myfs_dir_operations;
        set_nlink(inode, 2);
        
        /* 写入原始i节点 */
        if (raw_inode) {
            raw_inode->i_mode = cpu_to_le32(inode->i_mode);
            raw_inode->i_uid = cpu_to_le32(i_uid_read(inode));
            raw_inode->i_gid = cpu_to_le32(i_gid_read(inode));
            raw_inode->i_size = 0;
            memcpy(&mi->raw_inode, raw_inode, sizeof(struct myfs_inode));
        }
    } else if (!raw_inode) {
        iget_failed(inode);
        return ERR_PTR(-EIO);
    } else {
        inode->i_mode = le32_to_cpu(raw_inode->i_mode);
        i_uid_write(inode, le32_to_cpu(raw_inode->i_uid));
        i_gid_write(inode, le32_to_cpu(raw_inode->i_gid));
        inode->i_size = le32_to_cpu(raw_inode->i_size);
        inode->i_atime.tv_sec = le32_to_cpu(raw_inode->i_atime);
        inode->i_mtime.tv_sec = le32_to_cpu(raw_inode->i_mtime);
        inode->i_ctime.tv_sec = le32_to_cpu(raw_inode->i_ctime);
        inode->i_atime.tv_nsec = 0;
        inode->i_mtime.tv_nsec = 0;
        inode->i_ctime.tv_nsec = 0;
        inode->i_blocks = le32_to_cpu(raw_inode->i_blocks);

        memcpy(&mi->raw_inode, raw_inode, sizeof(struct myfs_inode));

        if (S_ISREG(inode->i_mode)) {
            inode->i_op = &myfs_file_inode_operations;
            inode->i_fop = &myfs_file_operations;
            inode->i_mapping->a_ops = &myfs_aops;
        } else if (S_ISDIR(inode->i_mode)) {
            inode->i_op = &myfs_dir_inode_operations;
            inode->i_fop = &myfs_dir_operations;
        } else if (S_ISLNK(inode->i_mode)) {
            inode->i_op = &page_symlink_inode_operations;
            inode_nohighmem(inode);
            inode->i_mapping->a_ops = &myfs_aops;
        }
    }

    unlock_new_inode(inode);
    return inode;
}

/* 写回i节点 */
int myfs_write_inode(struct inode *inode, struct writeback_control *wbc)
{
    struct myfs_inode *raw_inode;
    struct myfs_inode_info *mi = MYFS_I(inode);

    raw_inode = myfs_get_raw_inode(inode->i_sb, inode->i_ino);
    if (!raw_inode)
        return -EIO;

    raw_inode->i_mode = cpu_to_le32(inode->i_mode);
    raw_inode->i_uid = cpu_to_le32(i_uid_read(inode));
    raw_inode->i_gid = cpu_to_le32(i_gid_read(inode));
    raw_inode->i_size = cpu_to_le32(inode->i_size);
    raw_inode->i_atime = cpu_to_le32(inode->i_atime.tv_sec);
    raw_inode->i_mtime = cpu_to_le32(inode->i_mtime.tv_sec);
    raw_inode->i_ctime = cpu_to_le32(inode->i_ctime.tv_sec);
    raw_inode->i_blocks = cpu_to_le32(inode->i_blocks);
    
    memcpy(raw_inode->i_block, mi->raw_inode.i_block, sizeof(raw_inode->i_block));

    return 0;
}

/* 删除i节点 */
void myfs_evict_inode(struct inode *inode)
{
    truncate_inode_pages_final(&inode->i_data);
    clear_inode(inode);

    if (!inode->i_nlink) {
        struct myfs_inode *raw_inode;
        
        /* 释放数据块 */
        myfs_free_inode_no(inode->i_sb, inode->i_ino);
        
        /* 清除磁盘i节点 */
        raw_inode = myfs_get_raw_inode(inode->i_sb, inode->i_ino);
        if (raw_inode)
            memset(raw_inode, 0, sizeof(*raw_inode));
    }
}

/* 创建新i节点 */
struct inode *myfs_new_inode(struct inode *dir, umode_t mode)
{
    struct super_block *sb = dir->i_sb;
    struct inode *inode;
    struct myfs_inode_info *mi;
    struct myfs_inode *raw_inode;
    int ino;

    /* 分配i节点号 */
    ino = myfs_alloc_inode_no(sb);
    if (ino < 0)
        return ERR_PTR(ino);

    /* 分配VFS i节点 */
    inode = new_inode(sb);
    if (!inode) {
        myfs_free_inode_no(sb, ino);
        return ERR_PTR(-ENOMEM);
    }

    mi = MYFS_I(inode);
    memset(&mi->raw_inode, 0, sizeof(mi->raw_inode));

    inode->i_ino = ino;
    inode->i_mode = mode;
    inode->i_uid = current_fsuid();
    inode->i_gid = current_fsgid();
    inode->i_atime = inode->i_mtime = inode->i_ctime = current_time(inode);
    inode->i_blocks = 0;

    if (S_ISDIR(mode)) {
        inode->i_op = &myfs_dir_inode_operations;
        inode->i_fop = &myfs_dir_operations;
        inode->i_size = 0;  /* 空目录，大小为0 */
        set_nlink(inode, 2);
    } else if (S_ISREG(mode)) {
        inode->i_op = &myfs_file_inode_operations;
        inode->i_fop = &myfs_file_operations;
        inode->i_mapping->a_ops = &myfs_aops;
        inode->i_size = 0;
        set_nlink(inode, 1);
    } else if (S_ISLNK(mode)) {
        inode->i_op = &page_symlink_inode_operations;
        inode_nohighmem(inode);
        inode->i_mapping->a_ops = &myfs_aops;
    }

    /* 初始化磁盘i节点 */
    raw_inode = myfs_get_raw_inode(sb, ino);
    if (raw_inode) {
        raw_inode->i_mode = cpu_to_le32(mode);
        raw_inode->i_uid = cpu_to_le32(i_uid_read(inode));
        raw_inode->i_gid = cpu_to_le32(i_gid_read(inode));
        raw_inode->i_size = cpu_to_le32(inode->i_size);
        raw_inode->i_atime = cpu_to_le32(inode->i_atime.tv_sec);
        raw_inode->i_mtime = cpu_to_le32(inode->i_mtime.tv_sec);
        raw_inode->i_ctime = cpu_to_le32(inode->i_ctime.tv_sec);
    }

    insert_inode_hash(inode);
    mark_inode_dirty(inode);

    return inode;
}

/* 块分配 */
int myfs_get_block(struct inode *inode, sector_t block,
                   struct buffer_head *bh_result, int create)
{
    struct super_block *sb = inode->i_sb;
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    struct myfs_inode_info *mi = MYFS_I(inode);
    unsigned long phys_block;

    if (block >= 15) /* 仅支持直接块 */
        return -EFBIG;

    phys_block = le32_to_cpu(mi->raw_inode.i_block[block]);

    if (!phys_block && create) {
        /* 分配新块 */
        if (sbi->s_ms->free_blocks == 0)
            return -ENOSPC;
        
        /* 简单的块分配：数据区从i节点表之后开始 */
        phys_block = MYFS_BLOCK_SIZE * (64 + inode->i_ino * 16 + block);
        mi->raw_inode.i_block[block] = cpu_to_le32(phys_block);
        sbi->s_ms->free_blocks--;
        inode->i_blocks++;
        set_buffer_new(bh_result);
    }

    if (phys_block) {
        map_bh(bh_result, sb, phys_block / MYFS_BLOCK_SIZE);
        return 0;
    }

    return 0;
}
