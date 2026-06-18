// #include <slub.h>
// #include <stdio.h>
// #include <string.h>
// #include <assert.h>
// #include <defs.h>

// // 测试用例1：基本分配和释放
// static void test_basic_alloc_free() {
//     cprintf("Testing basic allocation and free...\n");
    
//     void *ptr1 = kmalloc(32);
//     void *ptr2 = kmalloc(64);
//     void *ptr3 = kmalloc(128);
    
//     assert(ptr1 != NULL);
//     assert(ptr2 != NULL);
//     assert(ptr3 != NULL);
//     assert(ptr1 != ptr2);
//     assert(ptr2 != ptr3);
//     assert(ptr1 != ptr3);
    
//     // 写入数据测试
//     *(uint32_t*)ptr1 = 0x12345678;
//     *(uint32_t*)ptr2 = 0xABCDEF00;
//     assert(*(uint32_t*)ptr1 == 0x12345678);
//     assert(*(uint32_t*)ptr2 == 0xABCDEF00);
    
//     kfree(ptr1);
//     kfree(ptr2);
//     kfree(ptr3);
    
//     cprintf("Basic allocation and free test passed!\n");
// }

// // 测试用例2：大量分配和释放
// static void test_mass_alloc_free() {
//     cprintf("Testing mass allocation and free...\n");
    
//     const int count = 50;  // 减少数量避免内存不足
//     void *ptrs[50];
    
//     // 分配大量对象
//     for (int i = 0; i < count; i++) {
//         ptrs[i] = kmalloc(64);
//         assert(ptrs[i] != NULL);
//         *(int*)ptrs[i] = i;
//     }
    
//     // 验证数据完整性
//     for (int i = 0; i < count; i++) {
//         assert(*(int*)ptrs[i] == i);
//     }
    
//     // 释放所有对象
//     for (int i = 0; i < count; i++) {
//         kfree(ptrs[i]);
//     }
    
//     cprintf("Mass allocation and free test passed!\n");
// }

// // 测试用例3：不同大小的分配
// static void test_different_sizes() {
//     cprintf("Testing different allocation sizes...\n");
    
//     size_t sizes[] = {8, 16, 32, 64, 128, 256, 512, 1024};
//     void *ptrs[8];
    
//     for (int i = 0; i < 8; i++) {
//         ptrs[i] = kmalloc(sizes[i]);
//         assert(ptrs[i] != NULL);
//         // 写入简单的模式
//         for (size_t j = 0; j < sizes[i]; j += 4) {
//             if (j + 4 <= sizes[i]) {
//                 *(uint32_t*)((char*)ptrs[i] + j) = 0xAAAAAAAA;
//             }
//         }
//     }
    
//     // 验证数据
//     for (int i = 0; i < 8; i++) {
//         for (size_t j = 0; j < sizes[i]; j += 4) {
//             if (j + 4 <= sizes[i]) {
//                 assert(*(uint32_t*)((char*)ptrs[i] + j) == 0xAAAAAAAA);
//             }
//         }
//         kfree(ptrs[i]);
//     }
    
//     cprintf("Different sizes test passed!\n");
// }

// // 测试用例4：边界条件测试
// static void test_edge_cases() {
//     cprintf("Testing edge cases...\n");
    
//     // 测试0大小分配
//     void *ptr = kmalloc(0);
//     assert(ptr == NULL);
    
//     // 测试超大分配
//     ptr = kmalloc(SLUB_MAX_SIZE + 1);
//     assert(ptr == NULL);
    
//     // 测试NULL释放
//     kfree(NULL);
    
//     // 测试最小大小分配
//     ptr = kmalloc(1);
//     assert(ptr != NULL);
//     kfree(ptr);
    
//     // 测试最大大小分配
//     ptr = kmalloc(SLUB_MAX_SIZE);
//     assert(ptr != NULL);
//     kfree(ptr);
    
//     cprintf("Edge cases test passed!\n");
// }

// // 测试用例5：内存重用测试
// static void test_memory_reuse() {
//     cprintf("Testing memory reuse...\n");
    
//     void *ptr1 = kmalloc(64);
//     void *original_addr = ptr1;
//     assert(ptr1 != NULL);
    
//     kfree(ptr1);
    
//     // 重新分配相同大小，可能重用内存
//     void *ptr2 = kmalloc(64);
//     assert(ptr2 != NULL);
    
//     cprintf("Original: %p, Reused: %p\n", original_addr, ptr2);
    
//     kfree(ptr2);
    
//     cprintf("Memory reuse test passed!\n");
// }

// // 测试用例6：缓存特定测试
// static void test_cache_specific() {
//     cprintf("Testing cache-specific operations...\n");
    
//     struct slub_cache *cache = slub_cache_create(64, "test-cache");
//     assert(cache != NULL);
    
//     void *obj1 = slub_alloc(cache);
//     void *obj2 = slub_alloc(cache);
//     assert(obj1 != NULL);
//     assert(obj2 != NULL);
//     assert(obj1 != obj2);
    
//     slub_free(cache, obj1);
//     slub_free(cache, obj2);
    
//     cprintf("Cache-specific test passed!\n");
// }

// // 简化的压力测试
// static void test_stress() {
//     cprintf("Running stress test...\n");
    
//     const int iterations = 5;
//     const int allocs_per_iter = 20;
    
//     for (int iter = 0; iter < iterations; iter++) {
//         void *ptrs[20];
        
//         // 分配
//         for (int i = 0; i < allocs_per_iter; i++) {
//             size_t size = 32 + (i % 4) * 16; // 32, 48, 64, 80
//             ptrs[i] = kmalloc(size);
//             assert(ptrs[i] != NULL);
//             *(int*)ptrs[i] = iter * allocs_per_iter + i;
//         }
        
//         // 验证
//         for (int i = 0; i < allocs_per_iter; i++) {
//             assert(*(int*)ptrs[i] == iter * allocs_per_iter + i);
//         }
        
//         // 释放
//         for (int i = allocs_per_iter - 1; i >= 0; i--) {
//             kfree(ptrs[i]);
//         }
//     }
    
//     cprintf("Stress test passed!\n");
// }

// // 主测试函数
// void slub_test_all() {
//     cprintf("Starting SLUB allocator tests...\n");
    
//     test_basic_alloc_free();
//     test_mass_alloc_free();
//     test_different_sizes();
//     test_edge_cases();
//     test_memory_reuse();
//     test_cache_specific();
//     test_stress();
    
//     cprintf("All SLUB tests passed successfully!\n");
// }