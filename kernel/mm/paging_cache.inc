/* PAT index 1 (PWT=1, PCD=0) is reserved for WC. Existing mappings use
 * index 0 for RAM and index 3 for UC device registers. Initialize before
 * publishing WC pages and install the same table on APs before they join. */
static bool g_pat_wc;
static uint32_t g_pat_low, g_pat_high;

bool paging_cache_init_cpu(void) {
    if (!g_pat_wc) return true;
    uint32_t a = 1U, b, c, d, flags, cr0;
    __asm__ volatile ("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    if (!(d & (1U << 16)) || !(d & (1U << 5))) return false;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    __asm__ volatile ("movl %%cr0,%0" : "=r"(cr0));
    uint32_t disabled = (cr0 | (1U << 30)) & ~(1U << 29);
    __asm__ volatile ("movl %0,%%cr0; wbinvd" : : "r"(disabled) : "memory");
    __asm__ volatile ("wrmsr" : : "c"(0x277U), "a"(g_pat_low), "d"(g_pat_high) : "memory");
    __asm__ volatile ("wbinvd" : : : "memory");
    if (cr0 & CR0_PG) paging_reload_cr3();
    __asm__ volatile ("movl %0,%%cr0" : : "r"(cr0) : "memory");
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
    return true;
}

static void paging_cache_prepare(uint32_t features) {
    if (!(features & (1U << 16)) || !(features & (1U << 5))) return;
    __asm__ volatile ("rdmsr" : "=a"(g_pat_low), "=d"(g_pat_high) : "c"(0x277U));
    g_pat_low = (g_pat_low & ~0x0000FF00U) | 0x00000100U;
    g_pat_wc = true;
    if (!paging_cache_init_cpu()) g_pat_wc = false;
}

bool paging_kernel_framebuffer_wc(uint32_t address, uint32_t length) {
    uint32_t end;
    /* Boot discovery only: no live process directory or AP may retain an
     * old cache type. Never give WC to RAM, registers or an unaligned page. */
    if (!g_pat_wc || !paging_enabled || smp_scheduler_started() ||
        !length || (address & 4095U) || (length & 4095U) ||
        address < mm_physical_top() || length > 0xFFFFFFFFU - address)
        return false;
    end = address + length;
    uint32_t flags = kspin_lock_irqsave(&g_paging_lock);
    for (uint32_t i = 0; i < PAGING_PROCESS_MAX; i++)
        if (g_process_spaces[i].directory) goto fail;
    /* Preflight partial PDEs before changing any memory type. A failed
     * allocation may split a table, but preserves its previous attributes. */
    for (uint32_t page = address; page < end;) {
        uint32_t index = page >> 22U;
        uint32_t step = 0x400000U - (page & 0x3FFFFFU);
        if (step > end - page) step = end - page;
        if ((step != 0x400000U || !(kernel_page_directory[index] & PAGE_4M)) &&
            !paging_split_pde_locked(index)) goto fail;
        page += step;
    }
    if (!mm_register_kernel_mmio(address, length)) goto fail;
    __asm__ volatile ("wbinvd" : : : "memory");
    for (uint32_t page = address; page < end;) {
        uint32_t index = page >> 22U;
        if (kernel_page_directory[index] & PAGE_4M) {
            kernel_page_directory[index] =
                (kernel_page_directory[index] & ~PAGE_CACHE_DISABLE) | PAGE_WRITE_THROUGH;
            page += 0x400000U;
        } else {
            uint32_t *table = (uint32_t *)(uintptr_t)(kernel_page_directory[index] & PAGE_FRAME_4K);
            uint32_t entry = (page >> 12U) & 1023U;
            table[entry] = (table[entry] & ~PAGE_CACHE_DISABLE) | PAGE_WRITE_THROUGH;
            page += 4096U;
        }
    }
    paging_reload_cr3();
    __asm__ volatile ("wbinvd" : : : "memory");
    kspin_unlock_irqrestore(&g_paging_lock, flags);
    return true;
fail:
    kspin_unlock_irqrestore(&g_paging_lock, flags);
    return false;
}
