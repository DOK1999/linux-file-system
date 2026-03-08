#!/bin/bash
# benchmark.sh - MyFS性能测试脚本

MOUNT_POINT="/mnt/myfs"
TEST_DIR="$MOUNT_POINT/bench"
RESULT_FILE="benchmark_results.txt"

# 测试参数
FILE_SIZES="1 4 16 64 256 1024"  # KB
ITERATIONS=10
INODE_COUNT=1000

echo "=========================================" | tee $RESULT_FILE
echo "       MyFS 性能基准测试" | tee -a $RESULT_FILE
echo "       $(date)" | tee -a $RESULT_FILE
echo "=========================================" | tee -a $RESULT_FILE

# 检查挂载
if ! mountpoint -q $MOUNT_POINT; then
    echo "错误: 文件系统未挂载"
    exit 1
fi

mkdir -p $TEST_DIR

# 1. 顺序写入测试
test_seq_write() {
    echo "" | tee -a $RESULT_FILE
    echo "=== 顺序写入性能测试 ===" | tee -a $RESULT_FILE
    echo "文件大小(KB) | 写入速度(MB/s) | 耗时(ms)" | tee -a $RESULT_FILE
    
    for size in $FILE_SIZES; do
        total_time=0
        for i in $(seq 1 $ITERATIONS); do
            start=$(date +%s%N)
            dd if=/dev/zero of=$TEST_DIR/write_test bs=1024 count=$size 2>/dev/null
            end=$(date +%s%N)
            rm -f $TEST_DIR/write_test
            elapsed=$((($end - $start) / 1000000))  # 转换为毫秒
            total_time=$(($total_time + $elapsed))
        done
        avg_time=$(($total_time / $ITERATIONS))
        if [ $avg_time -gt 0 ]; then
            speed=$(echo "scale=2; $size * 1000 / $avg_time / 1024" | bc)
        else
            speed="N/A"
        fi
        printf "%-12s | %-14s | %-8s\n" "$size" "$speed" "$avg_time" | tee -a $RESULT_FILE
    done
}

# 2. 顺序读取测试
test_seq_read() {
    echo "" | tee -a $RESULT_FILE
    echo "=== 顺序读取性能测试 ===" | tee -a $RESULT_FILE
    echo "文件大小(KB) | 读取速度(MB/s) | 耗时(ms)" | tee -a $RESULT_FILE
    
    for size in $FILE_SIZES; do
        # 先创建测试文件
        dd if=/dev/zero of=$TEST_DIR/read_test bs=1024 count=$size 2>/dev/null
        sync
        
        total_time=0
        for i in $(seq 1 $ITERATIONS); do
            # 清除缓存
            echo 3 | sudo tee /proc/sys/vm/drop_caches > /dev/null 2>&1
            start=$(date +%s%N)
            cat $TEST_DIR/read_test > /dev/null
            end=$(date +%s%N)
            elapsed=$((($end - $start) / 1000000))
            total_time=$(($total_time + $elapsed))
        done
        rm -f $TEST_DIR/read_test
        avg_time=$(($total_time / $ITERATIONS))
        if [ $avg_time -gt 0 ]; then
            speed=$(echo "scale=2; $size * 1000 / $avg_time / 1024" | bc)
        else
            speed="N/A"
        fi
        printf "%-12s | %-14s | %-8s\n" "$size" "$speed" "$avg_time" | tee -a $RESULT_FILE
    done
}

# 3. I节点创建测试
test_inode_create() {
    echo "" | tee -a $RESULT_FILE
    echo "=== I节点创建性能测试 ===" | tee -a $RESULT_FILE
    
    start=$(date +%s%N)
    for i in $(seq 1 $INODE_COUNT); do
        touch $TEST_DIR/inode_$i
    done
    end=$(date +%s%N)
    
    elapsed=$((($end - $start) / 1000000))
    rate=$(echo "scale=2; $INODE_COUNT * 1000 / $elapsed" | bc)
    
    echo "创建 $INODE_COUNT 个文件" | tee -a $RESULT_FILE
    echo "总耗时: ${elapsed}ms" | tee -a $RESULT_FILE
    echo "创建速率: ${rate} 个/秒" | tee -a $RESULT_FILE
}

