/*
 * myfs_file.c - 文件操作VFS接口
 */
#include <linux/fs.h>
#include <linux/buffer_head.h>
#include <linux/mpage.h>
#include <linux/uio.h>
#include "myfs.h"

extern int myfs_get_block(struct inode *inode, sector_t block,
                          struct buffer_head *bh_result, int create);

/* 获取数据指针（内存文件系统） */
static void *myfs_get_data_ptr(struct inode *inode, loff_t pos)
{
    struct myfs_sb_info *sbi = MYFS_SB(inode->i_sb);
    struct myfs_inode_info *mi = MYFS_I(inode);
    unsigned long block_nr = pos / MYFS_BLOCK_SIZE;
    unsigned long offset = pos % MYFS_BLOCK_SIZE;
    unsigned long phys_block;
    
    if (block_nr >= 15)
        return NULL;
    
    phys_block = le32_to_cpu(mi->raw_inode.i_block[block_nr]);
    if (!phys_block) {
        /* 分配新块 */
        phys_block = MYFS_BLOCK_SIZE * (64 + inode->i_ino * 16 + block_nr);
        mi->raw_inode.i_block[block_nr] = cpu_to_le32(phys_block);
    }
    
    if (phys_block >= sbi->s_data_size)
        return NULL;
    
    return sbi->s_data + phys_block + offset;
}

/* 文件读取（内存模式） */
static ssize_t myfs_file_read_iter(struct kiocb *iocb, struct iov_iter *to)
{
    struct inode *inode = file_inode(iocb->ki_filp);
    struct myfs_sb_info *sbi = MYFS_SB(inode->i_sb);
    loff_t pos = iocb->ki_pos;
    size_t count = iov_iter_count(to);
    ssize_t ret = 0;
    
    if (sbi->use_memory) {
        void *data;
        size_t chunk;
        
        if (pos >= inode->i_size)
            return 0;
        
        if (pos + count > inode->i_size)
            count = inode->i_size - pos;
        
        while (count > 0) {
            chunk = min(count, (size_t)(MYFS_BLOCK_SIZE - (pos % MYFS_BLOCK_SIZE)));
            data = myfs_get_data_ptr(inode, pos);
            if (!data)
                break;
            
            /* 解密数据 */
            myfs_decrypt_block(data, chunk);
            
            if (copy_to_iter(data, chunk, to) != chunk) {
                ret = -EFAULT;
                break;
            }
            
            /* 重新加密 */
            myfs_encrypt_block(data, chunk);
            
            pos += chunk;
            count -= chunk;
            ret += chunk;
        }
        
        iocb->ki_pos = pos;
        return ret;
    }
    
    return generic_file_read_iter(iocb, to);
}

/* 文件写入（内存模式） */
static ssize_t myfs_file_write_iter(struct kiocb *iocb, struct iov_iter *from)
{
    struct inode *inode = file_inode(iocb->ki_filp);
    struct myfs_sb_info *sbi = MYFS_SB(inode->i_sb);
    loff_t pos = iocb->ki_pos;
    size_t count = iov_iter_count(from);
    ssize_t ret = 0;
    
    if (sbi->use_memory) {
        void *data;
        size_t chunk;
        
        /* 检查文件大小限制 */
        if (pos + count > MYFS_MAX_FILESIZE)
            return -EFBIG;
        
        while (count > 0) {
            chunk = min(count, (size_t)(MYFS_BLOCK_SIZE - (pos % MYFS_BLOCK_SIZE)));
            data = myfs_get_data_ptr(inode, pos);
            if (!data)
                break;
            
            if (copy_from_iter(data, chunk, from) != chunk) {
                ret = -EFAULT;
                break;
            }
            
            /* 加密数据 */
            myfs_encrypt_block(data, chunk);
            
            pos += chunk;
            count -= chunk;
            ret += chunk;
        }
        
        if (pos > inode->i_size)
            i_size_write(inode, pos);
        
        inode->i_mtime = inode->i_ctime = current_time(inode);
        mark_inode_dirty(inode);
        iocb->ki_pos = pos;
        return ret;
    }
    
    return generic_file_write_iter(iocb, from);
}

/* 文件mmap */
static int myfs_file_mmap(struct file *file, struct vm_area_struct *vma)
{
    struct myfs_sb_info *sbi = MYFS_SB(file_inode(file)->i_sb);
    
    if (sbi->use_memory) {
        /* 内存模式下简单mmap支持 */
        return generic_file_mmap(file, vma);
    }
    return generic_file_mmap(file, vma);
}

/* 文件fsync */
static int myfs_file_fsync(struct file *file, loff_t start, loff_t end, int datasync)
{
    struct inode *inode = file_inode(file);
    struct myfs_sb_info *sbi = MYFS_SB(inode->i_sb);
    
    if (sbi->use_memory) {
        /* 内存模式下无需同步 */
        return 0;
    }
    return generic_file_fsync(file, start, end, datasync);
}

/* 文件打开 */
static int myfs_file_open(struct inode *inode, struct file *file)
{
    return generic_file_open(inode, file);
}

/* 文件释放 */
static int myfs_file_release(struct inode *inode, struct file *file)
{
    return 0;
}

/* 读页面 */
static int myfs_readpage(struct file *file, struct page *page)
{
    return mpage_readpage(page, myfs_get_block);
}

/* 写页面 */
static int myfs_writepage(struct page *page, struct writeback_control *wbc)
{
    return block_write_full_page(page, myfs_get_block, wbc);
}

/* 写开始 */
static int myfs_write_begin(struct file *file, struct address_space *mapping,
                            loff_t pos, unsigned len, unsigned flags,
                            struct page **pagep, void **fsdata)
{
    return block_write_begin(mapping, pos, len, flags, pagep, myfs_get_block);
}

/* 写结束 */
static int myfs_write_end(struct file *file, struct address_space *mapping,
                          loff_t pos, unsigned len, unsigned copied,
                          struct page *page, void *fsdata)
{
    return generic_write_end(file, mapping, pos, len, copied, page, fsdata);
}

/* 文件操作结构 */
const struct file_operations myfs_file_operations = {
    .llseek         = generic_file_llseek,
    .read_iter      = myfs_file_read_iter,
    .write_iter     = myfs_file_write_iter,
    .mmap           = myfs_file_mmap,
    .open           = myfs_file_open,
    .release        = myfs_file_release,
    .fsync          = myfs_file_fsync,
    .splice_read    = generic_file_splice_read,
};

/* 文件i节点操作 */
const struct inode_operations myfs_file_inode_operations = {
    .setattr        = simple_setattr,
    .getattr        = simple_getattr,
};

/* 地址空间操作 */
const struct address_space_operations myfs_aops = {
    .readpage       = myfs_readpage,
    .writepage      = myfs_writepage,
    .write_begin    = myfs_write_begin,
    .write_end      = myfs_write_end,
};
