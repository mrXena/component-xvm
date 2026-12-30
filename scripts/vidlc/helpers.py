"""C helpers shared by generated handlers. SPDX-License-Identifier: Apache-2.0"""

MAP = """
typedef struct xvm_vidl_range {
    mr_uint8_t *data;
    mr_size_t bytes;
    mr_bool_t write;
} xvm_vidl_range_t;

static mr_err_t xvm_vidl_map(mr_xvm_t *xvm, xvm_vidl_range_t *range,
                             mr_uint64_t addr, mr_uint64_t bytes,
                             mr_bool_t write) {
    mr_ssize_t available;
    mr_bool_t writable;
    void *base;
    if (bytes == 0) {
        range->data = MR_NULL;
        range->bytes = 0;
        range->write = MR_FALSE;
        return 0;
    }
    if (addr > @MAX@) {
        return -MR_EINVAL;
    }
    available = mr_xvm_datamem_map(xvm, addr, &base, &writable);
    if (available < 0) {
        return (mr_err_t)available;
    }
    if (write && !writable) {
        return -MR_EPERM;
    }
    if ((bytes > (mr_size_t)available) || (bytes - 1 > @MAX@ - addr)) {
        return -MR_EINVAL;
    }
    range->data = base;
    range->bytes = (mr_size_t)bytes;
    range->write = write;
    return 0;
}"""

MAP_STRING = """
static mr_err_t xvm_vidl_map_string(mr_xvm_t *xvm, xvm_vidl_range_t *range,
                                    mr_uint64_t addr, mr_uint64_t limit) {
    mr_ssize_t available;
    mr_bool_t writable;
    mr_uint8_t *end;
    void *base;
    available = mr_xvm_datamem_map(xvm, addr, &base, &writable);
    if (available < 0) {
        return (mr_err_t)available;
    }
    if (limit > (mr_size_t)available) {
        limit = (mr_size_t)available;
    }
    if (limit == 0) {
        return -MR_EINVAL;
    }
    end = mr_memchr(base, '\\0', (mr_size_t)limit);
    if (!end) {
        return -MR_EINVAL;
    }
    range->data = base;
    range->bytes = (mr_size_t)(end - range->data) + 1;
    range->write = MR_FALSE;
    return 0;
}"""

OVERLAP = """
static mr_bool_t xvm_vidl_overlap(const xvm_vidl_range_t *ranges, mr_size_t n) {
    const xvm_vidl_range_t *a, *b;
    mr_uintptr_t x, y;
    mr_size_t i, j;
    for (i = 0; i < n; i++) {
        a = &ranges[i];
        if (a->bytes == 0) {
            continue;
        }
        x = (mr_uintptr_t)a->data;
        for (j = 0; j < i; j++) {
            b = &ranges[j];
            if ((b->bytes == 0) || ((!a->write) && (!b->write))) {
                continue;
            }
            y = (mr_uintptr_t)b->data;
            if ((x <= y) ? (y - x < a->bytes) : (x - y < b->bytes)) {
                return MR_TRUE;
            }
        }
    }
    return MR_FALSE;
}"""

ALLOC = """
static void *xvm_vidl_alloc(mr_uint64_t count, mr_size_t stride) {
    if (count > MR_SIZE_MAX / stride) {
        return MR_NULL;
    }
    return mr_malloc((mr_size_t)count * stride);
}"""

PRODUCT = """
static mr_err_t xvm_vidl_multiply(mr_uint64_t *count, mr_uint64_t factor) {
    if ((factor != 0) && (*count > MR_UINT64_MAX / factor)) {
        return -MR_ERANGE;
    }
    *count *= factor;
    return 0;
}"""


def helpers(program):
    blocks = []
    if any(c.ranges for c in program.calls):
        maximum = f"MR_UINT{program.abi.word * 8}_MAX"
        blocks.append(MAP.replace("@MAX@", maximum))
    if any(a.var.type == "string" for c in program.calls for a in c.refs):
        blocks.append(MAP_STRING)
    if any(c.check_overlap for c in program.calls):
        blocks.append(OVERLAP)
    if any(c.heap for c in program.calls):
        blocks.append(ALLOC)
    if any(len(a.var.factors) > 1 for c in program.calls for a in c.refs):
        blocks.append(PRODUCT)
    lines = []
    for index, block in enumerate(blocks):
        if index:
            lines.append("")
        lines.extend(line for line in block.strip("\n").splitlines())
    return lines