# 4. I节点查询测试
test_inode_lookup() {
    echo "" | tee -a $RESULT_FILE
    echo "=== I节点查询性能测试 ===" | tee -a $RESULT_FILE
    
    start=$(date +%s%N)
    for i in $(seq 1 $INODE_COUNT); do
        stat $TEST_DIR/inode_$i > /dev/null 2>&1
    done
    end=$(date +%s%N)
    
    elapsed=$((($end - $start) / 1000000))
    rate=$(echo "scale=2; $INODE_COUNT * 1000 / $elapsed" | bc)
    avg_us=$(echo "scale=2; $elapsed * 1000 / $INODE_COUNT" | bc)
    
    echo "查询 $INODE_COUNT 个文件" | tee -a $RESULT_FILE
    echo "总耗时: ${elapsed}ms" | tee -a $RESULT_FILE
    echo "查询速率: ${rate} 次/秒" | tee -a $RESULT_FILE
    echo "平均查询: ${avg_us} 微秒/次" | tee -a $RESULT_FILE
}

# 5. I节点删除测试
test_inode_delete() {
    echo "" | tee -a $RESULT_FILE
    echo "=== I节点删除性能测试 ===" | tee -a $RESULT_FILE
    
    start=$(date +%s%N)
    for i in $(seq 1 $INODE_COUNT); do
        rm -f $TEST_DIR/inode_$i
    done
    end=$(date +%s%N)
    
    elapsed=$((($end - $start) / 1000000))
    rate=$(echo "scale=2; $INODE_COUNT * 1000 / $elapsed" | bc)
    
    echo "删除 $INODE_COUNT 个文件" | tee -a $RESULT_FILE
    echo "总耗时: ${elapsed}ms" | tee -a $RESULT_FILE
    echo "删除速率: ${rate} 个/秒" | tee -a $RESULT_FILE
}

# 6. 随机读写测试
test_random_io() {
    echo "" | tee -a $RESULT_FILE
    echo "=== 随机IO性能测试 ===" | tee -a $RESULT_FILE
    
    # 创建测试文件
    dd if=/dev/zero of=$TEST_DIR/random_test bs=1024 count=1024 2>/dev/null
    
    total_time=0
    ops=100
    for i in $(seq 1 $ops); do
        offset=$((RANDOM % 1000))
        start=$(date +%s%N)
        dd if=$TEST_DIR/random_test of=/dev/null bs=1024 count=1 skip=$offset 2>/dev/null
        end=$(date +%s%N)
        elapsed=$((($end - $start) / 1000))  # 微秒
        total_time=$(($total_time + $elapsed))
    done
    
    avg_us=$(($total_time / $ops))
    iops=$(echo "scale=0; 1000000 / $avg_us" | bc)
    
    echo "随机读取 $ops 次" | tee -a $RESULT_FILE
    echo "平均延迟: ${avg_us} 微秒" | tee -a $RESULT_FILE
    echo "IOPS: ${iops}" | tee -a $RESULT_FILE
    
    rm -f $TEST_DIR/random_test
}

# 7. 目录操作测试
test_dir_ops() {
    echo "" | tee -a $RESULT_FILE
    echo "=== 目录操作性能测试 ===" | tee -a $RESULT_FILE
    
    # 创建目录
    start=$(date +%s%N)
    for i in $(seq 1 100); do
        mkdir -p $TEST_DIR/dir_$i
    done
    end=$(date +%s%N)
    create_time=$((($end - $start) / 1000000))
    
    # 列出目录
    start=$(date +%s%N)
    ls -la $TEST_DIR > /dev/null
    end=$(date +%s%N)
    list_time=$((($end - $start) / 1000000))
    
    # 删除目录
    start=$(date +%s%N)
    for i in $(seq 1 100); do
        rmdir $TEST_DIR/dir_$i
    done
    end=$(date +%s%N)
    delete_time=$((($end - $start) / 1000000))
    
    echo "创建100个目录: ${create_time}ms" | tee -a $RESULT_FILE
    echo "列出目录: ${list_time}ms" | tee -a $RESULT_FILE
    echo "删除100个目录: ${delete_time}ms" | tee -a $RESULT_FILE
}

# 清理
cleanup() {
    rm -rf $TEST_DIR
}

# 运行所有测试
main() {
    test_seq_write
    test_seq_read
    test_inode_create
    test_inode_lookup
    test_inode_delete
    test_random_io
    test_dir_ops
    cleanup
    
    echo "" | tee -a $RESULT_FILE
    echo "=========================================" | tee -a $RESULT_FILE
    echo "测试完成，结果已保存到 $RESULT_FILE" | tee -a $RESULT_FILE
}

main
