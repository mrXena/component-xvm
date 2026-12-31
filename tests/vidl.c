/* SPDX-License-Identifier: Apache-2.0 */
#include <mrX/tests/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_COMPONENT_XVM_RISCV32)              \
    && defined(MR_USE_COMPONENT_XVM_MARSHAL)
#include <mrX/components/xvm/mr_xvm.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>
#include <mrX/xvmgen/guest_image.h>

static void count_call(void *priv) {
    unsigned *calls = priv;
    if (calls) {
        ++*calls;
    }
}

MR_XVM_SYSCALL(file, open) {
    count_call(priv);
    result->fd = !mr_strcmp(param->path, "/tmp/x")
                      && param->access == MR_XVM_CASE_file_mode_write
                   ? 42
                   : -1;
    return 0;
}

MR_XVM_SYSCALL(file, write) {
    count_call(priv);
    result->size = param->fd == 42 && param->size == 3
                        && !mr_memcmp(param->buf, "abc", 3)
                     ? 3
                     : -1;
    return 0;
}

MR_XVM_SYSCALL(file, seek) {
    count_call(priv);
    result->position
        = param->fd == 42 && param->offset == -3 && param->whence == 1
            ? 0x100000002LL
            : -1;
    return 0;
}

MR_XVM_SYSCALL(file, read) {
    count_call(priv);
    if (!param->size && param->buf) {
        return -MR_EINVAL;
    }
    result->size = param->fd == 42 ? (param->size ? 3 : 0) : -5;
    if (result->size == 3 && param->size >= 3) {
        mr_memcpy(param->buf, "abc", 3);
    }
    return 0;
}

MR_XVM_SYSCALL(file, stat) {
    count_call(priv);
    param->detail->length = 3;
    param->detail->mode_bits = MR_XVM_CASE_file_mode_read;
    result->status = param->fd == 42 ? 0 : -1;
    return 0;
}

MR_XVM_SYSCALL(file, close) {
    count_call(priv);
    result->status = param->fd == 42 ? 0 : -1;
    return 0;
}

MR_XVM_SYSCALL(sys, narrow) {
    count_call(priv);
    result->ok = param->a == -128 && param->b == 255 && param->c == -32768
              && param->d == 65535 && param->e == -123 && param->f == 0xfedcba98
              && param->enabled && param->value == 1.5;
    result->code = MR_XVM_CASE_sys_state_ready;
    return 0;
}

MR_XVM_SYSCALL(sys, ping) {
    count_call(priv);
    return 0;
}

MR_XVM_SYSCALL(sys, adjust) {
    count_call(priv);
    if (!param->n) {
        return param->rows ? -MR_EINVAL : 0;
    }
    param->rows[0].stamp++;
    param->rows[0].values[1].delta--;
    param->rows[0].values[1].level *= -2;
    return 0;
}

MR_XVM_SYSCALL(sys, grow) {
    count_call(priv);
    if (param->n < 4) {
        if (param->words[param->n] != 0) {
            return -MR_EINVAL;
        }
        param->words[param->n] = 0x1234;
    }
    result->n = param->n + 1;
    return 0;
}

MR_XVM_SYSCALL(sys, split) {
    count_call(priv);
    param->counter++;
    if (param->n) {
        param->left[0] = 0x1234;
    }
    param->right[0] = 0xabcd;
    result->a = param->status;
    result->b = param->status == 2 ? 5 : 1;
    return param->status == -9 ? -MR_EBADF : 0;
}

MR_XVM_SYSCALL(sys, compare) {
    count_call(priv);
    param->dst[0] = param->a[0];
    param->dst[1] = param->b[1];
    return 0;
}

MR_XVM_SYSCALL(sys, pixels) {
    count_call(priv);
    return 0;
}

MR_XVM_SYSCALL(sys, update) {
    count_call(priv);
    if (!param->n) {
        return param->words ? -MR_EINVAL : 0;
    }
    param->words[param->n - 1] += 1;
    return param->words[0] ? -MR_EBADF : 0;
}

