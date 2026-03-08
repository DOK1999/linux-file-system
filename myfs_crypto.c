/*
 * myfs_crypto.c - 加密解密功能
 */
#include <linux/kernel.h>
#include <linux/string.h>
#include "myfs.h"

/* 
 * 简单XOR加密 - 可替换为更强的算法如AES
 * 生产环境应使用内核crypto API
 */

/* 加密数据块 */
void myfs_encrypt_block(void *data, size_t len)
{
    unsigned char *p = data;
    size_t i;
    
    for (i = 0; i < len; i++) {
        p[i] ^= MYFS_ENCRYPT_KEY;
        /* 添加位置相关的变换增强安全性 */
        p[i] = (p[i] << 3) | (p[i] >> 5);
    }
}

/* 解密数据块 */
void myfs_decrypt_block(void *data, size_t len)
{
    unsigned char *p = data;
    size_t i;
    
    for (i = 0; i < len; i++) {
        /* 逆向位置变换 */
        p[i] = (p[i] >> 3) | (p[i] << 5);
        p[i] ^= MYFS_ENCRYPT_KEY;
    }
}

/*
 * 高级加密实现 - 使用内核crypto API
 * 需要启用CONFIG_CRYPTO和CONFIG_CRYPTO_AES
 */
#ifdef CONFIG_MYFS_USE_AES

#include <crypto/skcipher.h>
#include <linux/scatterlist.h>

static struct crypto_skcipher *myfs_tfm;
static u8 myfs_key[16] = "myfs_secret_key"; /* AES-128密钥 */
static u8 myfs_iv[16] = "myfs_init_vecto"; /* 初始化向量 */

/* 初始化AES加密 */
int myfs_crypto_init(void)
{
    myfs_tfm = crypto_alloc_skcipher("cbc(aes)", 0, 0);
    if (IS_ERR(myfs_tfm)) {
        pr_err("myfs: failed to allocate cipher\n");
        return PTR_ERR(myfs_tfm);
    }
    
    if (crypto_skcipher_setkey(myfs_tfm, myfs_key, sizeof(myfs_key))) {
        pr_err("myfs: failed to set key\n");
        crypto_free_skcipher(myfs_tfm);
        return -EINVAL;
    }
    
    return 0;
}

/* 清理AES加密 */
void myfs_crypto_exit(void)
{
    if (myfs_tfm)
        crypto_free_skcipher(myfs_tfm);
}

/* AES加密 */
int myfs_aes_encrypt(void *data, size_t len)
{
    struct skcipher_request *req;
    struct scatterlist sg;
    DECLARE_CRYPTO_WAIT(wait);
    int ret;
    
    req = skcipher_request_alloc(myfs_tfm, GFP_KERNEL);
    if (!req)
        return -ENOMEM;
    
    sg_init_one(&sg, data, len);
    skcipher_request_set_callback(req, CRYPTO_TFM_REQ_MAY_BACKLOG,
                                   crypto_req_done, &wait);
    skcipher_request_set_crypt(req, &sg, &sg, len, myfs_iv);
    
    ret = crypto_wait_req(crypto_skcipher_encrypt(req), &wait);
    skcipher_request_free(req);
    
    return ret;
}

/* AES解密 */
int myfs_aes_decrypt(void *data, size_t len)
{
    struct skcipher_request *req;
    struct scatterlist sg;
    DECLARE_CRYPTO_WAIT(wait);
    int ret;
    
    req = skcipher_request_alloc(myfs_tfm, GFP_KERNEL);
    if (!req)
        return -ENOMEM;
    
    sg_init_one(&sg, data, len);
    skcipher_request_set_callback(req, CRYPTO_TFM_REQ_MAY_BACKLOG,
                                   crypto_req_done, &wait);
    skcipher_request_set_crypt(req, &sg, &sg, len, myfs_iv);
    
    ret = crypto_wait_req(crypto_skcipher_decrypt(req), &wait);
    skcipher_request_free(req);
    
    return ret;
}

#endif /* CONFIG_MYFS_USE_AES */
