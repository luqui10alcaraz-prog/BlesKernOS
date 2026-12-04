#ifndef NATIVE_MEMORY_H
#define NATIVE_MEMORY_H
#include "types.h"
/* Return true for a handled primitive, including rejection. */
bool native_memory_dispatch(uint32_t target,const uint32_t *arguments,uint64_t *result);
/* Internal pinned read span, including legacy heap lifetime. Caller releases
 * only after a successful pin; no graphics lock may be held during pin. */
bool native_read_span_pin(uint32_t pid,const void *data,uint32_t bytes,void **token);
void native_read_span_unpin(uint32_t pid,const void *data,uint32_t bytes,void *token);
#endif