MR_XVM_SYSCALL(sys, latest) {
    count_call(priv);
    result->row = (mr_xvm_batch_t){
        .stamp = 42,
        .values = {{.valid = MR_TRUE}},
    };
    return 0;
}

/* Execute ECALL, then let the Guest copy A0 into T0. */
static void check_call(volatile mr_uint32_t *__test_status, mr_uint32_t nr,
                       mr_uint32_t action, mr_uint32_t param,
                       mr_uint32_t result, mr_err_t error,
                       unsigned expected_calls, const mr_uint8_t *input,
                       const mr_uint8_t *expected) {
    static const mr_uint8_t image[] = {0x73, 0, 0, 0, 0x93, 2, 5, 0};
    mr_uint8_t ram[2048], output[64];
    mr_xvm_event_t event = {0};
    mr_xvm_t xvm;
    mr_uint64_t value;
    unsigned calls = 0;

    MR_TEST_ASSERT_EQ_INT(mr_xvm_init(&xvm, "riscv32", ram, sizeof(ram)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_load(&xvm, image, sizeof(image), 0x100), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 32, 0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 17, nr), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 10, action), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 11, param), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 12, result), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_datamem_store(&xvm, 0x100, input, 64), 64);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_execute(&xvm, &event, 1),
                          MR_XVM_RETURN_SYSCALL);
    MR_TEST_ASSERT_EQ_UINT(event.syscall.nr, nr);
    MR_TEST_ASSERT_EQ_UINT(*event.syscall.param[0], action);
    *event.syscall.ret = 0xabcdef01U;
#if defined(MR_USE_MALLOC)
    mr_size_t used = mr_heap_information(MR_TRUE).used_bytes;
#endif
    MR_TEST_ASSERT_EQ_INT(mr_xvm_syscall(&xvm, &event.syscall, &calls), error);
    /* A failed dispatch consumes the event just like a successful one. */
    MR_TEST_ASSERT_EQ_INT(mr_xvm_syscall(&xvm, &event.syscall, &calls),
                          -MR_EPERM);
#if defined(MR_USE_MALLOC)
    MR_TEST_ASSERT_EQ_UINT(mr_heap_information(MR_TRUE).used_bytes, used);
#endif
    MR_TEST_ASSERT_EQ_UINT(calls, expected_calls);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_status(&xvm), MR_XVM_STATUS_PAUSED);
    if (!error) {
        MR_TEST_ASSERT_EQ_UINT(*event.syscall.ret, 0);
        MR_TEST_ASSERT_EQ_INT(mr_xvm_resume(&xvm), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xvm_execute(&xvm, &event, 1),
                              MR_XVM_RETURN_NONE);
        MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_load(&xvm, 5, &value), 0);
        MR_TEST_ASSERT_EQ_UINT(value, 0);
    } else {
        MR_TEST_ASSERT_EQ_UINT(*event.syscall.ret, 0xabcdef01U);
    }
    MR_TEST_ASSERT_EQ_INT(mr_xvm_datamem_load(&xvm, 0x100, output, 64), 64);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(output, expected, 64), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_del(&xvm), 0);
}

#define CHECK_CALL(name, result, error, count, expected)                       \
    check_call(__test_status, MR_XVM_MARSHAL_SYSCALL_NR, MR_XVM_ID_##name,     \
               0x100, result, error, count, input, expected)

MR_TEST(xvm, vidl_file_io) {
    mr_uint8_t input[64] = {42, [4] = 16, 1, [8] = 8, [19] = 0xaa};
    mr_uint8_t expected[64];
    mr_memcpy(expected, input, 64);
    expected[12] = 3;
    mr_memcpy(expected + 16, "abc", 3);
    CHECK_CALL(file_read, 0x10c, 0, 1, expected);
    CHECK_CALL(file_read, 0x10b, -MR_EINVAL, 0, input);
    CHECK_CALL(file_read, 0x110, -MR_EINVAL, 0, input);
    CHECK_CALL(file_read, 0, -MR_EPERM, 0, input);
    input[4] = 10;
    CHECK_CALL(file_read, 0x120, -MR_EINVAL, 0, input);
    input[4] = input[5] = 0;
    CHECK_CALL(file_read, 0x10c, -MR_EPERM, 0, input);
    input[8] = 0;
    input[4] = 99;
    CHECK_CALL(file_read, 0x10c, 0, 1, input);
    input[9] = 2;
    CHECK_CALL(file_read, 0x10c, -MR_ERANGE, 0, input);
    CHECK_CALL(sys_ping, 99, 0, 1, input);
    check_call(__test_status, MR_XVM_MARSHAL_SYSCALL_NR, 999, 0, 0, -MR_ENOSYS,
               0, input, input);
    check_call(__test_status, 999, MR_XVM_ID_sys_ping, 0, 0, -MR_ENOSYS, 0,
               input, input);
}

