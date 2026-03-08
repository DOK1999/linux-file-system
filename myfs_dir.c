/*
 * myfs_dir.c - 目录操作
 */
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/buffer_head.h>
#include <linux/stddef.h>
#include "myfs.h"

/* 获取目录数据区 */
static void *myfs_get_dir_data(struct inode *dir)
{
    struct myfs_sb_info *sbi = MYFS_SB(dir->i_sb);
    struct myfs_inode_info *mi = MYFS_I(dir);
    unsigned long phys_block;
    
    phys_block = le32_to_cpu(mi->raw_inode.i_block[0]);
    if (!phys_block) {
        /* 分配目录数据块 */
        phys_block = MYFS_BLOCK_SIZE * (64 + dir->i_ino * 16);
        mi->raw_inode.i_block[0] = cpu_to_le32(phys_block);
    }
    
    return sbi->s_data + phys_block;
}

/* 查找目录项 */
static struct myfs_dir_entry *myfs_find_entry(struct inode *dir,
                                               const struct qstr *name,
                                               int *pos)
{
    void *data = myfs_get_dir_data(dir);
    struct myfs_dir_entry *de;
    int offset = 0;
    
    while (offset < dir->i_size) {
        de = (struct myfs_dir_entry *)(data + offset);
        
        if (de->inode && de->name_len == name->len &&
            !memcmp(de->name, name->name, name->len)) {
            if (pos)
                *pos = offset;
            return de;
        }
        
        if (de->rec_len == 0)
            break;
        offset += le16_to_cpu(de->rec_len);
    }
    return NULL;
}

/* 添加目录项 */
static int myfs_add_entry(struct inode *dir, const struct qstr *name,
                          struct inode *inode)
{
    void *data = myfs_get_dir_data(dir);
    struct myfs_dir_entry *de;
    int offset = 0;
    /* 使用较小的记录长度以容纳更多目录项 */
    int rec_len = offsetof(struct myfs_dir_entry, name) + name->len + 1;
    rec_len = (rec_len + 3) & ~3;  /* 4字节对齐 */
    if (rec_len < 12)
        rec_len = 12;
    
    /* 查找空闲位置 */
    while (offset + rec_len <= MYFS_BLOCK_SIZE) {
        de = (struct myfs_dir_entry *)(data + offset);
        
        /* 找到空闲槽位 */
        if (de->inode == 0 && de->rec_len == 0) {
            /* 未使用的空间 */
            goto found;
        }
        if (de->inode == 0 && le16_to_cpu(de->rec_len) >= rec_len) {
            /* 已删除的条目，空间足够 */
            goto found;
        }
        
        if (de->rec_len == 0) {
            /* 到达目录末尾，可以添加新条目 */
            goto found;
        }
        
        offset += le16_to_cpu(de->rec_len);
    }
    
    /* 没有空间了 */
    return -ENOSPC;

found:
    de = (struct myfs_dir_entry *)(data + offset);
    de->inode = cpu_to_le32(inode->i_ino);
    de->rec_len = cpu_to_le16(rec_len);
    de->name_len = name->len;
    de->file_type = S_ISDIR(inode->i_mode) ? 2 : 1;
    memcpy(de->name, name->name, name->len);
    de->name[name->len] = '\0';
    
    /* 更新目录大小 */
    if (offset + rec_len > dir->i_size)
        dir->i_size = offset + rec_len;
    
    dir->i_mtime = dir->i_ctime = current_time(dir);
    mark_inode_dirty(dir);
    
    return 0;
}

/* 删除目录项 */
static int myfs_delete_entry(struct inode *dir, struct myfs_dir_entry *de)
{
    de->inode = 0;
    dir->i_mtime = dir->i_ctime = current_time(dir);
    mark_inode_dirty(dir);
    return 0;
}

/* lookup: 查找目录中的文件 */
static struct dentry *myfs_lookup(struct inode *dir, struct dentry *dentry,
                                   unsigned int flags)
{
    struct inode *inode = NULL;
    struct myfs_dir_entry *de;
    
    if (dentry->d_name.len > MYFS_NAME_LEN)
        return ERR_PTR(-ENAMETOOLONG);
    
    de = myfs_find_entry(dir, &dentry->d_name, NULL);
    if (de)
        inode = myfs_iget(dir->i_sb, le32_to_cpu(de->inode));
    
    return d_splice_alias(inode, dentry);
}

/* create: 创建普通文件 */
static int myfs_create(struct user_namespace *mnt_userns,
                        struct inode *dir, struct dentry *dentry,
                        umode_t mode, bool excl)
{
    struct inode *inode;
    int err;
    
    inode = myfs_new_inode(dir, mode | S_IFREG);
    if (IS_ERR(inode))
        return PTR_ERR(inode);
    
    err = myfs_add_entry(dir, &dentry->d_name, inode);
    if (err) {
        inode_dec_link_count(inode);
        iput(inode);
        return err;
    }
    
    d_instantiate(dentry, inode);
    return 0;
}

