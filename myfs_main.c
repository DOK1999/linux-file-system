/*
 * myfs_main.c - 文件系统主模块
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/buffer_head.h>
#include <linux/statfs.h>
#include <linux/parser.h>
#include <linux/seq_file.h>
#include <linux/vmalloc.h>
#include "myfs.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("MyFS Developer");
MODULE_DESCRIPTION("Simple Encrypted File System");

static struct kmem_cache *myfs_inode_cachep;

/* 挂载选项 */
enum {
    Opt_memory, Opt_encrypt, Opt_err,
};

static const match_table_t tokens = {
    {Opt_memory, "memory"},
    {Opt_encrypt, "encrypt"},
    {Opt_err, NULL}
};

/* 分配i节点 */
static struct inode *myfs_alloc_inode(struct super_block *sb)
{
    struct myfs_inode_info *mi;
    mi = kmem_cache_alloc(myfs_inode_cachep, GFP_KERNEL);
    if (!mi)
        return NULL;
    return &mi->vfs_inode;
}

/* 释放i节点 */
static void myfs_free_inode(struct inode *inode)
{
    kmem_cache_free(myfs_inode_cachep, MYFS_I(inode));
}

/* 同步超级块 */
static int myfs_sync_fs(struct super_block *sb, int wait)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    if (sbi->use_memory) {
        /* 内存文件系统无需同步 */
        return 0;
    }
    /* 块设备同步逻辑 */
    return 0;
}

/* 文件系统状态 */
static int myfs_statfs(struct dentry *dentry, struct kstatfs *buf)
{
    struct super_block *sb = dentry->d_sb;
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    
    buf->f_type = MYFS_MAGIC;
    buf->f_bsize = MYFS_BLOCK_SIZE;
    buf->f_blocks = sbi->s_data_size / MYFS_BLOCK_SIZE;
    buf->f_bfree = sbi->s_ms->free_blocks;
    buf->f_bavail = sbi->s_ms->free_blocks;
    buf->f_files = MYFS_MAX_INODES;
    buf->f_ffree = sbi->s_ms->free_inodes;
    buf->f_namelen = MYFS_NAME_LEN;
    return 0;
}

/* 释放超级块 */
static void myfs_put_super(struct super_block *sb)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    if (sbi) {
        if (sbi->s_data)
            vfree(sbi->s_data);  /* 内存和块设备模式都需要释放 */
        kfree(sbi->s_ms);
        kfree(sbi);
    }
    sb->s_fs_info = NULL;
}

/* 超级块操作 */
static const struct super_operations myfs_sops = {
    .alloc_inode    = myfs_alloc_inode,
    .free_inode     = myfs_free_inode,
    .write_inode    = myfs_write_inode,
    .evict_inode    = myfs_evict_inode,
    .put_super      = myfs_put_super,
    .sync_fs        = myfs_sync_fs,
    .statfs         = myfs_statfs,
};

/* 初始化内存存储 */
static int myfs_init_memory_storage(struct myfs_sb_info *sbi)
{
    size_t size = MYFS_BLOCK_SIZE * 4096; /* 16MB默认 */
    unsigned long *bitmap;
    
    sbi->s_data = vzalloc(size);
    if (!sbi->s_data)
        return -ENOMEM;
    
    sbi->s_data_size = size;
    sbi->use_memory = 1;
    
    /* 初始化超级块 */
    sbi->s_ms->magic = MYFS_MAGIC;
    sbi->s_ms->block_size = MYFS_BLOCK_SIZE;
    sbi->s_ms->max_inodes = MYFS_MAX_INODES;
    sbi->s_ms->free_inodes = MYFS_MAX_INODES - 2;  /* 0和1已使用 */
    sbi->s_ms->free_blocks = (size / MYFS_BLOCK_SIZE) - 64;
    sbi->s_ms->root_inode = MYFS_ROOT_INO;
    
    /* 初始化i节点位图：标记0和1号inode为已使用 */
    bitmap = (unsigned long *)(sbi->s_data + MYFS_BLOCK_SIZE);
    set_bit(0, bitmap);  /* inode 0保留 */
    set_bit(1, bitmap);  /* inode 1是根目录 */
    
    return 0;
}