MR_TEST(xvm, vidl_alias) {
    mr_uint8_t input[64] = {[8] = 12, 1};
    mr_uint8_t expected[64];
    mr_memcpy(expected, input, 64);
    expected[12] = 0x73;
    CHECK_CALL(sys_compare, 0, 0, 1, expected);
    input[0] = input[4] = 14;
    input[1] = input[5] = 1;
    input[14] = 'x';
    mr_memcpy(expected, input, 64);
    expected[12] = 'x';
    CHECK_CALL(sys_compare, 0, 0, 1, expected);
    input[8] = 13;
    CHECK_CALL(sys_compare, 0, -MR_EINVAL, 0, input);
    input[8] = 18;
    mr_memset(input + 14, 'x', 4);
    CHECK_CALL(sys_compare, 0, -MR_EINVAL, 0, input);
}

MR_TEST(xvm, vidl_nested_arrays) {
    mr_uint8_t input[64]
        = {9,  1,    [4] = 1, [9] = 42, [17] = 2, 0xaa, [25] = 0xff,
           99, 0xfe, 0xff,    0,        0,        0xc0, 0x3f};
    mr_uint8_t expected[64];
    mr_memcpy(expected, input, 64);
    expected[9]++;
    expected[27]--;
    expected[31] = 0x40;
    expected[32] = 0xc0;
    CHECK_CALL(sys_adjust, 0, 0, 1, expected);
    input[0] = 8;
    input[4] = 2;
    mr_memset(input + 8, 0, 48);
    input[17] = input[25] = input[41] = input[49] = 0xa5;
    input[30] = 0x80;
    input[31] = 0x3f;
    input[40] = 0xfe;
    mr_memcpy(expected, input, 64);
    expected[8] = 1;
    expected[26] = expected[27] = 0xff;
    expected[30] = 0;
    expected[31] = 0xc0;
    CHECK_CALL(sys_adjust, 0, 0, 1, expected);
    input[4] = 129;
    CHECK_CALL(sys_adjust, 0, -MR_ERANGE, 0, input);
    input[4] = 0;
    CHECK_CALL(sys_adjust, 0, 0, 1, input);
    mr_memset(input, 0, 64);
    input[9] = 0xaa;
    input[17] = 0x55;
    mr_memcpy(expected, input, 64);
    expected[0] = 42;
    expected[8] = 1;
    CHECK_CALL(sys_latest, 0x100, 0, 1, expected);
    mr_memset(input + 8, 0xff, 8);
    input[16] = 2;
    CHECK_CALL(sys_pixels, 0, -MR_ERANGE, 0, input);
}

MR_TEST(xvm, vidl_numeric_arrays) {
    mr_uint8_t input[64] = {16, 1, [4] = 8, [44] = 0xff};
    mr_uint8_t expected[64];

    mr_memcpy(expected, input, 64);
    expected[44] = 0;
    expected[45] = 1;
    CHECK_CALL(sys_update, 0, 0, 1, expected);
    input[16] = 1;
    CHECK_CALL(sys_update, 0, -MR_EBADF, 1, input);
    input[0] = 17;
    mr_memcpy(expected, input, 64);
    expected[45] = 1;
    CHECK_CALL(sys_update, 0, 0, 1, expected);
    input[4] = 0;
    CHECK_CALL(sys_update, 0, 0, 1, input);
}