/* mkdir: 创建目录 */
static int myfs_mkdir(struct user_namespace *mnt_userns,
                       struct inode *dir, struct dentry *dentry, umode_t mode)
{
    struct inode *inode;
    int err;
    
    inode = myfs_new_inode(dir, mode | S_IFDIR);
    if (IS_ERR(inode))
        return PTR_ERR(inode);
    
    err = myfs_add_entry(dir, &dentry->d_name, inode);
    if (err) {
        inode_dec_link_count(inode);
        inode_dec_link_count(inode);
        iput(inode);
        return err;
    }
    
    inc_nlink(dir);
    d_instantiate(dentry, inode);
    return 0;
}

/* unlink: 删除文件 */
static int myfs_unlink(struct inode *dir, struct dentry *dentry)
{
    struct inode *inode = d_inode(dentry);
    struct myfs_dir_entry *de;
    
    de = myfs_find_entry(dir, &dentry->d_name, NULL);
    if (!de)
        return -ENOENT;
    
    myfs_delete_entry(dir, de);
    inode->i_ctime = dir->i_ctime;
    inode_dec_link_count(inode);
    
    return 0;
}

/* rmdir: 删除目录 */
static int myfs_rmdir(struct inode *dir, struct dentry *dentry)
{
    struct inode *inode = d_inode(dentry);
    
    /* 检查目录是否为空 */
    if (inode->i_size > MYFS_BLOCK_SIZE)
        return -ENOTEMPTY;
    
    return myfs_unlink(dir, dentry);
}

/* rename: 重命名 */
static int myfs_rename(struct user_namespace *mnt_userns,
                        struct inode *old_dir, struct dentry *old_dentry,
                        struct inode *new_dir, struct dentry *new_dentry,
                        unsigned int flags)
{
    struct inode *old_inode = d_inode(old_dentry);
    struct myfs_dir_entry *old_de, *new_de;
    int err;
    
    if (flags & ~RENAME_NOREPLACE)
        return -EINVAL;
    
    old_de = myfs_find_entry(old_dir, &old_dentry->d_name, NULL);
    if (!old_de)
        return -ENOENT;
    
    /* 检查目标是否已存在 */
    new_de = myfs_find_entry(new_dir, &new_dentry->d_name, NULL);
    if (new_de) {
        if (flags & RENAME_NOREPLACE)
            return -EEXIST;
        myfs_delete_entry(new_dir, new_de);
    }
    
    /* 添加新目录项 */
    err = myfs_add_entry(new_dir, &new_dentry->d_name, old_inode);
    if (err)
        return err;
    
    /* 删除旧目录项 */
    myfs_delete_entry(old_dir, old_de);
    
    old_inode->i_ctime = current_time(old_inode);
    mark_inode_dirty(old_inode);
    
    return 0;
}

/* 读取目录 */
static int myfs_readdir(struct file *file, struct dir_context *ctx)
{
    struct inode *inode = file_inode(file);
    void *data = myfs_get_dir_data(inode);
    struct myfs_dir_entry *de;
    int offset = ctx->pos;
    
    /* . 和 .. */
    if (ctx->pos == 0) {
        if (!dir_emit_dot(file, ctx))
            return 0;
        ctx->pos = 1;
    }
    if (ctx->pos == 1) {
        if (!dir_emit_dotdot(file, ctx))
            return 0;
        ctx->pos = 2;
        offset = 0;
    } else {
        offset = ctx->pos - 2;
    }
    
    while (offset < inode->i_size) {
        de = (struct myfs_dir_entry *)(data + offset);
        
        if (de->rec_len == 0)
            break;
        
        if (de->inode) {
            unsigned char d_type = de->file_type == 2 ? DT_DIR : DT_REG;
            if (!dir_emit(ctx, de->name, de->name_len, 
                          le32_to_cpu(de->inode), d_type))
                return 0;
        }
        
        offset += le16_to_cpu(de->rec_len);
        ctx->pos = offset + 2;
    }
    
    return 0;
}

/* 目录i节点操作 */
const struct inode_operations myfs_dir_inode_operations = {
    .lookup     = myfs_lookup,
    .create     = myfs_create,
    .mkdir      = myfs_mkdir,
    .unlink     = myfs_unlink,
    .rmdir      = myfs_rmdir,
    .rename     = myfs_rename,
};

/* 目录文件操作 */
const struct file_operations myfs_dir_operations = {
    .read       = generic_read_dir,
    .iterate_shared = myfs_readdir,
    .llseek     = generic_file_llseek,
    .fsync      = generic_file_fsync,
};