/* 填充超级块 */
static int myfs_fill_super(struct super_block *sb, void *data, int silent)
{
    struct myfs_sb_info *sbi;
    struct inode *root_inode;
    int ret = -ENOMEM;
    int use_memory = 0;
    char *options = data;
    substring_t args[MAX_OPT_ARGS];
    char *p;

    /* 解析挂载选项 */
    while ((p = strsep(&options, ",")) != NULL) {
        int token;
        if (!*p)
            continue;
        token = match_token(p, tokens, args);
        switch (token) {
        case Opt_memory:
            use_memory = 1;
            break;
        case Opt_encrypt:
            /* 加密选项 */
            break;
        }
    }

    /* 分配文件系统信息结构 */
    sbi = kzalloc(sizeof(*sbi), GFP_KERNEL);
    if (!sbi)
        return -ENOMEM;

    sbi->s_ms = kzalloc(sizeof(struct myfs_super_block), GFP_KERNEL);
    if (!sbi->s_ms) {
        kfree(sbi);
        return -ENOMEM;
    }

    sb->s_fs_info = sbi;
    sb->s_magic = MYFS_MAGIC;
    sb->s_op = &myfs_sops;
    sb->s_maxbytes = MYFS_MAX_FILESIZE;
    sb->s_blocksize = MYFS_BLOCK_SIZE;
    sb->s_blocksize_bits = 12;  /* log2(4096) */

    if (use_memory || !sb->s_bdev) {
        ret = myfs_init_memory_storage(sbi);
        if (ret)
            goto out_fail;
    } else {
        /* 块设备模式：也需要分配内存缓冲区 */
        struct buffer_head *bh;
        size_t size = MYFS_BLOCK_SIZE * 4096; /* 16MB */
        
        sbi->s_data = vzalloc(size);
        if (!sbi->s_data) {
            ret = -ENOMEM;
            goto out_fail;
        }
        sbi->s_data_size = size;
        sbi->use_memory = 0;  /* 标记为块设备模式 */
        
        /* 读取超级块 */
        bh = sb_bread(sb, 0);
        if (!bh) {
            ret = -EIO;
            goto out_fail;
        }
        memcpy(sbi->s_ms, bh->b_data, sizeof(struct myfs_super_block));
        memcpy(sbi->s_data, bh->b_data, MYFS_BLOCK_SIZE);
        brelse(bh);
        
        if (sbi->s_ms->magic != MYFS_MAGIC) {
            pr_err("myfs: invalid magic number\n");
            ret = -EINVAL;
            goto out_fail;
        }
        
        /* 读取inode位图和inode表 */
        bh = sb_bread(sb, 1);
        if (bh) {
            memcpy(sbi->s_data + MYFS_BLOCK_SIZE, bh->b_data, MYFS_BLOCK_SIZE);
            brelse(bh);
        }
        
        /* 初始化inode位图：标记0和1号inode为已使用 */
        {
            unsigned long *bitmap = (unsigned long *)(sbi->s_data + MYFS_BLOCK_SIZE);
            set_bit(0, bitmap);
            set_bit(1, bitmap);
        }
    }

    /* 创建根i节点 */
    root_inode = myfs_iget(sb, MYFS_ROOT_INO);
    if (IS_ERR(root_inode)) {
        ret = PTR_ERR(root_inode);
        goto out_fail;
    }

    /* 创建根目录项 */
    sb->s_root = d_make_root(root_inode);
    if (!sb->s_root) {
        ret = -ENOMEM;
        goto out_fail;
    }

    pr_info("myfs: filesystem mounted successfully (memory=%d)\n", sbi->use_memory);
    return 0;

out_fail:
    myfs_put_super(sb);
    return ret;
}

/* 挂载文件系统 */
static struct dentry *myfs_mount(struct file_system_type *fs_type,
                                  int flags, const char *dev_name, void *data)
{
    /* 支持内存和块设备两种模式 */
    if (data && strstr(data, "memory"))
        return mount_nodev(fs_type, flags, data, myfs_fill_super);
    return mount_bdev(fs_type, flags, dev_name, data, myfs_fill_super);
}

/* 卸载文件系统 */
static void myfs_kill_sb(struct super_block *sb)
{
    struct myfs_sb_info *sbi = MYFS_SB(sb);
    if (sbi && sbi->use_memory)
        kill_anon_super(sb);
    else
        kill_block_super(sb);
}

/* 文件系统类型 */
static struct file_system_type myfs_fs_type = {
    .owner      = THIS_MODULE,
    .name       = "myfs",
    .mount      = myfs_mount,
    .kill_sb    = myfs_kill_sb,
    .fs_flags   = FS_REQUIRES_DEV,
};

/* i节点缓存初始化回调 */
static void myfs_inode_init_once(void *obj)
{
    struct myfs_inode_info *mi = obj;
    inode_init_once(&mi->vfs_inode);
}

/* 初始化i节点缓存 */
static int __init myfs_init_inodecache(void)
{
    myfs_inode_cachep = kmem_cache_create("myfs_inode_cache",
                                           sizeof(struct myfs_inode_info),
                                           0, SLAB_RECLAIM_ACCOUNT | SLAB_MEM_SPREAD,
                                           myfs_inode_init_once);
    if (!myfs_inode_cachep)
        return -ENOMEM;
    return 0;
}

/* 销毁i节点缓存 */
static void myfs_destroy_inodecache(void)
{
    kmem_cache_destroy(myfs_inode_cachep);
}

/* 模块初始化 */
static int __init myfs_init(void)
{
    int ret;

    ret = myfs_init_inodecache();
    if (ret)
        return ret;

    ret = register_filesystem(&myfs_fs_type);
    if (ret) {
        myfs_destroy_inodecache();
        return ret;
    }

    pr_info("myfs: module loaded\n");
    return 0;
}

/* 模块退出 */
static void __exit myfs_exit(void)
{
    unregister_filesystem(&myfs_fs_type);
    myfs_destroy_inodecache();
    pr_info("myfs: module unloaded\n");
}

module_init(myfs_init);
module_exit(myfs_exit);