MR_TEST(xvm, vidl_output_counts) {
    mr_uint8_t input[64] = {32, 1, [4] = 40, 1, [8] = 2, [12] = 1};
    mr_uint8_t expected[64];
    mr_memcpy(expected, input, 64);
    expected[16] = expected[20] = expected[24] = 1;
    expected[32] = 0x34;
    expected[33] = 0x12;
    expected[40] = 0xcd;
    expected[41] = 0xab;
    CHECK_CALL(sys_split, 0x114, 0, 1, expected);
    input[12] = 2;
    CHECK_CALL(sys_split, 0x114, -MR_ERANGE, 1, input);
    mr_memset(input + 12, 0xff, 4);
    mr_memset(expected + 12, 0xff, 4);
    mr_memset(expected + 20, 0xff, 4);
    expected[32] = expected[33] = 0;
    CHECK_CALL(sys_split, 0x114, 0, 1, expected);
    input[12] = 0xf7;
    CHECK_CALL(sys_split, 0x114, -MR_EBADF, 1, input);
    input[4] = 35;
    CHECK_CALL(sys_split, 0x114, -MR_EINVAL, 0, input);
    mr_memset(input + 4, 0, 60);
    mr_memcpy(expected, input, 64);
    expected[8] = 1;
    expected[32] = 0x34;
    expected[33] = 0x12;
    CHECK_CALL(sys_grow, 0x108, 0, 1, expected);
    CHECK_CALL(sys_grow, 0x124, -MR_EINVAL, 0, input);
    input[4] = 4;
    CHECK_CALL(sys_grow, 0x108, -MR_ERANGE, 1, input);
    /* Unaligned input, zero-filled growth and a short write back */
    input[0] = 33;
    input[4] = 1;
    mr_memset(input + 33, 0xaa, 8);
    mr_memcpy(expected, input, 64);
    expected[8] = 2;
    expected[35] = 0x34;
    expected[36] = 0x12;
    CHECK_CALL(sys_grow, 0x108, 0, 1, expected);
}

#ifdef VIDL_GUEST_ENTRY
MR_TEST(xvm, vidl_compiled_guest) {
    const mr_uint32_t ids[] = {
        MR_XVM_ID_file_open,  MR_XVM_ID_file_write, MR_XVM_ID_file_seek,
        MR_XVM_ID_file_read,  MR_XVM_ID_file_stat,  MR_XVM_ID_file_close,
        MR_XVM_ID_sys_narrow, MR_XVM_ID_sys_split,  MR_XVM_ID_sys_latest,
        MR_XVM_ID_file_read,  MR_XVM_ID_sys_ping,
    };
    mr_uint8_t ram[4096];
    mr_xvm_t xvm;
    mr_xvm_event_t event = {0};
    mr_uint64_t code;

    MR_TEST_ASSERT_EQ_UINT(MR_XVM_ID_file_open, 0x00010014U);
    MR_TEST_ASSERT_EQ_UINT(MR_XVM_ID_sys_ping, 0xffff0014U);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_init(&xvm, "riscv32", ram, sizeof(ram)), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_xvm_load(&xvm, guest_image, sizeof(guest_image), 0x1000), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 32, VIDL_GUEST_ENTRY), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_store(&xvm, 2, 0x1800), 0);
    for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        MR_TEST_ASSERT_EQ_INT(mr_xvm_execute(&xvm, &event, 256),
                              MR_XVM_RETURN_SYSCALL);
        MR_TEST_ASSERT_EQ_UINT(event.syscall.nr, MR_XVM_MARSHAL_SYSCALL_NR);
        MR_TEST_ASSERT_EQ_UINT(*event.syscall.param[0], ids[i]);
        MR_TEST_ASSERT_EQ_INT(mr_xvm_syscall(&xvm, &event.syscall, MR_NULL), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xvm_resume(&xvm), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_xvm_execute(&xvm, &event, 256),
                          MR_XVM_RETURN_EXIT);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_reg_load(&xvm, 10, &code), 0);
    MR_TEST_ASSERT_EQ_UINT(code, 0);
    MR_TEST_ASSERT_EQ_INT(mr_xvm_del(&xvm), 0);
}
#endif
#endif
