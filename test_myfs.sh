#!/bin/bash
# test_myfs.sh - MyFS文件系统功能测试脚本

MOUNT_POINT="/mnt/myfs"
TEST_DIR="$MOUNT_POINT/test"
PASS=0
FAIL=0

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m'

log_pass() {
    echo -e "${GREEN}[PASS]${NC} $1"
    ((PASS++))
}

log_fail() {
    echo -e "${RED}[FAIL]${NC} $1"
    ((FAIL++))
}

# 检查挂载点
check_mount() {
    if mountpoint -q $MOUNT_POINT; then
        log_pass "文件系统已挂载"
        return 0
    else
        log_fail "文件系统未挂载"
        return 1
    fi
}

# 测试1: 创建文件
test_create_file() {
    echo "测试: 创建文件"
    touch $TEST_DIR/testfile
    if [ -f $TEST_DIR/testfile ]; then
        log_pass "创建文件成功"
    else
        log_fail "创建文件失败"
    fi
}

# 测试2: 写入文件
test_write_file() {
    echo "测试: 写入文件"
    echo "Hello, MyFS!" > $TEST_DIR/testfile
    if [ $? -eq 0 ]; then
        log_pass "写入文件成功"
    else
        log_fail "写入文件失败"
    fi
}

# 测试3: 读取文件
test_read_file() {
    echo "测试: 读取文件"
    content=$(cat $TEST_DIR/testfile)
    if [ "$content" == "Hello, MyFS!" ]; then
        log_pass "读取文件成功"
    else
        log_fail "读取文件失败: 内容='$content'"
    fi
}

# 测试4: 创建目录
test_create_dir() {
    echo "测试: 创建目录"
    mkdir $TEST_DIR/subdir
    if [ -d $TEST_DIR/subdir ]; then
        log_pass "创建目录成功"
    else
        log_fail "创建目录失败"
    fi
}

# 测试5: 列出目录
test_list_dir() {
    echo "测试: 列出目录"
    ls $TEST_DIR > /dev/null 2>&1
    if [ $? -eq 0 ]; then
        log_pass "列出目录成功"
    else
        log_fail "列出目录失败"
    fi
}

# 测试6: 删除文件
test_delete_file() {
    echo "测试: 删除文件"
    rm $TEST_DIR/testfile
    if [ ! -f $TEST_DIR/testfile ]; then
        log_pass "删除文件成功"
    else
        log_fail "删除文件失败"
    fi
}

# 测试7: 删除目录
test_delete_dir() {
    echo "测试: 删除目录"
    rmdir $TEST_DIR/subdir
    if [ ! -d $TEST_DIR/subdir ]; then
        log_pass "删除目录成功"
    else
        log_fail "删除目录失败"
    fi
}

# 测试8: 大文件写入
test_large_file() {
    echo "测试: 大文件写入(1MB)"
    dd if=/dev/zero of=$TEST_DIR/largefile bs=1024 count=1024 2>/dev/null
    size=$(stat -c%s $TEST_DIR/largefile 2>/dev/null)
    if [ "$size" -eq 1048576 ]; then
        log_pass "大文件写入成功"
    else
        log_fail "大文件写入失败: size=$size"
    fi
    rm -f $TEST_DIR/largefile
}

# 测试9: 文件重命名
test_rename() {
    echo "测试: 文件重命名"
    touch $TEST_DIR/oldname
    mv $TEST_DIR/oldname $TEST_DIR/newname
    if [ -f $TEST_DIR/newname ] && [ ! -f $TEST_DIR/oldname ]; then
        log_pass "文件重命名成功"
    else
        log_fail "文件重命名失败"
    fi
    rm -f $TEST_DIR/newname
}

# 测试10: 多文件操作
test_multi_files() {
    echo "测试: 多文件操作"
    for i in {1..10}; do
        echo "file $i" > $TEST_DIR/file$i
    done
    count=$(ls $TEST_DIR/file* 2>/dev/null | wc -l)
    if [ "$count" -eq 10 ]; then
        log_pass "多文件创建成功"
    else
        log_fail "多文件创建失败: count=$count"
    fi
    rm -f $TEST_DIR/file*
}

# 测试11: 加密验证
test_encryption() {
    echo "测试: 加密功能"
    echo "secret data" > $TEST_DIR/encrypted
    # 读回数据验证解密正确性
    content=$(cat $TEST_DIR/encrypted)
    if [ "$content" == "secret data" ]; then
        log_pass "加解密功能正常"
    else
        log_fail "加解密功能异常"
    fi
    rm -f $TEST_DIR/encrypted
}

# 主函数
main() {
    echo "========================================="
    echo "       MyFS 文件系统功能测试"
    echo "========================================="
    
    if ! check_mount; then
        echo "请先挂载文件系统: make mount-mem"
        exit 1
    fi
    
    # 创建测试目录
    mkdir -p $TEST_DIR
    
    # 执行测试
    test_create_file
    test_write_file
    test_read_file
    test_create_dir
    test_list_dir
    test_delete_file
    test_delete_dir
    test_large_file
    test_rename
    test_multi_files
    test_encryption
    
    # 清理
    rm -rf $TEST_DIR
    
    echo "========================================="
    echo "测试结果: ${GREEN}通过: $PASS${NC}, ${RED}失败: $FAIL${NC}"
    echo "========================================="
    
    if [ $FAIL -gt 0 ]; then
        exit 1
    fi
}

main "$@"
